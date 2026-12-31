"""End-to-end browser exercises with local LAN fixtures, no networked equipment."""
import json, os, zipfile, io, struct
from pathlib import Path
from playwright.sync_api import sync_playwright

html=Path("web/index.html").read_text()
with sync_playwright() as pw:
    browser=pw.chromium.launch(executable_path=os.getenv("CHROME_PATH"))
    for name,width in [("heltec-v3",390),("esp32-wroom-full",1280),("esp32-wroom-victron",360),("esp32-c6-victron",320)]:
        wired=name=="heltec-v3"
        full=not name.endswith("victron")
        c6=name=="esp32-c6-victron"
        page=browser.new_page(viewport=dict(width=width,height=860))
        page.set_default_timeout(6500)
        errors,posts=[],[]
        page.on("pageerror",lambda err:errors.append(str(err)))
        page.on("dialog",lambda d:d.accept())
        base=dict(name="Lab",profile=name,wired=wired,heltec=wired)
        pins=(4,5,6,7) if wired else (18,19,-1,-1) if c6 else (16,17,26,27)
        cfg=dict(**base,bms=full,vrx=pins[0],vtx=pins[1],brx=pins[2],btx=pins[3],topic="solar",port=1883,period=5,
                 timeZone=0,sunday=True,limitCap=0,relayPin=47 if wired else -1 if c6 else 25,relayMode=int(full),
                 relayLow=wired,pulseMs=500,offMinute=60,onMinute=240,restartSoc=25,
                 ntp="clock.example",inverterEfficiency=90,ssid="Lab",host="broker.test",user="",opcMonitor=False)
        if wired:cfg.update(meshBuild="sunrail-sx1262-v1",meshKeySet=False,meshSlot=0,meshEnabled=False)
        state=dict(heat_switch=False,heater=False,heat_state="switch_open",permit=False,aux1=dict(mode=0,on=False),aux2=dict(mode=0,on=False))
        def serve(route):
            req=route.request
            path=req.url.split("/")[-1]
            if not path:return route.fulfill(body=html,content_type="text/html")
            if req.method=="POST":
                assert req.headers["x-sunrail"]=="1"
                posts.append((path,req.post_data_json))
                return route.fulfill(body="Saved")
            obj={}
            if path=="config":obj=cfg
            if path=="live":
                obj=dict(v={},b=dict(ok=full,soc=80,series=4,fets=3),control=dict(local=True,challenge=529),energy={},
                         d=dict(**base,ap=False,maintenance=False,wifi=True,ve={},jbd={},bms_enabled=full,relay=dict(mode=1,ready=True,contact=False)),plant=state)
            route.fulfill(content_type="application/json",body=json.dumps(obj))
        page.route("**/*",serve)
        page.goto("http://isolated.test/")
        page.wait_for_function("!initial")
        cfg["plant"]=page.evaluate("plantDefaults()")
        if full:
            cfg["plant"]["heater"]=1
            cfg["plant"]["a"]["first"]=1
        page.get_by_role("button",name="Relays",exact=True).click()
        if full:
            page.wait_for_selector("#relaySummary")
            assert page.locator(".relayCard").count()==4 and "Permissive switch open" in page.inner_text("#kInfo1")
            assert page.is_disabled('[data-op="aux1.hand"]') and not posts
            assert page.locator('[data-op="heater.on"]').count()==0
            page.click('[data-op="heater.off"]')
            page.wait_for_timeout(200)
            assert posts==[("output",dict(op="heater.off",challenge=529))],posts
            page.click('[data-k="1"]')
            page.wait_for_selector("#heatPreview")
            page.fill("#p_heatOn","6")
            assert "≤ 6" in page.inner_text("#heatPreview")
            page.locator("#p_a_first").evaluate("el=>el.closest('details').open=true")
            page.select_option("#preset_a","solar")
            assert page.input_value("#p_a_label")=="Surplus load" and "95" in page.inner_text("#rule_a")
        else:
            page.wait_for_selector("#noRelays")
            assert not page.locator("[data-op]").count() and not posts
            page.click("#noRelays button:last-child")
        page.wait_for_selector("#findOption")
        assert not errors,errors
        if c6:
            buf=io.BytesIO()
            target=b"SR-C6VE-001!"
            body=b"sunrail-radio-zigbee\0".ljust(80000,b"x")
            with zipfile.ZipFile(buf,"w",compression=zipfile.ZIP_DEFLATED) as z:
                z.writestr("radio/Sunrail-esp32-c6-victron-zigbee.sru",target+struct.pack("<I",len(body))+bytes(32)+body)
            page.evaluate("(bytes)=>{window.testZip=new Blob([new Uint8Array(bytes)])}",list(buf.getvalue()))
            assert page.evaluate("async()=> (await bundleImage(testZip,'esp32-c6-victron','zigbee',3342336,'SR-C6VE-001!')).size") == 80048
            assert page.evaluate("async()=> bundleImage(testZip,'esp32-c6-victron','matter',3342336,'SR-C6VE-001!').then(()=>false,()=>true)")
            assert not posts
        page.fill("#findOption","modbus")
        page.wait_for_selector("#p_modbus")
        assert page.is_visible("#p_ackRegister")==full
        page.check("#p_modbus")
        page.check("[name=opcMonitor]")
        page.fill("#opcAddress","192.168.2.30")
        with page.expect_download() as dl:page.click("#makeBridge")
        export=json.loads(dl.value.path().read_text())
        assert export==dict(version=1,broker="broker.test",port=1883,base="solar",tls=False,ttl=25,opc="192.168.2.30",monitor=True)
        page.click("#resetFind")
        assert page.is_visible("#meshPanel")==wired
        if wired:
            page.check("[name=meshEnabled]")
            page.fill("[name=meshSlot]","20")
            page.fill("[name=meshKey]","AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8=")
            page.click('form [type=submit]')
            assert "antenna" in page.inner_text("#toast") and len(posts)==1
            page.check("[name=meshConfirm]")
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth"),name
        page.click('form [type=submit]')
        page.wait_for_timeout(200)
        assert posts and posts[-1][0]=="config",(name,errors,posts,page.inner_text("#toast"))
        sent=posts[-1][1]
        assert sent["plant"]["modbus"] and sent["opcMonitor"]
        if full:assert sent["plant"]["heatOn"]==6 and sent["plant"]["a"]["label"]=="Surplus load"
        if wired:assert sent["meshEnabled"] and sent["meshKey"]==bytes(range(32)).hex()
        assert not errors,errors
        print("LAN controls, settings filters, integration export, permissions and provisioning passed",name)
        page.close()
    browser.close()
