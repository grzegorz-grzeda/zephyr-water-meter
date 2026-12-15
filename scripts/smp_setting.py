#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Write one setting on a board over SMP/UDP, then optionally restart it.

    scripts/smp_setting.py IP KEY VALUE [--reset]

KEY without "app/" (e.g. min_amp). Only the keys the firmware allows (no
passwords, token or Wi-Fi; see src/smp_hooks.c) are accepted; the value
applies after a restart. Needs smpclient (pip install smpclient).
"""
import argparse
import asyncio

from smpclient import SMPClient
from smpclient.generics import error, success
from smpclient.requests.os_management import ResetWrite
from smpclient.requests.settings_management import WriteSetting
from smpclient.transport.udp import SMPUDPTransport


async def run(ip, key, value, reset):
    async with SMPClient(SMPUDPTransport(), ip, timeout_s=10) as client:
        rsp = await client.request(WriteSetting(name=f"app/{key}", val=value.encode()))
        if error(rsp):
            raise SystemExit(f"refused: {rsp}")
        print(f"app/{key} = {value} stored")
        if reset:
            rsp = await client.request(ResetWrite())
            print("restarting" if success(rsp) else f"reset failed: {rsp}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("ip")
    ap.add_argument("key")
    ap.add_argument("value")
    ap.add_argument("--reset", action="store_true", help="restart so the value applies")
    a = ap.parse_args()
    asyncio.run(run(a.ip, a.key, a.value, a.reset))


if __name__ == "__main__":
    main()
