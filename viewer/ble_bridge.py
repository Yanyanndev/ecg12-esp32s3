import argparse
import asyncio
import base64
import sys
from threading import Thread

from bleak import BleakClient, BleakScanner

NAME = "ESP32 EEG Device"
CHARACTERISTIC = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"

async def run(probe):
    for _ in range(3):
        devices = await BleakScanner.discover(timeout=4, return_adv=True)
        matches = [device for device, adv in devices.values()
                   if NAME in (device.name, adv.local_name)]
        if matches:
            break
    if not matches:
        raise RuntimeError("未发现 ESP32 EEG Device，请检查蓝牙和板子供电")
    if len(matches) > 1:
        raise RuntimeError("发现多块同名板，请只保留待测板开机")
    lost = asyncio.Event()
    async with BleakClient(matches[0], disconnected_callback=lambda _: lost.set()) as client:
        def receive(_, data):
            try:
                print("DATA " + base64.b64encode(data).decode("ascii"), flush=True)
            except OSError:
                lost.set()

        await client.start_notify(CHARACTERISTIC, receive)
        print(f"READY MTU={client.mtu_size}", flush=True)
        if probe:
            await asyncio.sleep(5)
        else:
            loop = asyncio.get_running_loop()
            def wait_for_stop():
                sys.stdin.readline()
                if not loop.is_closed():
                    loop.call_soon_threadsafe(lost.set)
            Thread(target=wait_for_stop, daemon=True).start()
            await lost.wait()
            if client.is_connected:
                await client.stop_notify(CHARACTERISTIC)

if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("--probe", action="store_true")
    try:
        asyncio.run(run(ap.parse_args().probe))
    except Exception as exc:
        print(f"ERROR {type(exc).__name__}: BLE 扫描或订阅失败，请检查电源、工作模式与附近同名设备", flush=True)
        raise SystemExit(1)
        sys.exit(1)
