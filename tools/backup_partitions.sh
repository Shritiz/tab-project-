#!/usr/bin/env bash
# Lenovo TB-X505X: selective, read-only eMMC backup over rooted TWRP ADB.
# Run from the tablet Git project. Never restores or writes a device partition.
set -euo pipefail
root="$(git rev-parse --show-toplevel)"
cd "$root"
exec python3 - <<'PY'
import datetime
import hashlib
import json
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import zlib

BLOCK = "/dev/block/mmcblk0"
BY_NAME = "/dev/block/bootdevice/by-name"
SECTOR = 512
EXPECTED_SECTORS = 30_777_344

# Exact partition order from this tablet's ADB diagnostics.
NAMES = """
modem fsc ssd sbl1 sbl1bak rpm rpmbak tz tzbak devcfg devcfgbak
dsp dspbak modemst1 modemst2 mlsp DDR fsg oemowninfo sec splash
aboot abootbak dtbo dtbobak vbmeta vbmetabak boot recovery devinfo
system vendor cache persist misc keystore config oem limits mota
dip mdtp mdtpbak syscfg mcfg cmnlib cmnlibbak cmnlib64 cmnlib64bak
keymaster keymasterbak apdp msadp dpo logdump lenovocust lenovoraw userdata
""".split()
SKIP = {"system", "vendor", "cache", "userdata"}
FIRST = ["persist", "modemst1", "modemst2", "fsg", "fsc", "oemowninfo",
         "devinfo", "config", "DDR", "boot", "dtbo", "vbmeta"]
PARTS = FIRST + [n for n in NAMES if n not in SKIP and n not in FIRST]
assert len(NAMES) == 58 and len(set(PARTS)) == len(PARTS) == 54

def fail(message):
    raise RuntimeError(message)

def adb_text(command):
    result = subprocess.run(["adb", "shell", command], check=True,
                            stdout=subprocess.PIPE)
    return result.stdout.decode("utf-8", errors="strict").strip()

