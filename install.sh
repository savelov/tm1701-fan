#!/bin/bash
# sudo bash install.sh            install, load, start at every boot
# sudo bash install.sh remove     undo everything
set -e
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
N=tm1701-fan V=1.0 M=tm1701_fan S=/usr/src/tm1701-fan-1.0
cd "$(dirname "$(readlink -f "$0")")"
if [ "$1" = remove ]; then
    modprobe -r $M || true
    dkms remove $N/$V --all || true
    rm -f $S/{tm1701_fan.c,Makefile,dkms.conf}; rmdir $S 2>/dev/null || true
    echo "removed"; exit
fi
if dkms status $N/$V | grep -q .; then modprobe -r $M || true; dkms remove $N/$V --all; fi
install -d $S
install -m644 tm1701_fan.c Makefile dkms.conf $S/
dkms add $N/$V
dkms install $N/$V          # later kernels are built automatically
modprobe $M
sleep 1
sensors 'tm1701_fan-*'
