#!/usr/bin/env python3
"""Passive multi-board serial logger: one timestamped file per port, all ports at once.

Why this exists: `pio device monitor` needs a real TTY and handles one board. Comparing units --
tap telemetry across three, or whether a `[boot]` banner appears on reattach -- needs them side by
side, and needs the capture to SURVIVE a detach. A CH343 drops off the bus on its own while every
other USB device stays enumerated; a logger that exits on Errno 6 destroys the evidence that
distinguishes a dropped cable from a real reboot (see the [boot]-banner test in CLAUDE.md).

Read-only: pyserial's DEFAULT DTR+RTS (both asserted) is the one safe combination on the ship
board -- DTR asserted with RTS deasserted pulls GPIO0/BOOT low and powers the unit off. Nothing
here writes to the port, and opening one does not reset a running board.

    tools/buslog.py logs/                      # every CH343 board attached
    tools/buslog.py logs/ /dev/cu.usbmodem123  # or name them

Ctrl-C to stop. Useful greps once you have the files:
    grep -h 'boot\\|reset=\\|panic\\|Backtrace\\|\\[E\\]' logs/*.log     # did anything restart
    grep -o 'gbias [-0-9]*' logs/*.log | sort -u                     # per-chip gyro offsets
"""
import fcntl
import os
import termios
import sys
import threading
import time
from datetime import datetime, timezone

import serial
from serial.tools import list_ports

CH343_ID = (0x1A86, 0x55D3)   # the Waveshare ship board's UART bridge; same constant as flash.py


def stamp():
    # UTC, dated, ms: a watch spans days and DST, and events seconds apart must stay ordered.
    return datetime.now(timezone.utc).isoformat(timespec="milliseconds")


def pump(port, outdir):
    """One thread per port. Reconnects forever; never exits on an unplug."""
    log = open(os.path.join(outdir, os.path.basename(port) + ".log"), "a", buffering=1)
    ser = None
    quiet = False                   # already reported the current outage?
    while True:
        if ser is None:
            try:
                ser = serial.Serial(port, 115200, timeout=1)
                # Claim the tty exclusively, or this logger SILENTLY STEALS the config
                # protocol. Nothing stops a second reader from opening the same tty, and
                # the two then race for every byte -- the logger, parked in readline()
                # forever, wins nearly all of them. config.html connects with no error,
                # sends `catalog`, and sees total silence; the board looks dead when it is
                # answering fine. MEASURED 2026-09-13: both boards' catalog replies landed
                # in these logs, not in the page, while a 7-day watch ran.
                # NOT serial.Serial(exclusive=True) -- pyserial implements that as flock(),
                # which is ADVISORY and only stops other flock() callers. Chrome's Web
                # Serial does a plain open() and ignores it (verified: second open still
                # succeeded). TIOCEXCL is enforced by the kernel against plain open(),
                # blocking and O_NONBLOCK alike, so the loser gets a visible Errno 16
                # `Resource busy` instead of a mystery.
                fcntl.ioctl(ser.fileno(), termios.TIOCEXCL)
                log.write(f"[host {stamp()}] ATTACH\n")
                quiet = False
            except Exception as e:
                # Report ONCE per outage, but keep retrying at 2s. Retry rate and log rate are
                # separate concerns: logging every attempt wrote 3442 lines during one 2h outage
                # (measured 2026-08-18) and buried the boards' own output, while backing the RETRY
                # off would have cost up to a minute of missed log on reattach -- the exact window
                # a stability watch exists to capture.
                if not quiet:
                    log.write(f"[host {stamp()}] open failed: {e}\n")
                    quiet = True
                time.sleep(2)
                continue
        try:
            line = ser.readline()
        except Exception as e:      # Errno 6 on de-enumeration -- stamp it and wait for it back
            log.write(f"[host {stamp()}] DETACH: {e}\n")
            try:
                ser.close()
            except Exception:
                pass
            ser = None
            time.sleep(2)
            continue
        if line:
            log.write(f"[{stamp()}] " + line.decode("utf-8", "replace").rstrip("\r\n") + "\n")


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    outdir = sys.argv[1]
    ports = sys.argv[2:] or sorted(p.device for p in list_ports.comports()
                                   if (p.vid, p.pid) == CH343_ID)
    if not ports:
        sys.exit("no ports given and no CH343 board attached")
    os.makedirs(outdir, exist_ok=True)
    for p in ports:
        print(f"logging {p} -> {os.path.join(outdir, os.path.basename(p) + '.log')}")
        threading.Thread(target=pump, args=(p, outdir), daemon=True).start()
    try:
        while True:
            time.sleep(60)
    except KeyboardInterrupt:
        print("\nstopped")


if __name__ == "__main__":
    main()
