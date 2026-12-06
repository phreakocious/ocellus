#!/usr/bin/env python3
"""Reset a ship board N times and record each boot's probe banner: the CST816S/QMI8658 boot-probe RATE.

    ~/.platformio/penv/bin/python tools/boot_probe.py PORT [-n 50] [--out FILE]
    ~/.platformio/penv/bin/python tools/boot_probe.py --summary FILE      # re-read a run
    python3 tools/boot_probe.py --selftest

Each boot appends one JSONL record: its UTC reset time, ms from reset to each banner, every
Wire.cpp error with its device uptime, every line seen, and on a timeout the phase it failed in.
The summary is computed from that file, never kept instead of it.

The reset is esptool's hard reset: DTR stays deasserted and RTS pulses EN low. On the CH343 board,
DTR asserted with RTS deasserted pulls GPIO0 low -- a held button -- and powers the unit off in
0.9 s (CLAUDE.md), so this tool never asserts DTR. It therefore only listens (host->device bytes
need DTR). Native-USB boards ignore RTS: every boot there fails at the reset banner.
Close any config.html tab first -- it locks the port.
"""
import argparse, datetime, json, math, os, re, sys, time

RESET = re.compile(r"\[boot\] reset=(\d+) wake=(\d+) src=(\S+) cold=(\d+)")
CPU = re.compile(r"\[boot\] cpu (\d+) MHz rot=(\d+) imu=(\d+)/(\d+) tch=(\d+)/(\d+)")
WIRE = re.compile(r"\[\s*(\d+)\]\[E\]\[Wire\.cpp:(\d+)\].*Error (-?\d+)")
BANNER_TIMEOUT = 25.0   # cpu banner measured 5.0 s after reset (v1.0-35); 11 s on 1838b02


def parse(line):
    """One serial line -> (kind, fields) or None."""
    if m := RESET.search(line):
        return "reset", {"reset": int(m[1]), "wake": int(m[2]), "src": m[3], "cold": int(m[4])}
    if m := CPU.search(line):
        return "cpu", {"mhz": int(m[1]), "rot": int(m[2]), "imu": int(m[3]), "imu_tries": int(m[4]),
                       "tch": int(m[5]), "tch_tries": int(m[6])}
    if m := WIRE.search(line):
        return "wire", {"uptime_ms": int(m[1]), "line": int(m[2]), "err": int(m[3])}
    return None


def boot_once(ser, i, port):
    ser.rts = True                    # EN low; DTR deasserted keeps GPIO0 high
    time.sleep(0.1)
    ser.reset_input_buffer()
    rec = {"i": i, "port": port, "utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
           "reset": None, "reset_ms": None, "cpu": None, "cpu_ms": None, "wire": [], "error": None, "lines": []}
    t0 = time.monotonic()
    ser.rts = False                   # release EN: app boot
    while time.monotonic() - t0 < BANNER_TIMEOUT:
        raw = ser.readline()
        if not raw:
            continue
        ms = round((time.monotonic() - t0) * 1000)
        line = raw.decode(errors="replace").rstrip()
        rec["lines"].append([ms, line])
        p = parse(line)
        if not p:
            continue
        kind, f = p
        if kind == "wire":
            rec["wire"].append(f)
        elif kind == "reset" and rec["reset"] is None:
            rec["reset"], rec["reset_ms"] = f, ms
        elif kind == "cpu":
            rec["cpu"], rec["cpu_ms"] = f, ms
            return rec
    rec["error"] = "timeout: no cpu banner" if rec["reset"] else "timeout: no reset banner"
    return rec


def wilson(k, n, z=1.96):
    if n == 0:
        return 0.0, 1.0
    p = k / n
    c = (p + z * z / (2 * n)) / (1 + z * z / n)
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / (1 + z * z / n)
    return max(0.0, c - h), min(1.0, c + h)


