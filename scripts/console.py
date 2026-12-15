#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run shell commands on the board over its USB serial console and print the output.

    scripts/console.py [--port /dev/ttyACM0] [--reset] [--wait S] [CMD ...]

--reset pulses RTS (the board reboots), --wait reads the log for S seconds first,
then each CMD is sent and its output read for 2.5 s. Needs pyserial. The port must
be free: close `screen`/`minicom` first.
"""
import argparse
import sys
import time

import serial


def read_for(port, seconds):
    out = b""
    end = time.time() + seconds
    while time.time() < end:
        out += port.read(4096)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--reset", action="store_true", help="reboot the board via RTS first")
    ap.add_argument("--wait", type=float, default=0.5, help="seconds of log to read first")
    ap.add_argument("cmd", nargs="*", help="shell commands, e.g. meter diag")
    args = ap.parse_args()

    port = serial.Serial(args.port, 115200, timeout=0.2)
    if args.reset:
        port.dtr = False
        port.rts = True
        time.sleep(0.1)
        port.rts = False
    out = read_for(port, args.wait)
    for cmd in args.cmd:
        port.write(cmd.encode() + b"\r")
        out += read_for(port, 2.5)
    sys.stdout.write(out.decode(errors="replace"))


if __name__ == "__main__":
    main()
