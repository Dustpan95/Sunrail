from pathlib import Path
import sys
import inspect
import json
from types import SimpleNamespace as Obj
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from gateway.mesh import Schedule, bench, status, transmit
from gateway.service import Station

s = Station(":memory:")
s.receive("bms/live", b'{"ok":true,"temps_c":[-1,11],"soc":77,"protect":32,"secret":"ignore"}')
s.receive("victron/live", b'{"ok":true,"temp_c":33.4,"pv_w":111,"error":0}')
s.receive("plant", b'{"alarm":8,"heater":true}')
q = Schedule()
first = q.due(s.snapshot(), 0)
assert "77%" in first and "-1.0/11.0C" in first and "BMS 0020" in first and "Heat ON" in first
assert len(first)<160 and "secret" not in first
assert not q.due(s.snapshot(), 899)
assert q.due(s.snapshot(),900)==first
s.receive("plant", b'{"alarm":40,"heater":false}')
assert not q.due(s.snapshot(), 901)
assert "Heat OFF" in q.due(s.snapshot(),1020)
s.receive("availability",b"offline")
assert q.due(s.snapshot(),2500) is None
s.receive("plant",b'{"alarm":0}',True)
assert not q.due(s.snapshot(),2600)
assert not bench(b"boot") and not bench(b'{"soc":100}')
x = bench(b'{"sunrail_bench":1,"pv_w":200,"soc":null,"ntc1_c":1.2,"heater":true,"secret":"ignore"}')
assert "Heat ?" in status(x)[0] and "200W" in status(x)[0] and "secret" not in x
assert status({"soc":False,"pv_w":float("nan")})[0] is None
calls=[]
settings=Obj(name="Sunrail",psk=bytes(range(32)),uplink_enabled=False,downlink_enabled=False)
channel=Obj(index=3,role=2,settings=settings)
radio=Obj(localNode=Obj(channels=[channel]),isConnected=Obj(is_set=lambda:True),
          sendText=lambda msg, **kw: calls.append((msg,kw)))
def reject():
    try:
        transmit(radio,first)
    except RuntimeError:
        return
    raise AssertionError("unsafe channel accepted")
for obj, key, bad in [(settings,"psk",b"\1"),(settings,"psk",bytes(32)),
                      (settings,"uplink_enabled",True),(settings,"downlink_enabled",True),
                      (settings,"name","LongFast"),(channel,"index",0),(channel,"role",1),
                      (radio.localNode,"channels",[]),(radio.localNode,"channels",[channel,channel]),
                      (radio.isConnected,"is_set",lambda:False)]:
    old=getattr(obj,key)
    setattr(obj,key,bad)
    reject()
    setattr(obj,key,old)
assert not calls
transmit(radio,first)
assert calls==[(first,dict(channelIndex=3,wantAck=False))]
if "--sdk" in sys.argv:
    from meshtastic.protobuf.channel_pb2 import Channel
    from meshtastic.serial_interface import SerialInterface
    inspect.signature(SerialInterface.sendText).bind(None,first,channelIndex=3,wantAck=False)
    c=Channel(index=3,role=Channel.SECONDARY)
    c.settings.name="Sunrail"
    c.settings.psk=bytes(range(32))
    radio.localNode.channels=[c]
    transmit(radio,first)
    assert len(calls)==2
s.db.close()
print("Preview, private channel guard, field allowlist, stale, radio mock and rate checks passed.")
