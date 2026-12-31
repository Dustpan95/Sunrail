"""Exercise the real dashboard against offline capability-specific fixtures."""
import json
import os
from pathlib import Path
from playwright.sync_api import sync_playwright

html=Path("web/index.html").read_text()
with sync_playwright() as pw:
    browser=pw.chromium.launch(executable_path=os.environ.get("CHROME_PATH"))
    for mask,mode in [(0,0),(1,0),(2,1),(12,2),(12,3),(4,2)]:
        page=browser.new_page(viewport=dict(width=390,height=844))
        errors,posts=[],[]
        page.on("pageerror",lambda error:errors.append(str(error)))
        page.on("dialog",lambda dialog:dialog.accept())
        profile="esp32-c6-victron"
        state=dict(status="Ready",paired=False,join=True,pairable=True)
        def serve(route):
            req=route.request
            path=req.url.split("/")[-1]
            if not path:return route.fulfill(body=html,content_type="text/html")
            if req.method=="POST":
                assert req.headers["x-sunrail"]=="1"
                posts.append((path,req.post_data_json))
                return route.fulfill(body="12345678901" if req.post_data_json.get("action")=="code" else "Saved")
            obj={}
            if path=="live":
                obj=dict(v={},b={},d=dict(profile=profile,ap=True,maintenance=True,node="sunrail-test",
                     name="Station",ve={},jbd={},relay={},bms_enabled=False,ota_open=True,slot_bytes=3342336,
                     ota_target="SR-C6VE-001!"),energy={},plant=dict(aux1={},aux2={}),wireless=state)
            if path=="config":
                obj=dict(profile=profile,name="Station",bms=False,vrx=18,vtx=19,brx=-1,btx=-1,
                         topic="solar",port=1883,period=5,timeZone=0,sunday=True,limitCap=0,relayPin=-1,
                         relayMode=0,relayLow=False,pulseMs=500,offMinute=60,onMinute=240,restartSoc=25,
                         ntp="clock.example",inverterEfficiency=90,ssid="Test",host="",user="",haDiscovery=False,
                         radioFeatures=mask,radioMode=mode,jbdBle=False,vicBle=False,jbdAddr="",vicAddr="",jbdType=0)
            route.fulfill(content_type="application/json",body=json.dumps(obj))
        page.route("**/*",serve)
        page.set_default_timeout(5000)
        page.goto("http://isolated.test/")
        page.wait_for_selector("[name=haDiscovery]")
        assert not posts and not errors
        assert page.is_visible("#radioSettings")==bool(mask)
        assert page.is_visible("#scanRadio")==bool(mask&1)
        assert page.is_visible("#joinRadio")==bool(mask&2)
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
        page.check("[name=haDiscovery]")
        page.click("form [type=submit]")
        assert "broker" in page.inner_text("#toast") and not posts
        page.fill("[name=host]","mqtt.test")
        if mask==1:
            state["peers"]=[dict(vic=True,mac="12:34:56:78:AB:CD",rssi=-41,type=0),
                            dict(vic=False,mac="01:23:45:67:89:AB",rssi=-50,type=1)]
            page.click("#scanRadio")
            page.locator("#foundRadio button").first.click()
            page.locator("#foundRadio button").last.click()
            assert posts==[("radio",{"action":"scan"})]
            page.click("form [type=submit]")
            assert "key" in page.inner_text("#toast") and len(posts)==1
            page.fill("[name=vicKey]","01"*16)
        elif mask==2:
            page.click("#joinRadio")
            page.wait_for_timeout(150)
            assert posts==[("radio",{"action":"join"})]
            state.update(status="Joined",paired=True,join=False,channel=15)
            page.wait_for_selector("#forgetRadio:enabled")
            assert "channel 15" in page.inner_text("#radioState")
            assert page.is_disabled("#joinRadio")
        elif mask&4:
            assert page.locator("[name=radioMode] option").count()==(3 if mask&8 else 2)
            page.click("#codeRadio")
            page.wait_for_function('document.querySelector("#pairCode").textContent==="12345678901"')
            assert posts==[("radio",{"action":"code"})]
        page.click("form [type=submit]")
        page.wait_for_timeout(250)
        assert posts and posts[-1][0]=="config",(posts,errors,page.inner_text("#toast"))
        body=posts[-1][1]
        assert body["haDiscovery"] and not body["remote"] and not body["bmsWrite"]
        if mask==1:assert body["jbdBle"] and body["vicBle"] and body["jbdType"]==1
        if mask&14:assert body["radioMode"]==mode
        assert not errors,errors
        print("Optional integration UI passed",mask,mode)
        page.close()
    browser.close()

# Run against the same browser installation used by the integration job.
import subprocess, sys
subprocess.run([sys.executable, "tests/controls_ui.py"], check=True)

subprocess.run([sys.executable,"tools/demo.py"],check=True)
subprocess.run([sys.executable,"tests/dashboard.py"],check=True)
