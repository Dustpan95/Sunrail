"""Optional read-only Sunrail station. All writes stay on the device."""
import asyncio
import json
import math
import os
from pathlib import Path
import sqlite3
import statistics
import time
from datetime import date, timedelta
from aiohttp import web, ClientSession, ClientTimeout

# Public measurement names and the only MQTT topics consumed.
FIELDS = {
    "victron/live": "pv_w pv_v out_a limit_a stage error temp_c battery_temp_c",
    "bms/live": "soc v a remaining_ah capacity_ah cycles protect fets ntc1_c ntc2_c",
    "energy": "dc_load_w solar_direct_w ac_est_w",
    "plant": "heater heater_permit charge_cold_only permit probe1_c probe2_c cold_c hot_c alarm unacked first inverter_on ac_w dc_w eff_pct "
             "to_full_h to_reserve_h capacity_pct equiv_cycles discharged_ah idle_wh saved_est_wh sag_mohm",
}


def finite(v):
    return isinstance(v, (int, float)) and -1e10 < v < 1e10 and math.isfinite(v)


class Station:
    def __init__(self, path, ttl=20):
        self.db = sqlite3.connect(path)
        self.db.execute("CREATE TABLE IF NOT EXISTS minutes (minute INTEGER PRIMARY KEY, metrics TEXT)")
        self.db.execute("CREATE TABLE IF NOT EXISTS yield_wh (day TEXT PRIMARY KEY, wh REAL)")
        self.ttl = ttl
        self.live = {}
        self.forecast = {}
        self.last = None

    def receive(self, topic, payload, retained=False):
        if topic == "availability":
            if payload == b"offline":
                self.live.clear()
            return
        if topic not in FIELDS or retained or len(payload) > 4096:
            return
        try:
            packet = json.loads(payload)
        except (ValueError, RecursionError):
            return
        if not isinstance(packet, dict):
            return
        if topic.endswith("/live") and packet.get("ok") is not True:
            self.live.pop(topic, None)
            return
        values = {k: packet[k] for k in FIELDS[topic].split() if finite(packet.get(k))}
        if topic == "bms/live":
            temps = packet.get("temps_c")
            for i in (0, 1):
                key = f"ntc{i+1}_c"
                values.pop(key, None)
                if isinstance(temps, list) and len(temps)>i and finite(temps[i]):
                    values[key] = temps[i]
        if topic == "plant":
            for key in ("aux1", "aux2"):
                v = packet.get(key)
                if isinstance(v, dict) and isinstance(v.get("on"), bool):
                    values[key] = v["on"]
        self.live[topic] = (time.monotonic(), values)
        if topic == "energy" and packet.get("clock_ok"):
            y = packet.get("yesterday")
            if not isinstance(y, dict) or not finite(y.get("metered_s")) or y["metered_s"] < 22*3600:
                return
            if not finite(y.get("solar_bus_wh")) or y["solar_bus_wh"] < 0:
                return
            try:
                yesterday = date.fromisoformat(packet["local_time"][:10]) - timedelta(days=1)
            except (ValueError, TypeError, KeyError, OverflowError):
                return
            if self.last != yesterday:
                with self.db:
                    self.db.execute("INSERT OR REPLACE INTO yield_wh VALUES (?,?)",
                                    (yesterday.isoformat(), y["solar_bus_wh"]))
                self.last = yesterday

    def snapshot(self):
        now = time.monotonic()
        out = {k: None for names in FIELDS.values() for k in names.split()}
        out.update(aux1=None, aux2=None)
        for received, values in self.live.values():
            if now - received <= self.ttl:
                out.update(values)
        return out

    def record(self, minute):
        with self.db:
            self.db.execute("INSERT OR REPLACE INTO minutes VALUES (?,?)",
                            (minute, json.dumps(self.snapshot())))
            self.db.execute("DELETE FROM minutes WHERE minute<?", (minute-60*24*90+1,))

    def predict(self, daily, kwp, performance, today):
        # Daily horizontal irradiation is MJ/m². 3.6 MJ = 1 kWh.
        # A site factor learned from completed days absorbs orientation and shading.
        irradiation = {d: v/3.6 for d, v in zip(daily["time"], daily["shortwave_radiation_sum"])
                       if finite(v) and v >= 0}
        tomorrow = (today + timedelta(days=1)).isoformat()
        factors = [wh/1000/kwp/irradiation[d] for d, wh in self.db.execute("SELECT day,wh FROM yield_wh")
                   if d < today.isoformat() and irradiation.get(d, 0) >= 1 and wh > 0]
        ratio = min(1.4, max(.1, statistics.median(factors))) if len(factors) >= 3 else performance
        return {"date": tomorrow, "kwh": round(kwp*irradiation[tomorrow]*ratio, 2),
                "learning_days": len(factors), "generated": int(time.time())}


