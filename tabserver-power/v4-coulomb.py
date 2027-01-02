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
from datetime import datetime

DESIGN_MAH = 4850
RESISTANCE = 0.3784

with open("v4-telemetry-20270101-152229.csv") as f:
    rows = list(csv.DictReader(f))

def voltage_estimate(row):
    v = float(row["voltage_V"])
    i = float(row["current_mA"]) / 1000
    temp = float(row["temperature_C"])

    corrected = v - i * RESISTANCE

    a = estimate(corrected, temp, "v1")
    b = estimate(corrected, temp, "v2")

    if a is None or b is None:
        return None

    return (a + b) / 2

seed = median([
    voltage_estimate(row)
    for row in rows[:7]
])

charge = seed / 100 * DESIGN_MAH
initial_charge = charge

previous = rows[6]

print(f"Initial estimated SOC: {seed:.3f}%")
print()
print("Time      Voltage SOC    Integrated SOC    Net charge")

for row in rows[7:]:
    t1 = datetime.strptime(previous["time"], "%H:%M:%S")
    t2 = datetime.strptime(row["time"], "%H:%M:%S")

    dt = (t2 - t1).total_seconds()

    i1 = float(previous["current_mA"])
    i2 = float(row["current_mA"])

    if 0 < dt <= 8:
        average_current = (i1 + i2) / 2
        charge += average_current * dt / 3600

    charge = max(0, min(DESIGN_MAH, charge))

    soc = charge / DESIGN_MAH * 100
    voltage_soc = voltage_estimate(row)

    print(
        f'{row["time"]} '
        f'{voltage_soc:10.2f}% '
        f'{soc:15.3f}% '
        f'{charge-initial_charge:+10.3f} mAh'
    )

    previous = row

print("\nFinal estimated SOC:", round(soc, 3), "%")
