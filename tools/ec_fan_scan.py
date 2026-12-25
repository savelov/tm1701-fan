#!/usr/bin/env python3
"""Read-only scan of the TM1701 embedded-controller window (DSDT region WNBD,
256 bytes at 0xFE800100), to find which byte follows the fan.
Phases: idle -> full CPU load -> cool down. Run: sudo python3 -I tools/ec_fan_scan.py
/dev/mem is opened O_RDONLY and mapped PROT_READ: this cannot write to the EC."""
import mmap, os, sys, time, glob, multiprocessing as mp

BASE, OFF, LEN = 0xFE800000, 0x100, 0x100
TEST = os.environ.get("EC_TEST")          # test: ordinary file instead of /dev/mem
OUT = "ec_scan.csv" if not TEST else TEST + ".csv"   # in the current directory
PHASES = [("idle", 40), ("load", 100), ("cool", 120)] if not TEST else [("idle", 2), ("load", 2), ("cool", 2)]
MAXTEMP = 97

def rd(p):
    with open(p) as f: return f.read().strip()

def find(kind, name, leaf):
    for d in glob.glob(f"/sys/class/{kind}/*"):
        try:
            if rd(d + "/" + ("type" if kind == "thermal" else "name")) == name: return d + "/" + leaf
        except OSError: pass
    sys.exit(f"sensor {name} not found")

def burn():
    while True: pass

def main():
    if not TEST and os.geteuid(): sys.exit("run with sudo")
    cpu = find("thermal", "x86_pkg_temp", "temp"); acpi = find("thermal", "acpitz", "temp")
    fd = os.open(TEST or "/dev/mem", os.O_RDONLY | os.O_SYNC)
    m = mmap.mmap(fd, 4096, mmap.MAP_SHARED, mmap.PROT_READ, offset=0 if TEST else BASE)
    read = lambda: [m[OFF + i] for i in range(LEN)]      # one byte at a time, as the firmware does
    b = read()
    print(f"check: EC temperature {b[0x47]} C, Linux acpitz {int(rd(acpi))//1000} C")
    if len(set(b)) == 1: sys.exit(f"window is empty (all 0x{b[0]:02x}), stopping")
    procs = []
    with open(OUT, "w") as f:
        if not TEST: os.fchown(f.fileno(), int(os.environ.get("SUDO_UID", 0)), int(os.environ.get("SUDO_GID", 0)))
        f.write("t,phase,cpu,acpitz," + ",".join(f"{i:02x}" for i in range(LEN)) + "\n")
        t0 = time.time()
        try:
            for name, secs in PHASES:
                print(f"{name}: {secs} s", flush=True)
                if name == "load":
                    procs = [mp.Process(target=burn, daemon=True) for _ in range(os.cpu_count())]
                    for p in procs: p.start()
                else:
                    for p in procs: p.terminate()
                end = time.time() + secs
                while time.time() < end:
                    t = int(rd(cpu)) // 1000
                    f.write(f"{time.time()-t0:.1f},{name},{t},{int(rd(acpi))//1000}," + ",".join(map(str, read())) + "\n"); f.flush()
                    if name == "load" and t >= MAXTEMP:
                        print(f"{t} C reached, ending the load early"); break
                    time.sleep(1)
        finally:
            for p in procs: p.terminate()
    print("Done:", OUT)

if __name__ == "__main__": main()
