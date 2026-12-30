"""One-way telemetry to a local Meshtastic radio. Default is console preview."""
import argparse
import asyncio
import json
import math
import os
import time
from contextlib import ExitStack

from .service import Station, connect


def numeric(x, key, lo, hi):
    v = x.get(key)
    if type(v) in (int, float) and lo <= v <= hi and math.isfinite(v):
        return v


def status(x):
    def show(key, lo, hi, spec=".1f"):
        v = numeric(x, key, lo, hi)
        return "?" if v is None else format(v, spec)

    def mask(key):
        v = numeric(x, key, 0, 65535)
        return None if v is None or int(v) != v else int(v)

    def hexf(v):
        return "?" if v is None else f"{v:04X}"

    flags = mask("protect"), mask("alarm"), mask("error")
    if not any(numeric(x, key, 0, hi) is not None
               for key, hi in (("soc", 100), ("pv_w", 50000), ("protect", 65535), ("alarm", 65535))):
        return None, flags
    heat = x.get("heater")
    message = (
        f"SR {show('soc',0,100,'.0f')}% {show('v',0,80,'.2f')}V {show('a',-999,999)}A "
        f"PV {show('pv_w',0,50000,'.0f')}W NTC {show('ntc1_c',-55,125)}/{show('ntc2_c',-55,125)}C "
        f"MPPT {show('temp_c',-55,150)}C EXT {show('probe1_c',-55,125)}C "
        f"Heat {'ON' if heat is True else 'OFF' if heat is False else '?'} "
        f"BMS {hexf(flags[0])} Alarm {hexf(flags[1])} VE {flags[2] if flags[2] is not None else '?'}"
    )
    return message, flags


class Schedule:
    """Send current status every 15 min. Coalesce fault changes, at most one packet per 2 min."""
    def __init__(self):
        self.last = -math.inf
        self.flags = None

    def due(self, x, now):
        message, flags = status(x)
        if not message or now-self.last < 120:
            return None
        if now-self.last < 900 and flags == self.flags:
            return None
        self.last, self.flags = now, flags
        return message


def transmit(radio, message):
    # Require an explicitly named, keyed secondary channel. No primary fallback.
    if not radio.isConnected.is_set():
        raise RuntimeError("Radio disconnected")
    channels = [c for c in radio.localNode.channels or [] if c.settings.name == "Sunrail"]
    if len(channels) != 1:
        raise RuntimeError("Expected one Sunrail channel")
    ch = channels[0]
    config = ch.settings
    if (ch.role != 2 or not 1 <= ch.index <= 7 or
            len(config.psk) != 32 or len(set(config.psk)) < 2 or
            config.uplink_enabled or config.downlink_enabled):
        raise RuntimeError("Require a private Sunrail secondary, random 256-bit key, MQTT bridging off")
    radio.sendText(message, channelIndex=ch.index, wantAck=False)


def bench(line):
    try:
        x = json.loads(line)
    except (ValueError, RecursionError):
        return {}
    if not isinstance(x, dict) or x.get("sunrail_bench") != 1:
        return {}
    return {k: x.get(k) for k in ("v", "a", "soc", "protect", "ntc1_c", "ntc2_c", "temp_c", "pv_w", "error")}


async def run(args):
    with ExitStack() as stack:
        radio = None
        if args.transmit:
            from meshtastic.serial_interface import SerialInterface
            radio = SerialInterface(devPath=args.radio, timeout=45)
            stack.callback(radio.close)
        if args.monitor:
            from serial import Serial
            source = stack.enter_context(Serial(args.monitor, 115200, timeout=3))
            source.reset_input_buffer()
        else:
            station = Station(":memory:", int(os.getenv("STALE_SECONDS", "20")))
            stack.callback(station.db.close)
            mqtt = connect(station)
            stack.callback(mqtt.loop_stop)
            stack.callback(mqtt.disconnect)
            await asyncio.sleep(5)
        schedule = Schedule()
        while True:
            if args.monitor:
                line = await asyncio.to_thread(source.read_until, b"\n", 512)
                sample = bench(line) if line.endswith(b"\n") else {}
            else:
                sample = station.snapshot()
                # Wait for fresh data rather than sending a partial boot snapshot.
                if schedule.flags is None and sample["pv_w"] is None and sample["soc"] is None:
                    await asyncio.sleep(1)
                    continue
            message = schedule.due(sample, time.monotonic())
            if message:
                if radio:
                    await asyncio.to_thread(transmit, radio, message)
                else:
                    print("PREVIEW", message, flush=True)
            if not args.monitor:
                await asyncio.sleep(2)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--monitor", help="Bench USB serial path instead of MQTT")
    p.add_argument("--radio", help="Heltec Meshtastic USB serial path")
    p.add_argument("--transmit", action="store_true", help="Enable outbound messages")
    a = p.parse_args()
    if bool(a.radio) != a.transmit or (a.radio and a.monitor and os.path.realpath(a.radio)==os.path.realpath(a.monitor)):
        p.error("Use --transmit and --radio together, with distinct serial ports")
    asyncio.run(run(a))