async def weather(station):
    if "ARRAY_KWP" not in os.environ:
        return
    kwp = float(os.environ["ARRAY_KWP"])
    ratio = float(os.getenv("PERFORMANCE", ".75"))
    if not (0 < kwp < 1000 and 0 < ratio <= 1):
        raise ValueError("Invalid array parameters")
    params = dict(latitude=float(os.environ["LATITUDE"]), longitude=float(os.environ["LONGITUDE"]),
                  timezone=os.getenv("SITE_ZONE", "auto"), daily="shortwave_radiation_sum",
                  past_days=14, forecast_days=2)
    while True:
        try:
            async with ClientSession(timeout=ClientTimeout(total=20)) as session:
                async with session.get("https://api.open-meteo.com/v1/forecast", params=params) as response:
                    response.raise_for_status()
                    daily = (await response.json())["daily"]
            station.forecast = station.predict(daily, kwp, ratio, date.fromisoformat(daily["time"][-2]))
        except Exception:
            station.forecast = {}
            print("Forecast unavailable. Check site configuration and connectivity.")
        await asyncio.sleep(10800)


async def opc(station, port):
    from asyncua import Server, ua
    server = Server()
    await server.init()
    server.set_endpoint(f"opc.tcp://127.0.0.1:{port}/sunrail/")
    server.set_security_policy([ua.SecurityPolicyType.NoSecurity])
    idx = await server.register_namespace("urn:sunrail:telemetry")
    folder = await server.nodes.objects.add_object(idx, "Sunrail")
    nodes = {}
    for name in station.snapshot():
        nodes[name] = await folder.add_variable(ua.NodeId(name, idx), name, float("nan"))
    async with server:
        while True:
            for name, value in station.snapshot().items():
                await nodes[name].write_value(float(value) if value is not None else float("nan"))
            await asyncio.sleep(1)


def dashboard(station):
    app = web.Application()

    async def stream(req):
        if req.headers.get("Origin") not in (None, "http://"+req.host):
            raise web.HTTPForbidden()
        ws = web.WebSocketResponse(heartbeat=15, max_msg_size=1024)
        await ws.prepare(req)
        try:
            while not ws.closed:
                await ws.send_json({"live": station.snapshot(), "forecast": station.forecast})
                try:
                    msg = await ws.receive(timeout=1)
                    if msg.type != web.WSMsgType.PONG:
                        break
                except asyncio.TimeoutError:
                    pass
        except ConnectionError:
            pass
        return ws

    async def home(req):
        return web.FileResponse(Path(__file__).with_name("index.html"))

    async def history(req):
        return web.json_response([[t, json.loads(m)] for t, m in station.db.execute(
            "SELECT minute, metrics FROM minutes ORDER BY minute DESC LIMIT 1440")])

    app.router.add_get("/", home)
    app.router.add_get("/ws", stream)
    app.router.add_get("/history", history)
    return app


def connect(station):
    import paho.mqtt.client as mqtt
    loop = asyncio.get_running_loop()
    root = os.getenv("BASE_TOPIC", "solar") + "/"
    if any(x in root for x in ("+", "#")):
        raise ValueError("Invalid topic")
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    if os.getenv("MQTT_USER"):
        client.username_pw_set(os.environ["MQTT_USER"], os.getenv("MQTT_PASSWORD"))
    if os.getenv("MQTT_CA"):
        client.tls_set(ca_certs=os.environ["MQTT_CA"])
    client.on_connect = lambda c, *_: c.subscribe([(root+k, 0) for k in (*FIELDS, "availability")])
    client.on_disconnect = lambda *_: loop.call_soon_threadsafe(station.live.clear)
    client.on_message = lambda c, ctx, m: loop.call_soon_threadsafe(
        station.receive, m.topic[len(root):], m.payload, m.retain)
    client.connect_async(os.getenv("MQTT_HOST", "localhost"), int(os.getenv("MQTT_PORT", "1883")))
    client.loop_start()
    return client


async def run():
    station = Station(os.getenv("DB_PATH", "sunrail.sqlite"), int(os.getenv("STALE_SECONDS", "20")))
    client = connect(station)
    runner = web.AppRunner(dashboard(station))
    await runner.setup()
    await web.TCPSite(runner, "127.0.0.1", 8765).start()

    async def archive():
        while True:
            station.record(int(time.time()/60))
            await asyncio.sleep(60-time.time()%60)
    try:
        await asyncio.gather(archive(), opc(station, 4840), weather(station))
    finally:
        client.disconnect()
        client.loop_stop()
        await runner.cleanup()
        station.db.close()


if __name__ == "__main__":
    asyncio.run(run())
