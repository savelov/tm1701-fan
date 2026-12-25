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

Version 1.2 adds:

- **CPU boost limit**: the short-term CPU power limit the controller currently allows.
- **Inside 1 / Inside 2**: two temperatures whose sensor locations are unknown.
- **`throttle_level`**: how far the controller is slowing the CPU and the NVIDIA
  GPU, 0 being no limit. `sensors` cannot show it, so read the file:

```
cat /sys/devices/platform/tm1701_fan/hwmon/hwmon*/throttle_level
```

| Level | On the charger | On battery |
|---|---|---|
| 0-3 | no limit | no limit |
| 4-7 | GPU and CPU limited | GPU limited |
| 8 and up | GPU and CPU limited | GPU and CPU limited |

The table is what the firmware asks for. In a game on battery the level rose from
0 to 13 within 20 seconds, and the CPU dropped to 400 MHz at levels 12 and 13.
The GPU still ran at full speed at that point, so it seems to ignore the
requests under Linux. On the charger only level 0 has been seen.

The boost limit was 44 W on the charger and 15 W during that test.

## Install

Needs `dkms`, `lm-sensors` and the headers for your kernel.

```
sudo bash install.sh           # build, load, and load at every boot
sudo bash install.sh remove    # undo
```

Restart your monitoring program afterwards; psensor only looks for sensors when
it starts. `sensors-detect` is not needed. With Secure Boot on, the module must
be signed with a key enrolled on your machine.

## GNOME top bar indicator

`gnome-extension/` holds an optional extension that shows power and fan speed in
the top bar, for example `24 W · 4100 RPM`, with the other readings in its menu.
On the charger the watts are what the laptop draws from it, on battery what the
battery supplies.

```
mkdir -p ~/.local/share/gnome-shell/extensions
cp -r gnome-extension/tm1701-power@savelov ~/.local/share/gnome-shell/extensions/
```

Log out and back in, then run `gnome-extensions enable tm1701-power@savelov`.
Tested on GNOME 51, on battery and on the charger.

## How it works

The firmware has no standard ACPI embedded controller device (`PNP0C09`), so
`ec_sys` finds nothing. Its DSDT instead maps 256 bytes of controller state in
memory at `0xFE800100` (region `WNBD`).

| Offset | Meaning | Source |
|---|---|---|
| `0x02`-`0x03` | Fan A, RPM, little endian | inferred |
| `0x24`-`0x25` | Fan B, RPM, little endian | inferred |
| `0x9a`-`0x9b` | Charger current, mA, little endian, 0 on battery | inferred |
| `0x2a`, `0xd0` | Temperatures, °C, location unknown | inferred |
| `0xfa` | Short-term CPU power limit, W | inferred |
| `0x40` bit 3 | On the charger | DSDT (`EC92`) |
| `0x97` | Throttle level on battery | DSDT (`DCTL`) |
| `0xa2` | Throttle level on the charger | DSDT (`ACTL`) |
| `0x3b` | Fan level (0-4 seen, 0 is off; not used by the driver) | inferred |
| `0x47` | Temperature, °C (not used by the driver) | DSDT (`EC9C`) |

The fan offsets are not documented by Xiaomi. They were found by recording the
window at idle, under full CPU load and while cooling down: about 3700 RPM at
idle and 4600 RPM under load, matching the audible fan speed. Which fan is left
or right is unknown.

The driver never writes to the controller and cannot control the fans.

## Tested on

Version 1.2 on one TM1701, BIOS XMAKB5R0P0603, Ubuntu 26.10, kernel 7.3.0-23. It loads only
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
