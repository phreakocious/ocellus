#!/usr/bin/env python3
"""Power off ship boards (deep sleep) from the host, hands-free, through the CH343 auto-reset lines.

    ~/.platformio/penv/bin/python tools/poweroff.py            # every attached ship (CH343) board
    ~/.platformio/penv/bin/python tools/poweroff.py PORT ...   # just these

DTR asserted + RTS released pulls GPIO0 (the button) low, so a 1.2 s hold is a long press and the
firmware's own powerOff() runs, on any build. powerOff() waits for the button to come back up before
it sleeps, so the release is the second half of the command. Asserting both lines again is the
release; the RTS-asserted, DTR-released state (EN low, a reset) never occurs.

A board that prints nothing for 2 s is skipped: it is asleep already, and a press would WAKE it. A
board counts as off only after `[sleep] deep-sleep entered` and then silence from 0.5 s to 3 s after
the release (a running board prints `[prof]` every second). Deep sleep is
not power off: the 3.3 V rail, the CH343 and the charger stay up, and a press or a screen tap wakes it.
A port held by a logger (TIOCEXCL) fails with Errno 16: stop the logger first.
"""
import datetime, sys, time
import serial
from serial.tools import list_ports

CH343_ID = (0x1A86, 0x55D3)   # the ship board's UART bridge; same constant as flash.py and buslog.py


def stamp():
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='milliseconds')


def lines_for(s, sec):
    end, out = time.time() + sec, []
    while time.time() < end:
        b = s.readline()
        if b:
            out.append(b.decode(errors='replace').rstrip())
    return out


def power_off(port):
    try:
        s = serial.Serial(port, 115200, timeout=0.2)   # pyserial asserts DTR and RTS: GPIO0 and EN untouched
    except serial.SerialException as e:
        return f"FAIL open: {e}"
    try:
        if not lines_for(s, 2.0):
            return "SKIP silent for 2 s: asleep already? (a press would wake it)"
        s.rts = False                                  # press: DTR asserted + RTS released -> GPIO0 low
        held = lines_for(s, 1.2)
        held += lines_for(s, 1.0) if not any('deep-sleep entered' in l for l in held) else []
        s.rts = True                                   # release: powerOff() goes on into deep sleep
        if not any('deep-sleep entered' in l for l in held):
            return "FAIL no [sleep] marker after a 2.2 s press: " + (held[-1][:80] if held else "no output")
        lines_for(s, 0.5)                              # another task's line may land before the sleep starts
        after = [l for l in lines_for(s, 2.5) if not l.startswith('[sleep]')]   # builds since 960c8c5 add `[sleep] imu off=`
        if after:
            return "FAIL still talking after release: " + after[0][:80]
        return "OFF (deep sleep)"
    finally:
        s.close()


def main():
    ports = sys.argv[1:] or sorted(p.device for p in list_ports.comports() if (p.vid, p.pid) == CH343_ID)
    if not ports:
        sys.exit("no ports given and no CH343 board attached")
    bad = 0
    for p in ports:
        r = power_off(p)
        bad += not r.startswith(("OFF", "SKIP"))
        print(f"[{stamp()}] {p}: {r}", flush=True)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
