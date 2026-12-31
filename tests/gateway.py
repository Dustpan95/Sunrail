import asyncio
from datetime import date
import json
import socket
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from aiohttp.test_utils import TestClient, TestServer
from gateway.service import Station, dashboard, opc, bind_address, configure
import tempfile, os
from unittest.mock import patch


async def check():
    assert bind_address("127.0.0.1")=="127.0.0.1"
    assert bind_address("192.168.4.60",True)=="192.168.4.60"
    for host,lan in [("0.0.0.0",True),("192.168.4.60",False),("8.8.8.8",True),("::",True)]:
        try:bind_address(host,lan)
        except ValueError:pass
        else:raise AssertionError("invalid listener")
    with tempfile.TemporaryDirectory() as folder, patch.dict(os.environ,{},clear=True):
        f=Path(folder)/"setup.json"
        config=dict(version=1,broker="mqtt.test",port=1883,base="test/solar",tls=False,ttl=31,
                    opc="10.1.2.3",monitor=True)
        f.write_text(json.dumps(config))
        try:configure(f)
        except ValueError:pass
        else:raise AssertionError("LAN opt-in missing")
        os.environ["OPC_LAN"]="1"
        configure(f)
        assert os.environ["BASE_TOPIC"]=="test/solar" and os.environ["OPC_MONITOR"]=="1"
        f.write_text(json.dumps(dict(config,password="bad")))
        try:configure(f)
        except ValueError:pass
        else:raise AssertionError("unexpected settings")
    station = Station(":memory:")
    station.receive("victron/live", b'{"ok":true,"pv_w":120,"out_v":13.57}')
    station.receive("victron_ble/live", b'{"ok":true,"pv_w":130}')
    station.receive("jbd_ble/live", b'{"ok":true,"soc":15,"temps_c":[4.1,7]}')
    assert station.snapshot()["victron_ble_pv_w"]==130 and station.snapshot()["pv_w"]==120
    assert station.snapshot()["jbd_ble_ntc1_c"]==4.1 and station.snapshot()["soc"] is None
    station.receive("victron_ble/live", b'{"ok":false}')
    assert station.snapshot()["victron_ble_pv_w"] is None
    print("LAN opt-in, config, wired and BLE namespace separation passed")
    for day in range(2, 5):
        station.receive("energy", json.dumps({"clock_ok":True,"local_time":f"2026-01-0{day} 12:00",
            "yesterday":{"solar_bus_wh":3000, "metered_s":84000}}))
    weather = {"time":[f"2026-01-0{i}" for i in range(1,6)],"shortwave_radiation_sum":[18,18,18,18,9]}
    result = station.predict(weather, 1, .75, date(2026,1,4))
    assert result["learning_days"]==3 and result["kwh"]==1.5
    station.receive("bms/live", b'{"soc":60,"ok":true}', True)
    assert station.snapshot()["soc"] is None
    station.receive("bms/live", b'{"soc":56,"ok":true}')
    station.receive("plant", b'{"heater":true,"heater_permit":true,"charge_cold_only":true,"permit":false,"aux1":{"on":false}}')
    station.record(10)
    async with TestClient(TestServer(dashboard(station))) as client:
        assert "WebSocket" in await (await client.get("/")).text()
        assert (await (await client.get("/history")).json())[0][1]["soc"]==56
        async with client.ws_connect("/ws") as ws:
            live=(await ws.receive_json())["live"]
            assert live["heater"] and live["aux1"] is False and live["soc"]==56
            assert live["heater_permit"] and live["charge_cold_only"] and live["permit"] is False
    station.receive("availability", b"offline")
    assert station.snapshot()["soc"] is None
    station.receive("plant", b'{"ac_w":120}')
    station.ttl=0
    assert station.snapshot()["ac_w"] is None
    print("Forecast learning, offline quality, SQLite and live WebSocket passed.")
    if "--opc" in sys.argv:
        from asyncua import Client, ua
        station.ttl=60
        with socket.socket() as sock:
            sock.bind(("127.0.0.1",0))
            port=sock.getsockname()[1]
        pings=[]
        task=asyncio.create_task(opc(station,port,on_ready=lambda:pings.append(True)))
        try:
            for _ in range(120):
                if task.done():await task
                try:
                    async with Client(f"opc.tcp://127.0.0.1:{port}/sunrail/") as client:
                        idx=await client.get_namespace_index("urn:sunrail:telemetry")
                        tag=client.get_node(ua.NodeId("ac_w",idx))
                        for _ in range(30):
                            if await tag.read_value()==120:break
                            await asyncio.sleep(.1)
                        assert await tag.read_value()==120
                        try: await tag.write_value(200.)
                        except ua.UaStatusCodeError: pass
                        else: raise AssertionError("read-only tag accepted write")
                        assert pings
                        import math
                        station.receive("availability",b"offline")
                        for _ in range(30):
                            if math.isnan(await tag.read_value()):break
                            await asyncio.sleep(.1)
                        assert math.isnan(await tag.read_value())
                        print("OPC UA read, heartbeat, stale and write denial passed.")
                        break
                except OSError: await asyncio.sleep(.2)
            else: raise AssertionError("OPC UA server did not start")
        finally:
            task.cancel()
            await asyncio.gather(task,return_exceptions=True)
    station.db.close()


asyncio.run(check())
