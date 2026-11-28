#!/usr/bin/env python3
"""
Simple CLI tool to test IFMove RGB LED via hidraw.
Usage: sudo python3 test_rgb_cli.py [R] [G] [B]
       sudo python3 test_rgb_cli.py --hex RRGGBB
       sudo python3 test_rgb_cli.py --off
"""

import argparse
import os
import glob
import sys

def find_ifmove_hidraw():
    for hidraw in glob.glob("/dev/hidraw*"):
        try:
            sys_path = f"/sys/class/hidraw/{os.path.basename(hidraw)}/device/uevent"
            if os.path.exists(sys_path):
                with open(sys_path) as f:
                    data = f.read()
                    if "IFMove" in data or "AuraFarmers" in data:
                        return hidraw
        except Exception:
            pass
    return None

def send_rgb(hidraw_path, r, g, b):
    fd = os.open(hidraw_path, os.O_RDWR)
    if fd < 0:
        raise OSError(f"Cannot open {hidraw_path}")
    try:
        # hidraw write() format: [report_id][data...]
        buf = bytes([2, r, g, b])  # Report ID 2 + R,G,B
        written = os.write(fd, buf)
        if written != 4:
            raise IOError(f"Short write: {written}/4 bytes")
        print(f"Sent: Report ID 2, R={r}, G={g}, B={b}")
    finally:
        os.close(fd)

def main():
    parser = argparse.ArgumentParser(description="IFMove RGB LED control via hidraw")
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("rgb", nargs=3, type=int, metavar=("R", "G", "B"),
                       help="RGB values 0-255")
    group.add_argument("--hex", type=str, metavar="RRGGBB",
                       help="Hex color (e.g., ff0000 for red)")
    group.add_argument("--off", action="store_true", help="Turn off LED")

    args = parser.parse_args()

    if os.geteuid() != 0:
        print("Error: Must run as root (sudo) for hidraw access.", file=sys.stderr)
        sys.exit(1)

    hidraw = find_ifmove_hidraw()
    if not hidraw:
        print("Error: IFMove hidraw device not found. Is it paired/connected?", file=sys.stderr)
        sys.exit(1)

    print(f"Using device: {hidraw}")

    if args.off:
        send_rgb(hidraw, 0, 0, 0)
    elif args.hex:
        val = args.hex.lstrip("#")
        if len(val) != 6:
            print("Error: Hex must be 6 characters (RRGGBB)", file=sys.stderr)
            sys.exit(1)
        r = int(val[0:2], 16)
        g = int(val[2:4], 16)
        b = int(val[4:6], 16)
        send_rgb(hidraw, r, g, b)
    else:
        r, g, b = args.rgb
        if not all(0 <= v <= 255 for v in (r, g, b)):
            print("Error: RGB values must be 0-255", file=sys.stderr)
            sys.exit(1)
        send_rgb(hidraw, r, g, b)

if __name__ == "__main__":
    main()