#!/bin/bash
# sudo bash install.sh            install or upgrade, load, start at every boot
# sudo bash install.sh remove     undo everything
set -e
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
N=tm1701-fan M=tm1701_fan
cd "$(dirname "$(readlink -f "$0")")"
V=$(sed -n 's/^PACKAGE_VERSION="\(.*\)"$/\1/p' dkms.conf)

remove_all() {    # every installed version, so upgrades leave nothing behind
    modprobe -r $M 2>/dev/null || true
    for v in $(dkms status $N | sed -nE "s#^$N/([^,: ]+).*#\1#p" | sort -u); do
        dkms remove "$N/$v" --all
        rm -f "/usr/src/$N-$v"/{tm1701_fan.c,Makefile,dkms.conf}
        rmdir "/usr/src/$N-$v" 2>/dev/null || true
    done
}

remove_all
if [ "$1" = remove ]; then echo "removed"; exit; fi
install -d "/usr/src/$N-$V"
install -m644 tm1701_fan.c Makefile dkms.conf "/usr/src/$N-$V/"
dkms add "$N/$V"
dkms install "$N/$V"        # later kernels are built automatically
modprobe $M
sleep 1
sensors 'tm1701_fan-*'
echo "Throttle level: $(cat /sys/devices/platform/$M/hwmon/hwmon*/throttle_level) (0 = no limit)"
