#!/bin/sh
# Tabbench 0.2 — passive capture and replay. No sysfs writes.
set -eu
umask 077
report(){
awk -F, '
function flag(s){print $1,$2,s; bad=1}
NR==1 {if($1!="uptime_s" || $6!="usb_uw" || $7!="battery_uw") exit 2; next}
{
 if ($6 !~ /^[0-9]+$/ || $7 !~ /^-?[0-9]+$/) {flag("UNAVAILABLE");next}
 p=$2; n[p]++; u[p]+=$6; b[p]+=$7
 if ($6<$7) flag("INCONSISTENT power balance")
 # Review heuristic only, not a safety threshold
 if (count && ($6-last>500000 || last-$6>500000)) flag("USB step >0.5W")
 if (NF>=23) {
   if ($19!=1 || $20!=1) flag("STALE or read error")
   if (count && ($14!=limit || $15!=settled || $13!=online)) flag("input state changed")
   limit=$14; settled=$15; online=$13
 }
 last=$6;count++
}
END{
 if(!count)exit 2
 for(p in n)printf "%s n=%d all-row means USB=%.4fW battery=%+.4fW residual=%.4fW\n",p,n[p],u[p]/n[p]/1e6,b[p]/n[p]/1e6,(u[p]-b[p])/n[p]/1e6
 print bad?"REVIEW: exclude run from efficiency ranking":"No flagged steps. Accuracy unverified."
}' "$1"
}
case ${1:-} in
report) report "${2:?provide CSV path}"; exit;;
capture) ;;
*) echo "Usage: sh $0 capture | report telemetry.csv"; exit 2;;
esac
test "$(hostname)" = tabserver
base=/sys/bus/platform/devices/tabserver-power
p=/sys/devices/system/cpu/cpufreq/policy0
dir="$HOME/tabbench-results"
mkdir -p "$dir"
dir=$(mktemp -d "$dir/passive.XXXXXX")
echo "$dir"
csv=$dir/telemetry.csv
echo uptime_s,phase,cpu_khz,cpu_mc,battery_dc,usb_uw,battery_uw,remaining_uw,usb_uv,usb_ua,battery_uv,battery_ua,online,programmed_ua,settled_ua,apsd_status,apsd_result,aicl,fresh,reads_ok,age_ms,charger_mc,end_s > "$csv"
for z in /sys/class/thermal/thermal_zone*; do
 if [ "$(cat "$z/type")" = cpuss1-thermal ]; then zone=$z; fi
done
for i in $(seq 1 60); do
 read -r t _ </proc/uptime
 f=$(cat "$p/scaling_cur_freq")
 c=$(cat "${zone:?CPU zone missing}/temp")
 for k in usb battery; do
   cat "/sys/class/power_supply/tabserver-$k/uevent" > "$dir/$i.$k"
 done
 cat "$base/diagnostics" > "$dir/$i.diag"
 cat "$base/safety" > "$dir/$i.safety"
 read -r end _ </proc/uptime
 awk -F= -v t="$t" -v e="$end" -v f="$f" -v c="$c" '
 function val(k){if(!(k in x))exit 3;return x[k]}
 BEGIN{OFS=","}
 FILENAME~/usb$/{x["u"$1]=$2;next}
 FILENAME~/battery$/{x["b"$1]=$2;next}
 {x[$1]=$2}
 END{
 a="POWER_SUPPLY_";u="u"a;b="b"a
 up=val(u"POWER_NOW");bp=val(b"POWER_NOW")
 print t,"passive",f,c,val(b"TEMP"),up,bp,up-bp,val(u"VOLTAGE_NOW"),val(u"CURRENT_NOW"),val(b"VOLTAGE_NOW"),val(b"CURRENT_NOW"),val(u"ONLINE"),val("input_current_programmed_ua"),val("input_current_settled_ua"),val("apsd_status_raw"),val("apsd_result_raw"),val("aicl_status_raw"),val("sample_fresh"),val("sample_reads_ok"),val("sample_age_ms"),val("charger_temp_mC"),e
 }' "$dir/$i.usb" "$dir/$i.battery" "$dir/$i.diag" "$dir/$i.safety" >>"$csv"
 sleep 1
done
report "$csv"
