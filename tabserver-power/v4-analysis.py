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



from statistics import median

with open("v4-telemetry-20270101-152229.csv") as f:
    rows = list(csv.DictReader(f))

def point(group):
    return (
        median(float(r["voltage_V"]) for r in group),
        median(float(r["current_mA"]) for r in group) / 1000
    )

vc, ic = point(rows[1:7])
vd, idis = point(rows[9:15])
vr, ir = point(rows[16:29])

r1 = (vc - vd) / (ic - idis)
r2 = (vr - vd) / (ir - idis)

resistance = (r1 + r2) / 2

print("Effective resistance:", round(resistance, 4), "ohms")
print()

print("Time      Raw SOC    Corrected V    Estimated SOC")

for row in rows:
    v = float(row["voltage_V"])
    i = float(row["current_mA"]) / 1000
    temp = float(row["temperature_C"])

    corrected = v - i * resistance

    a = estimate(corrected, temp, "v1")
    b = estimate(corrected, temp, "v2")

    if a is None or b is None:
        continue

    # Use a fixed midpoint model to avoid switching
    # curves every time the charger is disconnected.
    pct = (a + b) / 2

    print(
        f'{row["time"]} '
        f'{float(row["apparent_percent"]):8.1f}% '
        f'{corrected:12.4f} V '
        f'{pct:12.1f}%'
    )
