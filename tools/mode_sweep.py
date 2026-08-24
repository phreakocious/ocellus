#!/usr/bin/env python3
"""Sample every playable mode's render cost, so a pass can be compared against a later one.

Why: any millis()-derived angle handed to libm sinf/cosf crosses newlib's fast-reduction bound
(2^7*pi/2 = 201.06) after N minutes and is ~2.4x slower for the rest of the boot
(docs/libm-trig-uptime-step-2026-08.md). A bench session is short and starts from a fresh flash, so
it only ever samples the fast regime while field units live in the slow one. The rule that falls
out of that -- sample COLD and again after 10+ minutes -- is what this automates.

    tools/mode_sweep.py PORT --label cold  --out cold.json     # run immediately after a boot
    tools/mode_sweep.py PORT --label warm  --out warm.json     # again at 30+ min uptime
    tools/mode_sweep.py --compare cold.json warm.json

LIMITATION, and it is not small: within one pass, later modes are sampled at higher uptime than
earlier ones. A site that crosses at 9s (Garden Eels) is already slow by the time a pass reaches
mode 30. So a pass is a SCREEN for uptime steps, not a clean cold sample -- confirm any hit by
rebooting and measuring that one mode alone. `secs` in the output is uptime at sample time for a
pass started at boot; read every delta against it.

Read-only apart from `anim` (not persisted to NVS by this path... but a deliberate pick IS mirrored
to lastid after a 10s debounce, so the board will come up in the last mode swept).
"""
import argparse, json, re, statistics, sys, time

PROF_RE = re.compile(r"fps=(?P<fps>\d+)\s+render\s+(?P<render>\d+)/\d+\s+us"
                     r"\s+flush\s+(?P<flush>\d+)/\d+\s+us")

def rpc(ser, obj, want, tries=6, timeout=3.0):
    for _ in range(tries):
        ser.reset_input_buffer()
        ser.write((json.dumps(obj) + "\n").encode()); ser.flush()
        t0 = time.time()
        while time.time() - t0 < timeout:
            line = ser.readline()
            if not line:
                continue
            try:
                d = json.loads(line)
            except Exception:
                continue                      # [prof]/[tap] lines are not JSON, by design
            if isinstance(d, dict) and want in d:
                return d
    return None

def sample(ser, secs):
    """Collect [prof] lines for `secs` and return medians. One line/sec, so secs ~= sample count."""
    r, f, fps = [], [], []
    t0 = time.time()
    while time.time() - t0 < secs:
        line = ser.readline()
        if not line or b"[prof]" not in line:
            continue
        # Matched, not split by index: buslog prefixes each line with [HH:MM:SS] and a direct
        # serial read does not, so positional fields shift by one between the two sources.
        m = PROF_RE.search(line.decode("utf-8", "replace"))
        if not m:
            continue                          # or a line shredded by an RX drop mid-flush
        fps.append(int(m.group("fps")))
        r.append(int(m.group("render")))
        f.append(int(m.group("flush")))
    med = lambda v: statistics.median(v) if v else None
    return {"render_us": med(r), "flush_us": med(f), "fps": med(fps), "n": len(r)}

def sweep(port, label, dwell, settle):
    import serial
    ser = serial.Serial(port, 115200, timeout=1)
    cat = rpc(ser, {"cmd": "catalog"}, "animations")
    if not cat:
        sys.exit("no catalog reply -- is a Web Serial tab or buslog holding the port?")
    modes = [a for a in cat["animations"] if a.get("group") != "debug"]
    print(f"{label}: {len(modes)} modes, fw={cat.get('fw')}, "
          f"~{len(modes)*(dwell+settle)/60:.1f} min", file=sys.stderr)
    t0, out = time.time(), []
    for m in modes:
        if rpc(ser, {"cmd": "anim", "id": m["id"]}, "id") is None:
            print(f"  id={m['id']:<3} {m['name']:<20} NO ACK -- skipped", file=sys.stderr)
            continue
        time.sleep(settle)                    # onAnimEnter's first frame is not representative
        s = sample(ser, dwell)
        s.update(id=m["id"], name=m["name"], secs=round(time.time() - t0, 1))
        out.append(s)
        print(f"  id={s['id']:<3} {s['name']:<20} render={s['render_us']} fps={s['fps']} "
              f"@{s['secs']}s", file=sys.stderr)
    ser.close()
    return {"label": label, "fw": cat.get("fw"), "port": port, "modes": out}

def compare(a_path, b_path):
    a, b = (json.load(open(p)) for p in (a_path, b_path))
    bi = {m["id"]: m for m in b["modes"]}
    rows = []
    for m in a["modes"]:
        n = bi.get(m["id"])
        if not n or not m["render_us"] or not n["render_us"]:
            continue
        rows.append((n["render_us"] / m["render_us"], m, n))
    rows.sort(key=lambda r: -r[0])
    print(f"{'id':<4} {'mode':<22} {a['label']:>10} {b['label']:>10} {'ratio':>7}")
    for ratio, m, n in rows:
        flag = "  <-- STEP" if ratio >= 1.5 else ""
        print(f"{m['id']:<4} {m['name']:<22} {m['render_us']:>10.0f} {n['render_us']:>10.0f} "
              f"{ratio:>7.2f}{flag}")

if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port", nargs="?")
    ap.add_argument("--label", default="pass")
    ap.add_argument("--out")
    ap.add_argument("--dwell", type=float, default=5.0, help="seconds of [prof] per mode")
    ap.add_argument("--settle", type=float, default=2.0, help="seconds to discard after entering")
    ap.add_argument("--compare", nargs=2, metavar=("A.json", "B.json"))
    args = ap.parse_args()
    if args.compare:
        compare(*args.compare)
    elif args.port:
        res = sweep(args.port, args.label, args.dwell, args.settle)
        if args.out:
            json.dump(res, open(args.out, "w"), indent=1)
            print(f"wrote {args.out}", file=sys.stderr)
    else:
        ap.error("need a PORT or --compare")