def summarize(recs):
    done = [r for r in recs if r["cpu"]]
    out = [f"{len(recs)} resets, {len(done)} reached the cpu banner, {len(recs) - len(done)} timed out"]
    for r in recs:
        if r["error"]:
            out.append(f"  #{r['i']} {r['utc']}: {r['error']}")
    if not done:
        return "\n".join(out)
    resets = {}
    for r in done:
        k = r["reset"]["reset"] if r["reset"] else None
        resets[k] = resets.get(k, 0) + 1
    out.append(f"reset reasons: {dict(sorted(resets.items(), key=str))}")
    for chip in ("tch", "imu"):
        fails = sum(1 for r in done if r["cpu"][chip] == 0)
        lo, hi = wilson(fails, len(done))
        hist = {}
        for r in done:
            k = f"{r['cpu'][chip]}/{r['cpu'][chip + '_tries']}"
            hist[k] = hist.get(k, 0) + 1
        mid = sum(v for k, v in hist.items() if k.startswith("1/") and k != "1/1")
        out.append(f"{chip}: {fails}/{len(done)} boots missed the probe ({fails / len(done):.0%}, "
                   f"95% CI {lo:.0%}-{hi:.0%}); present after 2+ tries: {mid}; {dict(sorted(hist.items()))}")
    pat = {}
    for r in done:
        if r["cpu"]["tch"] == 0:
            k = tuple(w["uptime_ms"] for w in r["wire"])
            pat[k] = pat.get(k, 0) + 1
    if pat:
        out.append("Wire.cpp uptimes on tch misses: " + "; ".join(f"{list(k)} x{v}" for k, v in pat.items()))
    ms = sorted(r["cpu_ms"] for r in done)
    out.append(f"reset -> cpu banner: {ms[0]}-{ms[-1]} ms")
    return "\n".join(out)


def selftest():
    # real lines from docs/touch-probe-2026-09-06/summary.txt (fw 1838b02)
    assert parse("[boot] reset=1 wake=0 src=cold cold=1") == ("reset", {"reset": 1, "wake": 0, "src": "cold", "cold": 1})
    assert parse("[  2047][E][Wire.cpp:499] requestFrom(): i2cWriteReadNonStop returned Error -1") == \
        ("wire", {"uptime_ms": 2047, "line": 499, "err": -1})
    assert parse("[boot] cpu 240 MHz rot=0 imu=1/1 tch=0/5") == \
        ("cpu", {"mhz": 240, "rot": 0, "imu": 1, "imu_tries": 1, "tch": 0, "tch_tries": 5})
    assert parse("[prof] id=0 fps=31") is None
    cpu = lambda tch, tt: {"mhz": 240, "rot": 0, "imu": 1, "imu_tries": 1, "tch": tch, "tch_tries": tt}
    rec = lambda i, c, w=(): {"i": i, "utc": "t", "reset": {"reset": 1}, "cpu": c, "cpu_ms": 11000,
                              "wire": [{"uptime_ms": u} for u in w], "error": None}
    s = summarize([rec(0, cpu(0, 5), (2047, 2114)), rec(1, cpu(1, 1)), rec(2, cpu(1, 3)),
                   {"i": 3, "utc": "t", "reset": None, "cpu": None, "error": "timeout: no reset banner"}])
    assert "4 resets, 3 reached the cpu banner, 1 timed out" in s, s
    assert "tch: 1/3 boots missed the probe (33%" in s, s
    assert "present after 2+ tries: 1;" in s, s
    assert "[2047, 2114] x1" in s, s
    lo, hi = wilson(0, 10)
    assert lo == 0.0 and 0.27 < hi < 0.29, (lo, hi)
    print("selftest ok")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("port", nargs="?")
    ap.add_argument("-n", type=int, default=50, help="resets (default 50, ~6 s each)")
    ap.add_argument("--out", help="JSONL record (default tmp/boot_probe-<utc>.jsonl)")
    ap.add_argument("--summary", metavar="FILE", help="summarize an existing record and exit")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.summary:
        return print(summarize([json.loads(l) for l in open(a.summary)]))
    if not a.port:
        ap.error("PORT is required")
    import serial
    out = a.out or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tmp",
                                "boot_probe-" + datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ") + ".jsonl")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    ser = serial.Serial()
    ser.port, ser.baudrate, ser.timeout = a.port, 115200, 0.2
    ser.dtr = ser.rts = False         # never DTR-only; measured: this open itself resets the board once (POWERON)
    ser.open()
    recs = []
    try:
        with open(out, "a") as f:
            for i in range(a.n):
                r = boot_once(ser, i, a.port)
                recs.append(r)
                f.write(json.dumps(r) + "\n"); f.flush()
                c = r["cpu"]
                print(f"#{i} {r['utc']} " + (f"imu={c['imu']}/{c['imu_tries']} tch={c['tch']}/{c['tch_tries']} "
                      f"wire={len(r['wire'])} {r['cpu_ms']} ms" if c else r["error"]), flush=True)
                time.sleep(1.0)
    except KeyboardInterrupt:
        print("interrupted", flush=True)
    finally:
        ser.close()                   # lines already at DTR=RTS=deasserted: closing moves nothing
    print(f"record: {out}")
    print(summarize(recs))


if __name__ == "__main__":
    main()