def hash_file(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def read_sectors(start, count):
    if start < 0 or count < 1 or start + count > EXPECTED_SECTORS:
        fail(f"Invalid GPT read range: {start}, {count}")
    if count * SECTOR > 16 * 1024 * 1024:
        fail("Unexpectedly large GPT read")
    # Suppress dd's statistics so stdout contains only the raw sectors.
    cmd = f"dd if={BLOCK} bs={SECTOR} skip={start} count={count} 2>/dev/null"
    raw = subprocess.run(["adb", "exec-out", cmd], check=True,
                         stdout=subprocess.PIPE).stdout
    if len(raw) != count * SECTOR:
        fail(f"GPT read length mismatch at LBA {start}")
    again = subprocess.run(["adb", "exec-out", cmd], check=True,
                           stdout=subprocess.PIPE).stdout
    if raw != again:
        fail(f"GPT sector data changed or transfer corrupted at LBA {start}")
    return raw

def parse_header(raw, expected_lba):
    if len(raw) != SECTOR or raw[:8] != b"EFI PART":
        fail(f"No valid GPT signature at LBA {expected_lba}")
    hsize, stored_crc = struct.unpack_from("<II", raw, 12)
    if not 92 <= hsize <= SECTOR:
        fail("Invalid GPT header size")
    temp = bytearray(raw[:hsize])
    temp[16:20] = b"\0" * 4
    if zlib.crc32(temp) & 0xffffffff != stored_crc:
        fail(f"GPT header CRC mismatch at LBA {expected_lba}")
    current, alternate, first, last = struct.unpack_from("<QQQQ", raw, 24)
    entries_lba, entry_count, entry_bytes, entries_crc = struct.unpack_from(
        "<QIII", raw, 72)
    if current != expected_lba or not 0 <= alternate < EXPECTED_SECTORS:
        fail("GPT header LBA mismatch")
    if not 2 <= first <= last < EXPECTED_SECTORS - 1:
        fail("Invalid GPT usable LBA range")
    if not (1 <= entry_count <= 16384 and
            128 <= entry_bytes <= 4096 and entry_bytes % 128 == 0):
        fail("Unexpected GPT entry size/count")
    array_size = entry_count * entry_bytes
    array_sectors = (array_size + SECTOR - 1) // SECTOR
    if not (entries_lba + array_sectors <= first or entries_lba > last):
        fail("GPT entry array overlaps usable partition space")
    return dict(current=current, alternate=alternate, first=first, last=last,
                disk_guid_hex=raw[56:72].hex(), entries_lba=entries_lba,
                entry_count=entry_count, entry_bytes=entry_bytes,
                entries_crc=entries_crc, array_size=array_size,
                array_sectors=array_sectors)

def backup_gpt(dest, layout, add_hash):
    print("Backing up primary and secondary GPT (read-only)...", flush=True)
    gptdir = dest / "gpt"
    gptdir.mkdir()
    mbr = read_sectors(0, 1)
    ph = read_sectors(1, 1)
    bh = read_sectors(EXPECTED_SECTORS - 1, 1)
    p = parse_header(ph, 1)
    b = parse_header(bh, EXPECTED_SECTORS - 1)
    if p["alternate"] != b["current"] or b["alternate"] != p["current"]:
        fail("Primary/secondary GPT header pointers do not agree")
    for key in ("first", "last", "disk_guid_hex", "entry_count",
                "entry_bytes", "entries_crc"):
        if p[key] != b[key]:
            fail(f"Primary/secondary GPT mismatch: {key}")
    pa = read_sectors(p["entries_lba"], p["array_sectors"])
    ba = read_sectors(b["entries_lba"], b["array_sectors"])
    if pa[:p["array_size"]] != ba[:b["array_size"]]:
        fail("Primary and secondary GPT partition entries differ")
    for h, raw in ((p, pa), (b, ba)):
        if zlib.crc32(raw[:h["array_size"]]) & 0xffffffff != h["entries_crc"]:
            fail("GPT partition array CRC mismatch")
    if mbr[510:512] != b"\x55\xaa":
        fail("Protective MBR signature missing")
    found = {}
    for i in range(p["entry_count"]):
        entry = pa[i*p["entry_bytes"]:(i+1)*p["entry_bytes"]]
        if entry[:16] == bytes(16):
            continue
        start, end = struct.unpack_from("<QQ", entry, 32)
        name = entry[56:128].decode("utf-16-le").split("\0", 1)[0]
        found[i+1] = (name, start, end - start + 1)
    if set(found) != set(range(1, 59)):
        fail("GPT does not contain the expected 58 entries")
    for i, name in enumerate(NAMES, 1):
        start, count = layout[name]
        if found[i] != (name, start, count):
            fail(f"GPT and live kernel disagree on partition {i}: {name}")
    for filename, raw in (
        ("protective-mbr.bin", mbr),
        ("primary-header.bin", ph),
        ("primary-entries.bin", pa),
        ("backup-header.bin", bh),
        ("backup-entries.bin", ba),
    ):
        path = gptdir / filename
        path.write_bytes(raw)
        add_hash(path)
    info = dict(sector_bytes=SECTOR, disk_sectors=EXPECTED_SECTORS,
                primary=p, backup=b, partitions_verified=len(found),
                raw_files_are_separate=True)
    metadata = gptdir / "layout.json"
    metadata.write_text(json.dumps(info, indent=2) + "\n")
    add_hash(metadata)
    print("VERIFIED: both GPT headers, CRCs, arrays and all 58 live entries.",
          flush=True)

def main():
    os.umask(0o077)
    if adb_text("id -u") != "0":
        fail("Root ADB access is required. Boot TWRP and keep system read-only.")
    if not adb_text("getprop ro.twrp.version"):
        state = subprocess.check_output(["adb", "get-state"], text=True).strip()
        if state != "recovery":
            fail("The connected device is not identified as TWRP/recovery.")
    if adb_text("cat /sys/class/block/mmcblk0/size") != str(EXPECTED_SECTORS):
        fail("Unexpected eMMC sector count; wrong device or storage variant.")
    if adb_text("cat /sys/class/block/mmcblk0/queue/logical_block_size") != "512":
        fail("Expected a 512-byte logical sector.")
    if not adb_text("command -v sha256sum"):
        fail("TWRP lacks sha256sum; stop and choose a verified alternative.")
    if subprocess.check_output(
        ["git", "ls-files", "--", "backups/partitions"], text=True).strip():
        fail("Some backup files are already Git-tracked. Correct this first.")

    # Match every named block device and capture the actual live layout.
    commands = []
    for i, name in enumerate(NAMES, 1):
        commands.append(
            f'printf "%s\\t%s\\t%s\\t%s\\n" "{name}" '
            f'"$(readlink -f {BY_NAME}/{name})" '
            f'"$(cat /sys/class/block/mmcblk0p{i}/start)" '
            f'"$(cat /sys/class/block/mmcblk0p{i}/size)"')
    rows = adb_text("; ".join(commands)).splitlines()
    if len(rows) != 58:
        fail("Could not read all 58 live partition records.")
    layout = {}
    for i, line in enumerate(rows, 1):
        name, path, start, size = line.split("\t")
        if (name != NAMES[i-1] or pathlib.PurePosixPath(path).name != f"mmcblk0p{i}"
                or not path.startswith("/dev/block/")):
            fail(f"Unexpected partition mapping at {i}: {name}")
        start, size = int(start), int(size)
        if start < 0 or size <= 0 or start + size > EXPECTED_SECTORS:
            fail(f"Unexpected partition size or start: {name}")
        layout[name] = (start, size)

    # Refuse to back up a selected partition if it is mounted read/write.
    selected_blocks = {f"mmcblk0p{NAMES.index(n)+1}" for n in PARTS}
    for line in adb_text("cat /proc/mounts").splitlines():
        fields = line.split()
        if len(fields) < 4 or "rw" not in fields[3].split(","):
            continue
        if not fields[0].startswith("/dev/block/"):
            continue
        resolved = adb_text("readlink -f " + "'" + fields[0] + "'")
        if pathlib.PurePosixPath(resolved).name in selected_blocks:
            fail(f"Selected partition mounted read/write: {fields[1]}")

    expected_bytes = sum(layout[n][1] * SECTOR for n in PARTS)
    dest = pathlib.Path("backups/partitions") / (
        "post-twrp-" + datetime.datetime.now().strftime("%Y%m%d-%H%M%S"))
    probe = dest / "persist.img"
    if subprocess.run(["git", "check-ignore", "-q", "--", str(probe)]).returncode:
        fail("Backup files are not Git-ignored. Add /backups/partitions/ first.")
    if shutil.disk_usage(".").free < expected_bytes + 128 * 1024 * 1024:
        fail("Not enough host disk space for the selected backup.")
    dest.mkdir(parents=True, exist_ok=False)
    manifest = dest / "manifest.tsv"
    checksums = dest / "SHA256SUMS.txt"
    manifest.write_text("partition\tstart_sector\tbytes\tstate\tsha256\n")

    def add_hash(path, digest=None):
        digest = digest or hash_file(path)
        with checksums.open("a") as f:
            f.write(f"{digest}  {path.relative_to(dest).as_posix()}\n")

    print(f"Destination: {dest}", flush=True)
    print(f"Planned: {len(PARTS)} images ({expected_bytes / 2**30:.3f} GiB) "
          "plus GPT. No full eMMC image.", flush=True)
    for part in PARTS:
        start, count = layout[part]
        expected = count * SECTOR
        path = dest / f"{part}.img"
        partial = dest / f"{part}.img.partial"
        remote_path = f"{BY_NAME}/{part}"
        print(f"Reading {part} ({expected:,} bytes)...", flush=True)
        with partial.open("xb") as f:
            subprocess.run(["adb", "exec-out", f"cat '{remote_path}'"],
                           check=True, stdout=f)
        if partial.stat().st_size != expected:
            fail(f"Size mismatch for {part}; partial retained at {partial}.")
        local = hash_file(partial)
        remote = adb_text(f"sha256sum '{remote_path}'").split()
        if not remote or not re.fullmatch(r"[0-9a-fA-F]{64}", remote[0]):
            fail(f"Could not get device checksum for {part}.")
        if local != remote[0].lower():
            fail(f"SHA-256 mismatch for {part}; partial retained.")
        partial.rename(path)
        add_hash(path, local)
        state = "post-flash" if part in {"recovery", "misc"} else "current-unmodified-by-project"
        with manifest.open("a") as f:
            f.write(f"{part}\t{start}\t{expected}\t{state}\t{local}\n")
        print(f"VERIFIED: {part}", flush=True)

    backup_gpt(dest, layout, add_hash)
    add_hash(manifest)
    note = dest / "README.txt"
    note.write_text(
        "Selective TB-X505X backup made in TWRP.\n"
        "Recovery and misc were already changed before this backup.\n"
        "All other images are from the current physical tablet, not a factory-clean guarantee.\n"
        "system, vendor, cache, userdata, boot hardware areas and RPMB are excluded.\n"
        "GPT files are raw separate records, not a ready-to-flash image.\n"
        "Keep this folder private and make a second offline copy.\n")
    add_hash(note)
    subprocess.run(["sha256sum", "-c", "SHA256SUMS.txt"], cwd=dest, check=True)
    print(f"\nSUCCESS: {len(PARTS)} verified partitions + primary/backup GPT.")
    print(f"Saved locally: {dest}")
    print("No device partition was written by this script.")

if __name__ == "__main__":
    try:
        main()
    except (Exception, KeyboardInterrupt) as exc:
        print(f"\nBACKUP STOPPED: {exc}", file=sys.stderr)
        print("Preserve partial files; do not assume the backup is complete.", file=sys.stderr)
        sys.exit(1)
PY
