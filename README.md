# tm1701-fan

[![build](https://github.com/savelov/tm1701-fan/actions/workflows/build.yml/badge.svg)](https://github.com/savelov/tm1701-fan/actions/workflows/build.yml)

Linux fan speed sensor for the **Xiaomi Mi Notebook Pro 15.6 (TM1701)**.

The laptop does not report its fan speeds to Linux. This small read-only hwmon
driver adds them, so `sensors`, psensor and other hwmon tools can show both fans:

```
tm1701_fan-isa-0000
Adapter: ISA adapter
Fan A:       3752 RPM
Fan B:       3766 RPM
```

Version 1.1 also reports the current drawn from the charger, and the power this
means for a 20 V supply. The controller does not report the voltage, so the watts
are wrong with a charger running at another voltage. Neither value has been
checked against a power meter. Both are 0 on battery.

## Install

Needs `dkms`, `lm-sensors` and the headers for your kernel.

```
sudo bash install.sh           # build, load, and load at every boot
sudo bash install.sh remove    # undo
```

Restart your monitoring program afterwards; psensor only looks for sensors when
it starts. `sensors-detect` is not needed. With Secure Boot on, the module must
be signed with a key enrolled on your machine.

## How it works

The firmware has no standard ACPI embedded controller device (`PNP0C09`), so
`ec_sys` finds nothing. Its DSDT instead maps 256 bytes of controller state in
memory at `0xFE800100` (region `WNBD`).

| Offset | Meaning | Source |
|---|---|---|
| `0x02`-`0x03` | Fan A, RPM, little endian | inferred |
| `0x24`-`0x25` | Fan B, RPM, little endian | inferred |
| `0x9a`-`0x9b` | Charger current, mA, little endian, 0 on battery | inferred |
| `0x3b` | Fan level (0-4 seen, 0 is off; not used by the driver) | inferred |
| `0x47` | Temperature, °C (not used by the driver) | DSDT (`EC9C`) |

The fan offsets are not documented by Xiaomi. They were found by recording the
window at idle, under full CPU load and while cooling down: about 3700 RPM at
idle and 4600 RPM under load, matching the audible fan speed. Which fan is left
or right is unknown.

The driver never writes to the controller and cannot control the fans.

## Tested on

Version 1.1 on one TM1701, BIOS XMAKB5R0P0603, Ubuntu 26.10, kernel 7.3.0-23. It loads only
when the DMI data says `Timi` / `TM1701`. Another BIOS version could use a
different address: check `WNBD` in your DSDT.

CI compiles it every week against the current mainline, stable and longterm
kernels (6.6 and newer) and against Arch, Fedora Rawhide and Ubuntu. That checks
that it builds, not that it reads the fans correctly.

## Tools

Both read `/dev/mem` read-only, need root, and need Secure Boot off.

- `tools/fanspeed.py`: live fan display without the driver
- `tools/ec_fan_scan.py`: the idle/load/cool-down recording used to find the offsets

## License

GPL-2.0
