"""Exercise the actual embedded UI with an isolated virtual device."""
import json
import os
from pathlib import Path
from playwright.sync_api import sync_playwright

html = Path("web/index.html").read_text()
with sync_playwright() as pw:
    br = pw.chromium.launch(executable_path=os.environ.get("CHROME_PATH"))
    for width in (320, 1152):
        page = br.new_page(viewport={"width": width, "height": 820})
        errors, saves, calls = [], [], []
        page.on("pageerror", lambda error: errors.append(str(error)))
        def serve(route):
            path = route.request.url.split("/")[-1]
            if not path:
                return route.fulfill(content_type="text/html",body=html)
            calls.append(path)
            response = {}
            if path=="live":
                response = dict(d=dict(heltec=True,ap=True,ve={},jbd={},name="Monitor",node="bench",
                                ble_state="Disabled"),b={},v={},energy={},plant={})
            if path=="config":
                if route.request.method=="POST":
                    saves.append(route.request.post_data_json)
                    return route.fulfill(body="Saved")
                response = dict(heltec=True, bms=False, bleType=0, bleMac="", name="Monitor",
                                topic="solar",port=1883,period=5,timeZone=0,sunday=True,
                                inverterEfficiency=90,ntp="clock.example",ssid="",host="",user="")
            if path=="ble" and calls.count(path)>1:
                response = dict(devices=[dict(address="02:00:00:00:00:01",type=1,rssi=-57)])
            route.fulfill(content_type="application/json",body=json.dumps(response))
        page.route("**/*", serve)
        page.goto("http://monitor.test/")
        page.set_default_timeout(5000)
        page.wait_for_selector("#findBms")
        assert not page.locator("#chargerControl,#fw,#outputControl").count()
        assert page.evaluate("inputPanel({ok:false}).includes('Unknown')")
        assert page.evaluate("inputPanel({ok:true,di:Array(8).fill(true)}).includes('Active')")
        page.check("[name=inputs]")
        page.click("#findBms")
        page.wait_for_selector("#bmsList")
        assert not page.is_checked("[name=bms]")
        page.select_option("#bmsList",index=1)
        assert page.is_checked("[name=bms]")
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
        page.click("form [type=submit]")
        page.wait_for_function("document.querySelector('form [type=submit]').disabled")
        assert not errors, errors
        assert len(saves)==1 and saves[0]["bleMac"]=="02:00:00:00:00:01" and saves[0]["bleType"]==1
        assert saves[0]["inputs"] and saves[0]["bms"] and saves[0]["vrx"]==4 and saves[0]["btx"]==-1
        assert not set(calls).intersection({"output","charger","ota"})
        print("Heltec settings and explicit BMS selection passed", width)
        page.close()
    for width in (320, 1152):
        page = br.new_page(viewport={"width":width,"height":890})
        errors,saves,calls = [],[],[]
        page.on("pageerror",lambda exc: errors.append(str(exc)))
        def wired(route):
            path = route.request.url.split("/")[-1]
            if not path:
                return route.fulfill(content_type="text/html",body=html)
            calls.append(path)
            reply = {}
            if path=="config":
                if route.request.method=="POST":
                    saves.append(route.request.post_data_json)
                    return route.fulfill(body="Saved")
                reply=dict(heltec=True,wired=True,bms=True,vrx=4,vtx=5,brx=6,btx=7,
                           limitCap=0,name="Heltec",topic="solar",port=1883,period=5,timeZone=0,sunday=True,
                           relayPin=47,relayMode=0,relayLow=True,pulseMs=500,offMinute=60,onMinute=240,
                           restartSoc=25,ntp="clock.example",inverterEfficiency=90,ssid="",host="",user="")
            if path=="live":
                reply=dict(d=dict(heltec=True,wired=True,maintenance=True,ap=True,ve={},jbd={},relay={},
                                  name="Heltec",node="fixture",bms_enabled=True),b={},v={},energy={},
                           plant=dict(heat_switch=False,heat_state="switch_open",aux1={},aux2={}))
            route.fulfill(content_type="application/json",body=json.dumps(reply))
        page.route("**/*",wired)
        page.goto("http://wired.test/")
        page.set_default_timeout(5000)
        page.on("dialog",lambda d: d.accept())
        page.wait_for_selector("#p_heater")
        assert "Open · inhibited" in page.inner_text("#plantStatus")
        assert not page.locator("#findBms,[name=inputs]").count()
        for selector in ["#fw","#setLimit","#chargeFet","#chargerControl"]:
            assert page.locator(selector).count()==1, (selector,errors)
        assert page.locator("[name=brx]").input_value()=="6"
        page.select_option("#p_heater","3")
        page.select_option("#p_probes","2")
        page.check("#p_ambient")
        page.select_option("[name=relayMode]","1")
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth"),width
        page.click("form [type=submit]")
        page.wait_for_function("document.querySelector('form [type=submit]').disabled")
        assert not errors,errors
        assert len(saves)==1
        config=saves[0]
        assert config["relayPin"]==47 and config["relayLow"] and config["relayMode"]==1
        assert config["plant"]["ambient"]==1 and config["plant"]["probes"]==2
        assert config["plant"]["heater"]==3 and not config["veWrite"] and not config["bmsWrite"]
        assert not set(calls).intersection({"ble","charger","output","ota"})
        print("Wired settings, GPIO profile, two sensors and physical inhibit passed", width)
        page.close()
    br.close()
