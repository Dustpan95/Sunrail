"""Run with the compiled tests/outputs.cpp path. Synthetic devices and loopback MQTT only."""
import asyncio
import json
import os
import socket
import sys
from amqtt.broker import Broker
import paho.mqtt.client as mqtt


async def main():
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port = sock.getsockname()[1]
    broker = Broker({"listeners":{"default":{"type":"tcp","bind":f"127.0.0.1:{port}"}},
                     "plugins":{"amqtt.plugins.authentication.AnonymousAuthPlugin":{"allow_anonymous":True}}})
    await broker.start()
    app = await asyncio.create_subprocess_exec(sys.argv[1],"bridge",stdin=-1,stdout=-1)
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    loop = asyncio.get_running_loop()
    subscribed = asyncio.Event()
    commands = []
    client.on_connect = lambda c,*_:c.subscribe("solar/command")
    client.on_subscribe = lambda *_:loop.call_soon_threadsafe(subscribed.set)
    def receive(c,ctx,msg):
        commands.append(msg.payload)
        loop.call_soon_threadsafe(app.stdin.write,msg.payload+b"\n")
    client.on_message = receive
    client.connect("127.0.0.1",port)
    client.loop_start()
    challenge = None

    async def bridge():
        nonlocal challenge
        while line:=await app.stdout.readline():
            topic, payload = line.decode().strip().split(" ",1)
            if topic=="control":
                challenge = payload
            client.publish("solar/"+topic, payload)
    async def announce():
        while True:
            if challenge:
                client.publish("solar/control", challenge)
            await asyncio.sleep(.15)
    tasks=[asyncio.create_task(fn()) for fn in (bridge,announce)]
    try:
        await asyncio.wait_for(subscribed.wait(),5)
        for op in ("victron.read","bms.read","inverter.on","inverter.read","inverter.off","inverter.read",
                   "victron.disable","victron.enable","bms.charge_off","bms.charge_on",
                   "bms.discharge_off","bms.discharge_on","victron.limit.15",
                   "bms.charge_only","bms.supply_only","bms.both_on","plant.read",
                   "aux1.off","aux1.auto","heater.off","heater.auto","plant.ack"):
            # Feed the previous ON packet to the real command verifier after OFF.
            if len(commands)==5:
                client.publish("solar/command",commands[2])
                await asyncio.sleep(.15)
            proc=await asyncio.create_subprocess_exec(
                sys.executable,"tools/sunrail.py",op,"--host","127.0.0.1","--port",str(port),"--confirm",
                env={"SUNRAIL_KEY":"x"*32}, stdout=-1)
            raw,_=await asyncio.wait_for(proc.communicate(),20)
            assert proc.returncode==0,raw
            messages=[json.loads(line) for line in raw.splitlines()]
            out=messages[-1]
            if op.startswith(("victron.","bms.")) and not op.endswith(".read"):
                assert [m["result"] for m in messages]==["accepted","verified"],messages
                expected={"victron.disable":4,"victron.enable":1,
                          "bms.charge_off":2,"bms.discharge_off":1,"victron.limit.15":1,
                          "bms.charge_only":1,"bms.supply_only":2}
                if op=="victron.limit.15": assert out["data"]["limit_a"]==15
                assert out["data"]["mode" if op.startswith("victron") else "fets"]==expected.get(op,3)
            if op=="plant.read":
                assert out["result"]=="snapshot" and "alarm" in out["data"]
            if op.startswith(("aux","heater")) or op=="plant.ack":
                assert out["result"]=="output"
                if op.startswith("aux"): assert out["data"]["aux1"]["mode"]==int(op=="aux1.off")
            assert out["op"]==op
            if op.startswith("inverter"):
                assert out["data"]["contact"] == (len(commands) in (3,4))
            print(op,out["result"])
        assert len(commands)==23
        print("Loopback broker and Python client passed. Replayed ON after OFF was ignored.")
    finally:
        for t in tasks: t.cancel()
        client.disconnect()
        client.loop_stop()
        app.stdin.close()
        await app.wait()
        await broker.shutdown()


asyncio.run(main())
