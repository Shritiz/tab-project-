#!/bin/sh
set -eu
: "${1:?Pass user@tablet-host}"
ssh -o ConnectTimeout=5 -- "$1" 'hostname; uname -r; uptime; cat /sys/module/tabserver_power/version; cat /sys/bus/platform/devices/tabserver-power/safety'
