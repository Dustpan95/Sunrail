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
    br.close()
