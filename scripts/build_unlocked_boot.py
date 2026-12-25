#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-MITNC-1.0
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
"""
Build an unlocked boot.img for Xiaomi Mi Watch (baiji) from the user's own
stock boot.img dump and the compiled static km_bridge_init binary.

This script does not bundle any proprietary kernel or firmware. It extracts the
unmodified kernel and load addresses from the user-supplied stock boot.img,
packs a minimal gzip-compressed newc initramfs containing /init and /km_osver,
appends unlocked orange verified-boot cmdline flags (omitting
androidboot.keymaster=1 and skip_initramfs), and emits a ready-to-boot image.
"""

import argparse
import gzip
import hashlib
import struct
import sys
from pathlib import Path

BOOT_MAGIC = b"ANDROID!"


def cpio_newc_entry(name: str, data: bytes, mode: int, ino: int) -> bytes:
    name_bytes = name.encode("ascii") + b"\x00"
    hdr = (
        f"070701"
        f"{ino:08X}"
        f"{mode:08X}"
        f"{0:08X}"
        f"{0:08X}"
        f"{1:08X}"
        f"{0:08X}"
        f"{len(data):08X}"
        f"{0:08X}"
        f"{0:08X}"
        f"{0:08X}"
        f"{0:08X}"
        f"{len(name_bytes):08X}"
        f"{0:08X}"
    ).encode("ascii")
    entry = hdr + name_bytes
    if len(entry) % 4:
        entry += b"\x00" * (4 - (len(entry) % 4))
    entry += data
    if len(entry) % 4:
        entry += b"\x00" * (4 - (len(entry) % 4))
    return entry


def build_ramdisk_cpio_gz(init_bytes: bytes, osver: int) -> bytes:
    osver_txt = f"0x{osver:08x}\n".encode("ascii")
    cpio = (
        cpio_newc_entry("init", init_bytes, 0o100755, 1)
        + cpio_newc_entry("km_osver", osver_txt, 0o100644, 2)
        + cpio_newc_entry("TRAILER!!!", b"", 0, 0)
    )
    return gzip.compress(cpio, compresslevel=9, mtime=0)


def pad_to(data: bytes, page_size: int) -> bytes:
    rem = len(data) % page_size
    return data + (b"\x00" * (page_size - rem) if rem else b"")


def main() -> int:
    ap = argparse.ArgumentParser(description="Repack stock baiji boot.img with km_bridge_init ramdisk.")
    ap.add_argument("--stock-boot", required=True, type=Path, help="Path to user's backed-up stock boot.img")
    ap.add_argument("--init", required=True, type=Path, help="Path to compiled static bin/km_bridge_init")
    ap.add_argument("--output", required=True, type=Path, help="Output boot image path")
    ap.add_argument(
        "--extra-cmdline",
        default="androidboot.verifiedbootstate=orange androidboot.flash.locked=0",
        help="Extra kernel cmdline parameters to append",
    )
    args = ap.parse_args()

    stock = args.stock_boot.read_bytes()
    init_bytes = args.init.read_bytes()

    if len(stock) < 2048 or stock[:8] != BOOT_MAGIC:
        raise SystemExit(f"{args.stock_boot} is not a valid Android boot image (missing ANDROID! magic)")
    if init_bytes[:4] != b"\x7fELF":
        raise SystemExit(f"{args.init} is not an ELF executable")

    magic, ksz, kaddr, rsz, raddr, ssz, saddr, taddr, psz, extra, osver = struct.unpack_from("<8s10I", stock, 0)
    if psz not in (2048, 4096):
        raise SystemExit(f"Unsupported boot image page size: {psz}")
    if rsz != 0:
        print(f"Warning: stock boot.img has non-zero ramdisk size ({rsz:#x}); replacing ramdisk.", file=sys.stderr)
    if len(stock) < psz + ksz:
        raise SystemExit("Stock boot.img truncated before end of kernel")

    kernel = stock[psz : psz + ksz]
    ramdisk = build_ramdisk_cpio_gz(init_bytes, osver)
    new_rsz = len(ramdisk)

    orig_cmd = stock[64 : 64 + 512].split(b"\x00", 1)[0].decode("ascii")
    # Ensure conflicting flags are not duplicated
    tokens = [
        t
        for t in orig_cmd.split()
        if not t.startswith("androidboot.keymaster=")
        and t != "skip_initramfs"
        and not t.startswith("androidboot.verifiedbootstate=")
        and not t.startswith("androidboot.flash.locked=")
    ]
    if args.extra_cmdline.strip():
        tokens.extend(args.extra_cmdline.strip().split())
    new_cmd = " ".join(tokens)
    if len(new_cmd) >= 512:
        raise SystemExit(f"Resulting cmdline too long ({len(new_cmd)} >= 512 bytes)")

    # Android boot image v0 SHA-1 ID
    h = hashlib.sha1()
    h.update(kernel)
    h.update(struct.pack("<I", ksz))
    h.update(ramdisk)
    h.update(struct.pack("<I", new_rsz))
    h.update(b"")
    h.update(struct.pack("<I", 0))
    img_id = h.digest() + b"\x00" * 12

    hdr = bytearray(psz)
    struct.pack_into("<8s10I", hdr, 0, magic, ksz, kaddr, new_rsz, raddr, ssz, saddr, taddr, psz, extra, osver)
    hdr[48:64] = stock[48:64]
    hdr[64 : 64 + len(new_cmd)] = new_cmd.encode("ascii")
    hdr[576 : 576 + 32] = img_id

    out = bytes(hdr) + pad_to(kernel, psz) + pad_to(ramdisk, psz)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(out)

    os_a = (osver >> 25) & 0x7F
    os_b = (osver >> 18) & 0x7F
    os_c = (osver >> 11) & 0x7F
    patch_y = 2000 + ((osver >> 4) & 0x7F)
    patch_m = osver & 0xF

    print(f"Built {args.output} ({len(out)} bytes)")
    print(f"  sha256  : {hashlib.sha256(out).hexdigest()}")
    print(f"  os_ver  : {osver:#010x} (Android {os_a}.{os_b}.{os_c}, patch {patch_y:04d}-{patch_m:02d})")
    print(f"  kernel  : {ksz} bytes (unmodified from stock boot.img)")
    print(f"  ramdisk : {new_rsz} bytes (gzip cpio: /init + /km_osver)")
    print(f"  cmdline : {new_cmd}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
