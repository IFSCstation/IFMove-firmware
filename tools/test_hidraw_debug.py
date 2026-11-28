#!/usr/bin/env python3
"""
Debug script to verify hidraw device and test raw write.
Run: sudo python3 test_hidraw_debug.py
"""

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
                        return hidraw, data
        except Exception as e:
            print(f"Error checking {hidraw}: {e}")
    return None, None

def main():
    if os.geteuid() != 0:
        print("Must run as root (sudo)")
        sys.exit(1)

    hidraw, uevent = find_ifmove_hidraw()
    if not hidraw:
        print("❌ IFMove hidraw not found")
        print("Available hidraw devices:")
        for h in glob.glob("/dev/hidraw*"):
            try:
                with open(f"/sys/class/hidraw/{os.path.basename(h)}/device/uevent") as f:
                    print(f"  {h}: {f.read().strip()}")
            except:
                print(f"  {h}: (cannot read uevent)")
        sys.exit(1)

    print(f"✅ Found IFMove: {hidraw}")
    print(f"   uevent: {uevent.strip()}")

    # Test write
    print("\nTesting write() to hidraw...")
    fd = os.open(hidraw, os.O_RDWR)
    if fd < 0:
        print(f"❌ Cannot open {hidraw}")
        sys.exit(1)

    try:
        # Test sequence: Red -> Green -> Blue -> Off
        tests = [
            (255, 0, 0, "Red"),
            (0, 255, 0, "Green"),
            (0, 0, 255, "Blue"),
            (0, 0, 0, "Off"),
        ]
        for r, g, b, name in tests:
            buf = bytes([2, r, g, b])
            written = os.write(fd, buf)
            print(f"  {name}: wrote {written}/4 bytes -> {buf.hex()}")
    except Exception as e:
        print(f"❌ Write failed: {e}")
    finally:
        os.close(fd)

    print("\n✅ Test complete. Check LED on ESP32.")

if __name__ == "__main__":
    main()