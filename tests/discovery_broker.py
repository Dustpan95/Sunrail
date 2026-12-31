"""Send the actual serialized discovery packets to a loopback broker and reconnect."""
import asyncio
import json
import socket
import subprocess
import sys

from amqtt.broker import Broker
import paho.mqtt.client as mqtt

async def main():
    packets = subprocess.check_output([sys.argv[1], "publish"], text=True)
    expected = dict(line.split(" ", 1) for line in packets.splitlines())
    assert len(expected)==21
    with socket.socket() as sock:
        sock.bind(("127.0.0.1",0))
        port = sock.getsockname()[1]
    broker = Broker({"listeners":{"default":{"type":"tcp","bind":f"127.0.0.1:{port}"}},
                     "plugins":{"amqtt.plugins.authentication.AnonymousAuthPlugin":{"allow_anonymous":True}}})
    await broker.start()
    loop=asyncio.get_running_loop()
    clients=[]
    def connect(on_message=None):
        client=mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
        if on_message:
            client.on_message=on_message
            client.on_connect=lambda c,*_: c.subscribe("homeassistant/sensor/+/config")
        client.connect("127.0.0.1",port)
        client.loop_start()
        clients.append(client)
        return client
    try:
        pub=connect()
        for topic,payload in expected.items():
            info=pub.publish(topic,payload,qos=1,retain=True)
            await asyncio.to_thread(info.wait_for_publish,4)
            assert info.is_published()
        received=asyncio.Queue()
        def receive(client, userdata, message):
            loop.call_soon_threadsafe(received.put_nowait,message)
        connect(receive)
        for _ in range(len(expected)):
            message=await asyncio.wait_for(received.get(),5)
            doc=json.loads(message.payload)
            assert message.retain and doc==json.loads(expected[message.topic])
            assert doc["state_topic"].startswith("sunrail-bench/") and not doc.get("command_topic")
        for topic in expected:
            pub.publish(topic,b"",retain=True)
        for _ in range(len(expected)):
            message=await asyncio.wait_for(received.get(),5)
            assert message.payload==b"" and message.topic in expected
        print("Broker retained discovery, late subscriber and removals passed")
    finally:
        for c in clients:
            c.disconnect()
            await asyncio.to_thread(c.loop_stop)
        await broker.shutdown()

asyncio.run(main())
