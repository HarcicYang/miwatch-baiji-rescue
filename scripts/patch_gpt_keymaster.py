#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-MITNC-1.0
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
"""
Rename the GPT "keymaster" partition entry (default: keymaster -> keymasteX)
in both primary and backup GPT dumps and recompute all GPT CRC32 checksums.

Renaming "keymaster" causes stock baiji LK (aboot) to fall back from VB_M
(broken Keymaster RPMB path) to VB_L (direct eMMC devinfo unlock), without
modifying aboot, sbl1, tz, or any partition data.
"""

import argparse
import hashlib
import struct
import sys
import zlib
from pathlib import Path

SECTOR_SIZE = 512
GPT_SIG = b"EFI PART"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def verify_and_patch_table(
    buf: bytearray,
    hdr_off: int,
    entries_off: int,
    old_name: str,
    new_name: str,
    label: str,
) -> int:
    sig = bytes(buf[hdr_off : hdr_off + 8])
    if sig != GPT_SIG:
        raise ValueError(f"{label}: missing EFI PART signature at offset {hdr_off:#x}")

    hdr_size, orig_hdr_crc = struct.unpack_from("<II", buf, hdr_off + 12)
    if hdr_size < 92 or hdr_size > SECTOR_SIZE:
        raise ValueError(f"{label}: unexpected GPT header size {hdr_size}")

    num_entries, entry_size, orig_arr_crc = struct.unpack_from("<III", buf, hdr_off + 80)
    arr_len = num_entries * entry_size
    if entries_off < 0 or entries_off + arr_len > len(buf):
        raise ValueError(f"{label}: partition entry array out of bounds")

    # Verify original CRCs before touching anything
    calc_arr_crc = zlib.crc32(buf[entries_off : entries_off + arr_len]) & 0xFFFFFFFF
    if calc_arr_crc != orig_arr_crc:
        raise ValueError(
            f"{label}: original entry array CRC mismatch "
            f"(stored={orig_arr_crc:#010x} calc={calc_arr_crc:#010x})"
        )

    hdr_copy = bytearray(buf[hdr_off : hdr_off + hdr_size])
    struct.pack_into("<I", hdr_copy, 16, 0)
    calc_hdr_crc = zlib.crc32(hdr_copy) & 0xFFFFFFFF
    if calc_hdr_crc != orig_hdr_crc:
        raise ValueError(
            f"{label}: original header CRC mismatch "
            f"(stored={orig_hdr_crc:#010x} calc={calc_hdr_crc:#010x})"
        )

    old_utf16 = old_name.encode("utf-16le")
    new_utf16 = new_name.encode("utf-16le")
    if len(new_utf16) > 72:
        raise ValueError("GPT partition name exceeds 36 UTF-16LE characters")
    new_field = new_utf16.ljust(72, b"\x00")

    matches = []
    for idx in range(num_entries):
        off = entries_off + idx * entry_size
        type_guid = buf[off : off + 16]
        if type_guid == b"\x00" * 16:
            continue
        name_raw = bytes(buf[off + 56 : off + 128])
        name_str = name_raw.decode("utf-16le", errors="ignore").rstrip("\x00")
        if name_str == old_name:
            matches.append((idx, off))
        elif name_str == new_name:
            raise ValueError(f"{label}: target name '{new_name}' already exists at entry #{idx + 1}")

    if len(matches) != 1:
        raise ValueError(f"{label}: expected exactly 1 '{old_name}' entry, found {len(matches)}")

    idx, off = matches[0]
    buf[off + 56 : off + 128] = new_field

    new_arr_crc = zlib.crc32(buf[entries_off : entries_off + arr_len]) & 0xFFFFFFFF
    struct.pack_into("<I", buf, hdr_off + 88, new_arr_crc)
    struct.pack_into("<I", buf, hdr_off + 16, 0)
    new_hdr_crc = zlib.crc32(buf[hdr_off : hdr_off + hdr_size]) & 0xFFFFFFFF
    struct.pack_into("<I", buf, hdr_off + 16, new_hdr_crc)

    print(
        f"[{label}] entry #{idx + 1}: '{old_name}' -> '{new_name}' "
        f"(arr_crc {orig_arr_crc:#010x} -> {new_arr_crc:#010x}, "
        f"hdr_crc {orig_hdr_crc:#010x} -> {new_hdr_crc:#010x})"
    )
    return idx + 1


def main() -> int:
    ap = argparse.ArgumentParser(description="Patch baiji primary + backup GPT to rename keymaster.")
    ap.add_argument("--primary-in", required=True, type=Path, help="Input primary GPT (sectors 0..33, >= 17408 bytes)")
    ap.add_argument("--tail-in", required=True, type=Path, help="Input backup GPT tail (e.g. last 64 sectors, 32768 bytes)")
    ap.add_argument("--primary-out", required=True, type=Path, help="Output patched primary GPT")
    ap.add_argument("--tail-out", required=True, type=Path, help="Output patched backup GPT tail")
    ap.add_argument("--old-name", default="keymaster", help="Existing GPT entry name (default: keymaster)")
    ap.add_argument("--new-name", default="keymasteX", help="Replacement GPT entry name (default: keymasteX)")
    args = ap.parse_args()

    primary = bytearray(args.primary_in.read_bytes())
    tail = bytearray(args.tail_in.read_bytes())

    if len(primary) < 34 * SECTOR_SIZE:
        raise SystemExit(f"Primary GPT too small ({len(primary)} bytes; expected >= {34 * SECTOR_SIZE})")
    if len(tail) < 33 * SECTOR_SIZE or len(tail) % SECTOR_SIZE != 0:
        raise SystemExit(f"Backup GPT tail must be a multiple of 512 bytes and >= {33 * SECTOR_SIZE}")

    # Primary header is at LBA 1 (offset 512); entries start at LBA 2 (offset 1024).
    p_hdr_off = SECTOR_SIZE
    p_ent_lba = struct.unpack_from("<Q", primary, p_hdr_off + 72)[0]
    p_ent_off = p_ent_lba * SECTOR_SIZE

    # Backup header is always in the very last sector of the disk / tail dump.
    b_hdr_off = len(tail) - SECTOR_SIZE
    b_my_lba = struct.unpack_from("<Q", tail, b_hdr_off + 24)[0]
    b_ent_lba = struct.unpack_from("<Q", tail, b_hdr_off + 72)[0]
    tail_start_lba = b_my_lba - (len(tail) // SECTOR_SIZE - 1)
    b_ent_off = (b_ent_lba - tail_start_lba) * SECTOR_SIZE

    p_part = verify_and_patch_table(primary, p_hdr_off, p_ent_off, args.old_name, args.new_name, "primary")
    b_part = verify_and_patch_table(tail, b_hdr_off, b_ent_off, args.old_name, args.new_name, "backup")
    if p_part != b_part:
        raise SystemExit(f"Partition index mismatch between primary (#{p_part}) and backup (#{b_part})")

    args.primary_out.parent.mkdir(parents=True, exist_ok=True)
    args.tail_out.parent.mkdir(parents=True, exist_ok=True)
    args.primary_out.write_bytes(primary)
    args.tail_out.write_bytes(tail)

    print(f"Wrote {args.primary_out} ({len(primary)} bytes) sha256={sha256_bytes(primary)}")
    print(f"Wrote {args.tail_out} ({len(tail)} bytes) sha256={sha256_bytes(tail)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
