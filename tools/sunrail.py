"""One signed Sunrail request. Use --ca and the TLS listener port for encrypted MQTT. Use an isolated LAN."""
import argparse
import hashlib
import hmac
import json
import os
import queue
import re
import secrets
import time

import paho.mqtt.client as mqtt

OPS = ("plant.read","plant.ack","heater.off","heater.auto","aux1.off","aux1.auto",
       "aux1.hand","aux2.off","aux2.auto","aux2.hand","victron.read", "victron.enable", "victron.disable", "bms.read",
       "bms.charge_on", "bms.charge_off", "bms.discharge_on", "bms.discharge_off",
       "bms.charge_only", "bms.supply_only", "bms.both_on",
       "inverter.read", "inverter.on", "inverter.off", "inverter.pulse") + tuple(
           f"victron.limit.{amps}" for amps in range(1, 31))


def signed(key, nonce, op):
    ident = secrets.token_hex(8)
    body = f"{nonce}\n{ident}\n{op}".encode("ascii")
    mac = hmac.new(key.encode("ascii"), body, hashlib.sha256).hexdigest()
    return dict(id=ident, op=op, nonce=nonce, mac=mac)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("operation", choices=OPS)
    p.add_argument("--host", required=True)
    p.add_argument("--port", type=int, default=1883)
    p.add_argument("--root", default="solar")
    p.add_argument("--confirm", action="store_true", help="Authorize one write")
    p.add_argument("--ca", help="Broker CA PEM for TLS with hostname verification")
    a = p.parse_args()
    if not a.operation.endswith(".read") and not a.confirm:
        p.error("Review the output and add --confirm for a single write.")
    key = os.getenv("SUNRAIL_KEY", "")
    if not re.fullmatch(r"[!-~]{32,64}", key):
        p.error("Set SUNRAIL_KEY to the configured signing key.")
    if not a.root or any(c in a.root for c in "+# ") or a.root.endswith("/"):
        p.error("Invalid base topic")
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, reconnect_on_failure=False)
    if a.ca:
        client.tls_set(ca_certs=a.ca)
    if os.getenv("MQTT_USER"):
        client.username_pw_set(os.environ["MQTT_USER"], os.getenv("MQTT_PASSWORD"))
    inbox = queue.Queue(maxsize=24)

    def message(_, __, msg):
        if not msg.retain and not inbox.full() and len(msg.payload)<=3072:
            inbox.put((msg.topic, msg.payload))

    client.on_message = message
    control, response = a.root+"/control", a.root+"/response"
    client.on_connect = lambda c, *_: c.subscribe([(control,0),(response,0)])
    client.connect(a.host, a.port)
    client.loop_start()
    request = None
    try:
        end = time.monotonic()+15
        while time.monotonic()<end:
            try:
                topic, raw = inbox.get(timeout=0.5)
            except queue.Empty:
                continue
            try:
                data = json.loads(raw)
            except (ValueError, UnicodeError):
                continue
            if not isinstance(data, dict):
                continue
            if topic == control and request is None:
                nonce = data.get("nonce")
                if (not isinstance(nonce,str) or not re.fullmatch("[0-9a-f]{32}",nonce)
                        or not isinstance(data.get("valid_ms"),int) or data["valid_ms"]<2500):
                    continue
                request = signed(key, nonce, a.operation)
                client.publish(a.root+"/command", json.dumps(request), qos=0, retain=False)
            elif (topic == response and request and data.get("id")==request["id"]
                  and data.get("op")==a.operation):
                print(json.dumps(data),flush=True)
                if data.get("result") != "accepted":
                    return 0 if data.get("result") in ("snapshot","verified","output") else 2
        raise SystemExit("No final response. Check device state before any retry.")
    finally:
        client.disconnect()
        client.loop_stop()


if __name__ == "__main__":
    raise SystemExit(main())
