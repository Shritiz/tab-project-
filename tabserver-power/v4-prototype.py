import re
import csv
import subprocess
from pathlib import Path
from datetime import datetime

source = Path("stock-dtb/boot.img-000.dts").read_text()
source = source.split("qcom,atl_4850mah {", 1)[1]

profiles = {}

for version in ("v1", "v2"):
    block = re.search(
        rf"qcom,pc-temp-{version}-lut\s*\{{(.*?)\}};",
        source, re.S
    ).group(1)

    def cells(key):
        return [
            int(x, 0) for x in re.search(
                key + r"\s*=\s*<(.*?)>",
                block, re.S
            ).group(1).split()
        ]

    temps = cells("qcom,lut-col-legend")
    temps = [x - 2**32 if x >= 2**31 else x for x in temps]

    soc = cells("qcom,lut-row-legend")
    data = cells("qcom,lut-data")

    assert len(data) == len(temps) * len(soc)

    profiles[version] = temps, soc, data


def estimate(voltage, temp, version):
    temps, soc, data = profiles[version]
    n = len(temps)

    if not temps[0] <= temp <= temps[-1]:
        return None

    for j in range(n - 1):
        if temps[j] <= temp <= temps[j + 1]:
            fraction = (temp - temps[j]) / (temps[j + 1] - temps[j])
            break

    curve = []

    for i in range(len(soc)):
        a = data[i*n+j]
        b = data[i*n+j+1]

        curve.append((a + (b-a)*fraction) / 10000)

    for i in range(len(curve) - 1):
        hi, lo = curve[i], curve[i+1]

        if hi > lo and lo <= voltage <= hi:
            f = (hi-voltage) / (hi-lo)
            return (soc[i] + (soc[i+1]-soc[i])*f) / 100

    return None


remote = r'''
b=/sys/class/power_supply/tabserver-battery
u=/sys/class/power_supply/tabserver-usb

for i in $(seq 1 30); do
    printf "%s|%s|%s|%s|%s|%s\n" \
        "$(date +%H:%M:%S)" \
        "$(cat "$b/status")" \
        "$(cat "$b/voltage_now")" \
        "$(cat "$b/current_now")" \
        "$(cat "$b/temp")" \
        "$(cat "$u/online")"

    sleep 2
done
'''

filename = "v4-telemetry-" + datetime.now().strftime("%Y%m%d-%H%M%S") + ".csv"

print("Starting 60-second test.", flush=True)
print("Keep the charger connected initially.", flush=True)

with open(filename, "w") as f:
    writer = csv.writer(f)
    writer.writerow([
        "time", "status", "voltage_V", "current_mA",
        "temperature_C", "usb_online", "apparent_percent"
    ])

    process = subprocess.Popen(
        ["ssh", "-o", "ConnectTimeout=5",
         "tappu@192.168.29.85", remote],
        stdout=subprocess.PIPE,
        text=True
    )

    try:
        for i, line in enumerate(process.stdout, 1):
            t, status, v, c, temp, online = line.strip().split("|")

            v = int(v) / 1e6
            c = int(c) / 1000
            temp = int(temp) / 10

            version = {
                "Charging": "v1",
                "Discharging": "v2"
            }.get(status)

            pct = estimate(v, temp, version) if version else None

            result = f"{pct:.1f}%" if pct is not None else "Unknown"

            print(
                f"{i:2d} {t} {status:15} {v:.4f} V "
                f"{c:+7.1f} mA {temp:.1f} C {result}",
                flush=True
            )

            writer.writerow([t, status, v, c, temp, online, pct])
            f.flush()

            if i == 5:
                print("\n>>> DISCONNECT THE CHARGER NOW <<<\n", flush=True)

            if i == 15:
                print("\n>>> RECONNECT THE CHARGER NOW <<<\n", flush=True)

    finally:
        if process.poll() is None:
            process.terminate()
        process.wait()

print("\nTest finished.")
print("Saved readings:", filename)
