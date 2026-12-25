#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-MITNC-1.1
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
"""Upload a user-supplied image to a fresh baiji 05c6:9008 Sahara session."""

import argparse
import struct
import sys
import time
from pathlib import Path

import usb.core
import usb.util


VID = 0x05C6
PID = 0x9008


def read_packet(ep_in, timeout=4000, verbose=False):
    try:
        return bytes(ep_in.read(0x1000, timeout=timeout))
    except usb.core.USBError as error:
        if verbose:
            print(f"RX_ERROR {error}", flush=True)
        return b""


def hello_resp(mode):
    return struct.pack("<12I", 2, 0x30, 2, 1, 0, mode, 1, 2, 3, 4, 5, 6)


def setup_endpoints(dev, force_configure=False):
    try:
        dev.detach_kernel_driver(0)
        print("detached kernel driver", flush=True)
    except usb.core.USBError as error:
        print(f"detach: {error}", flush=True)

    cfg = None
    if not force_configure:
        try:
            cfg = dev.get_active_configuration()
            print(f"using active configuration {cfg.bConfigurationValue}", flush=True)
        except usb.core.USBError as error:
            print(f"no active configuration: {error}", flush=True)
    if cfg is None or force_configure:
        try:
            dev.set_configuration()
            print("set_configuration ok", flush=True)
            cfg = dev.get_active_configuration()
        except usb.core.USBError as error:
            print(f"set_configuration: {error}", flush=True)
    if cfg is None:
        cfg = dev[0]
    try:
        usb.util.claim_interface(dev, 0)
    except usb.core.USBError as error:
        print(f"claim: {error}", flush=True)

    intf = cfg[(0, 0)]
    ep_in = usb.util.find_descriptor(
        intf,
        custom_match=lambda ep: usb.util.endpoint_direction(ep.bEndpointAddress)
        == usb.util.ENDPOINT_IN,
    )
    ep_out = usb.util.find_descriptor(
        intf,
        custom_match=lambda ep: usb.util.endpoint_direction(ep.bEndpointAddress)
        == usb.util.ENDPOINT_OUT,
    )
    if ep_in is None or ep_out is None:
        raise RuntimeError("Sahara interface has no bulk IN/OUT endpoint pair")
    for endpoint in (ep_in, ep_out):
        try:
            endpoint.clear_halt()
            print(f"cleared halt {endpoint.bEndpointAddress:#x}", flush=True)
        except usb.core.USBError as error:
            print(f"clear_halt {endpoint.bEndpointAddress:#x}: {error}", flush=True)
    return ep_in, ep_out


def receive_hello(ep_in):
    hello = read_packet(ep_in, timeout=3000, verbose=True)
    if len(hello) == 0:
        for _ in range(3):
            hello = read_packet(ep_in, timeout=1000, verbose=True)
            if hello:
                break
    return hello


def parse_args():
    parser = argparse.ArgumentParser(
        description="Upload an image to a fresh Qualcomm 05c6:9008 Sahara session."
    )
    parser.add_argument("--image", required=True, type=Path, help="user-supplied MSM8909 payload")
    parser.add_argument(
        "--watch", type=float, default=8.0, help="seconds to watch USB state after upload"
    )
    parser.add_argument(
        "--wait", type=float, default=0.0, help="seconds to wait for 9008 before starting"
    )
    parser.add_argument(
        "--timeout", type=float, default=30.0, help="overall Sahara upload timeout in seconds"
    )
    return parser.parse_args()


