#!/usr/bin/env python3
"""Live fan speed for the Xiaomi TM1701 (read-only).
Run:  sudo python3 -I tools/fanspeed.py          (Ctrl+C to stop)
      sudo python3 -I tools/fanspeed.py --once   (one reading)
Embedded-controller window at 0xFE800100, found by the 2026-12-25 load test:
0x02/03 = fan A RPM, 0x24/25 = fan B RPM (little endian), 0x3b = fan level,
0x47 = temperature. The meanings are inferred, not documented by Xiaomi."""
import mmap, os, sys, time

BASE, OFF = 0xFE800000, 0x100
TEST = os.environ.get("EC_TEST")

def word(m, i):
    for _ in range(5):                      # retry if the high byte changed mid-read
        hi = m[OFF + i + 1]; lo = m[OFF + i]
        if m[OFF + i + 1] == hi: break
    return hi << 8 | lo

def main():
    if not TEST and os.geteuid(): sys.exit("run with sudo")
    fd = os.open(TEST or "/dev/mem", os.O_RDONLY | os.O_SYNC)
    m = mmap.mmap(fd, 4096, mmap.MAP_SHARED, mmap.PROT_READ, offset=0 if TEST else BASE)
    print("time      fan A RPM  fan B RPM  level  temp C")
    try:
        while True:
            print(f"{time.strftime('%H:%M:%S')}  {word(m, 0x02):9d}  {word(m, 0x24):9d}  {m[OFF+0x3b]:5d}  {m[OFF+0x47]:6d}", flush=True)
            if "--once" in sys.argv: break
            time.sleep(1)
    except KeyboardInterrupt: print()

if __name__ == "__main__": main()
