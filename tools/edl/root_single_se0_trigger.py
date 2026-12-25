#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-MITNC-1.1
# Rights-Reserved: TDM reserved under EU 2019/790 Art. 4(3), subject to LICENSE
"""Move baiji from 05c6:900e to a fresh 05c6:9008 session over a root hub port."""

import argparse
import glob
import os
import struct
import sys
import time
from dataclasses import dataclass
from pathlib import Path

import usb.core
import usb.util


VID = 0x05C6
PID_900E = 0x900E
PID_9008 = 0x9008
PORT_RESET = 0x0004
QUALCOMM_USB_VIDS = {"05c6", "18d1", "2717"}


@dataclass(frozen=True)
class DirectPort:
    bus: int
    port: int
    name: str


def usb_sysfs():
    found = []
    for entry in glob.glob("/sys/bus/usb/devices/*"):
        base = Path(entry)
        try:
            vid = (base / "idVendor").read_text().strip()
            pid = (base / "idProduct").read_text().strip()
        except OSError:
            continue
        if vid in QUALCOMM_USB_VIDS:
            found.append((base.name, vid, pid))
    return sorted(found)


def direct_port_for(pid, bus=None):
    direct = []
    nested = []
    for name, vid, found_pid in usb_sysfs():
        if vid != "05c6" or found_pid != pid:
            continue
        if "." in name:
            if bus is None or name.startswith(f"{bus}-"):
                nested.append(name)
            continue
        try:
            bus_text, port_text = name.split("-", 1)
            bus_number = int(bus_text)
            port_number = int(port_text)
        except ValueError:
            continue
        if bus is not None and bus_number != bus:
            continue
        direct.append(DirectPort(bus_number, port_number, name))
    if len(direct) > 1:
        buses = {entry.bus for entry in direct}
        if len(buses) > 1:
            raise RuntimeError("multiple 900e devices found across buses; pass --bus")
        raise RuntimeError("multiple 900e devices found on the selected bus")
    if direct:
        return direct[0]
    if nested:
        raise RuntimeError("watch is behind an external hub; connect it to a host root port")
    return None


def wait_for_900e(bus, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        port = direct_port_for("900e", bus)
        if port is not None:
            return port
        time.sleep(0.05)
    return None


def hello_response(version, version_min, mode):
    return struct.pack("<12I", 0x02, 0x30, version, version_min, 0, mode, 1, 2, 3, 4, 5, 6)


def trigger_sahara_reset(bus):
    dev = usb.core.find(idVendor=0x05C6, idProduct=PID_900E, bus=bus)
    if dev is None:
        return False
    try:
        try:
            dev.detach_kernel_driver(0)
        except usb.core.USBError:
            pass
        dev.set_configuration()
        cfg = dev.get_active_configuration()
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
            print("NO_BULK_ENDPOINTS", flush=True)
            return False
        hello = b""
        for _ in range(5):
            try:
                hello = bytes(ep_in.read(0x1000, timeout=1000))
            except usb.core.USBError:
                hello = b""
            if hello:
                break
        if len(hello) < 0x30 or struct.unpack_from("<I", hello, 0)[0] != 1:
            print(f"NO_HELLO {hello.hex()}", flush=True)
            return False
        fields = struct.unpack_from("<12I", hello, 0)
        print(
            f"HELLO version={fields[2]} version_min={fields[3]} "
            f"max_packet={fields[4]:#x} mode={fields[5]}",
            flush=True,
        )
        ep_out.write(hello_response(fields[2], fields[3], 2), timeout=2000)
        try:
            ep_in.read(0x1000, timeout=1000)
        except usb.core.USBError:
            pass
        ep_out.write(struct.pack("<II", 0x07, 8), timeout=2000)
        try:
            response = bytes(ep_in.read(0x1000, timeout=1500))
            print(f"RESET_RX {response.hex()}", flush=True)
        except usb.core.USBError as error:
            print(f"RESET_RX_ERROR {error}", flush=True)
            return False
        if len(response) < 8 or struct.unpack_from("<I", response, 0)[0] != 8:
            print("INVALID_RESET_RESP", flush=True)
            return False
        return True
    finally:
        usb.util.dispose_resources(dev)


def port_status(root, port):
    return int.from_bytes(bytes(root.ctrl_transfer(0xA3, 0, 0, port, 4)), "little")


def parse_args():
    parser = argparse.ArgumentParser(
        description="Trigger baiji 900e -> 9008 over a directly attached root hub port."
    )
    parser.add_argument("--bus", type=int, help="USB bus number for the watch")
    parser.add_argument("--root-address", type=int, default=1, help="root hub USB address")
    parser.add_argument("--timeout", type=float, default=10.0, help="seconds to wait for 900e")
    parser.add_argument(
        "--settle-timeout", type=float, default=12.0, help="seconds to wait for 9008"
    )
    return parser.parse_args()


def main():
    args = parse_args()
    if os.geteuid() != 0:
        print("Run as root to issue USB root-hub port resets.", file=sys.stderr)
        return 8

    try:
        port = wait_for_900e(args.bus, args.timeout)
    except RuntimeError as error:
        print(str(error), file=sys.stderr)
        return 3
    if port is None:
        print("NO_900E", flush=True)
        return 3

    root = usb.core.find(bus=port.bus, address=args.root_address)
    if root is None:
        print("NO_ROOT_HUB", flush=True)
        return 2
    print(f"ROOT_PORT bus={port.bus} port={port.port} device={port.name}", flush=True)

    if not trigger_sahara_reset(port.bus):
        return 4

    split = time.monotonic()
    while time.monotonic() - split < 1.0:
        status = port_status(root, port.port)
        if not (status & 0x0001):
            print(f"SBL_DISCONNECTED {status:#x}", flush=True)
            break
        time.sleep(0.0005)
    else:
        print(f"SBL_DID_NOT_DISCONNECT {status:#x}", flush=True)
        return 5

    start = time.monotonic()
    fired = False
    while time.monotonic() - start < 3.0:
        try:
            root.ctrl_transfer(0x23, 3, PORT_RESET, port.port, 0)
            status = port_status(root, port.port)
            if (status & 0x0001) and (status & 0x0010):
                print(f"SE0_PULSE_STARTED {status:#x}", flush=True)
                fired = True
                break
        except usb.core.USBError:
            time.sleep(0.0002)
    if not fired:
        print("NO_SBL_CONNECT_SEEN", flush=True)
        return 6

    pulse_end = time.monotonic() + 0.2
    while time.monotonic() < pulse_end:
        status = port_status(root, port.port)
        if not (status & 0x0010):
            print(f"SE0_PULSE_ENDED {status:#x}", flush=True)
            break
        time.sleep(0.0005)

    before = usb_sysfs()
    saw_900e = False
    end = time.monotonic() + args.settle_timeout
    while time.monotonic() < end:
        current = usb_sysfs()
        if current != before:
            print(f"{time.strftime('%T')} USB {current}", flush=True)
            before = current
        if any(name == port.name and pid == "9008" for name, _, pid in current):
            print("READY_9008", flush=True)
            return 0
        if any(name == port.name and pid == "900e" for name, _, pid in current):
            saw_900e = True
        time.sleep(0.05)
    return 1 if saw_900e else 7


if __name__ == "__main__":
    raise SystemExit(main())