def main():
    args = parse_args()
    try:
        payload = args.image.read_bytes()
    except OSError as error:
        print(f"cannot read payload: {error}", file=sys.stderr)
        return 2
    if not payload:
        print("payload is empty", file=sys.stderr)
        return 2
    print(f"PAYLOAD {len(payload)} bytes", flush=True)

    deadline = time.monotonic() + args.wait
    dev = usb.core.find(idVendor=VID, idProduct=PID)
    while dev is None and time.monotonic() < deadline:
        time.sleep(0.2)
        dev = usb.core.find(idVendor=VID, idProduct=PID)
    if dev is None:
        print("NO_9008")
        return 2

    time.sleep(0.2)
    try:
        ep_in, ep_out = setup_endpoints(dev)
    except RuntimeError as error:
        print(error, file=sys.stderr)
        return 3

    hello = receive_hello(ep_in)
    print(f"HELLO len={len(hello)} hex={hello.hex()}", flush=True)
    if len(hello) < 0x30:
        print("NO_FRESH_HELLO; trying blind HELLO_RESP", flush=True)
        try:
            ep_out.write(hello_resp(0), timeout=2000)
            print("TX BLIND HELLO_RESP mode=0", flush=True)
        except usb.core.USBError as error:
            print(f"TX_BLIND_HELLO_RESP_ERROR {error}", flush=True)
            return 3
    else:
        ep_out.write(hello_resp(0), timeout=2000)
        print("TX HELLO_RESP mode=0", flush=True)

    deadline = time.monotonic() + args.timeout
    completed = False
    while time.monotonic() < deadline:
        packet = read_packet(ep_in, timeout=4000)
        if len(packet) < 8:
            continue
        command, length = struct.unpack_from("<II", packet, 0)
        print(f"RX cmd={command:#x} len={length:#x} raw={packet[:64].hex()}", flush=True)
        if command == 3 and len(packet) >= 20:
            _, _, image_id, offset, size = struct.unpack_from("<5I", packet, 0)
            print(
                f"  READ_DATA image={image_id:#x} offset={offset:#x} size={size:#x}",
                flush=True,
            )
            chunk = payload[offset : offset + size]
            if len(chunk) != size:
                print(f"  short payload: {len(chunk)} != {size}", flush=True)
                break
            ep_out.write(chunk, timeout=args.timeout * 1000)
        elif command == 4 and len(packet) >= 16:
            _, _, image_id, status = struct.unpack_from("<4I", packet, 0)
            print(f"  END_IMAGE image={image_id:#x} status={status:#x}", flush=True)
            if status == 0:
                print("TX DONE", flush=True)
                ep_out.write(struct.pack("<II", 5, 8), timeout=2000)
                done = read_packet(ep_in, timeout=5000)
                print(f"RX DONE_RESP len={len(done)} hex={done.hex()}", flush=True)
                completed = True
                break
            print("NONZERO_STATUS; trying RESET_REQ", flush=True)
            ep_out.write(struct.pack("<II", 7, 8), timeout=2000)
            reset = read_packet(ep_in, timeout=3000)
            print(f"RESET_RESP len={len(reset)} hex={reset.hex()}", flush=True)
            hello2 = read_packet(ep_in, timeout=5000)
            print(f"AFTER_RESET len={len(hello2)} hex={hello2.hex()}", flush=True)
            if len(hello2) >= 8 and struct.unpack_from("<I", hello2, 0)[0] == 1:
                ep_out.write(hello_resp(0), timeout=2000)
                print("TX HELLO_RESP mode=0 (after reset)", flush=True)
                continue
            break
        elif command == 1 and len(packet) >= 0x30:
            ep_out.write(hello_resp(0), timeout=2000)
            print("TX HELLO_RESP mode=0 (re-handshake)", flush=True)
        elif command == 6:
            print("  DONE_RESP", flush=True)

    if not completed:
        print("UPLOAD_NOT_COMPLETED", flush=True)

    print("waiting for device state change", flush=True)
    try:
        usb.util.dispose_resources(dev)
    except usb.core.USBError:
        pass

    before = None
    end = time.monotonic() + args.watch
    while time.monotonic() < end:
        current = sorted(
            {
                (found.idVendor, found.idProduct)
                for found in usb.core.find(find_all=True)
                if found.idVendor in (0x05C6, 0x18D1, 0x2717)
            }
        )
        if current != before:
            print(f"{time.strftime('%T')} USB {current}", flush=True)
            before = current
        time.sleep(0.2)
    return 0 if completed else 1


if __name__ == "__main__":
    raise SystemExit(main())
