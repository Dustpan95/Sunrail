"""Optional UI smoke test. Requires playwright and a local Chromium."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import os
import csv
import json
root = Path(__file__).resolve().parents[1]
with sync_playwright() as pw:
    br=pw.chromium.launch(executable_path=os.environ.get("CHROME_PATH"))
    for width,height in [(1380,940),(768,1024),(390,844),(320,740)]:
        p=br.new_page(viewport={"width":width,"height":height})
        p.set_default_timeout(20000)
        errors=[]
        p.on("pageerror",lambda err:errors.append(str(err)))
        p.goto((root/"web/index.html").as_uri())
        p.wait_for_selector(".machine",timeout=20000)
        p.screenshot(path=f"/tmp/sunrail{width}.png")
        assert p.locator("#energy tbody tr").count()==5
        for label in ("Last 60 min", "Today", "Yesterday", "This week", "This month"):
            assert label in p.inner_text("#energy")
        assert "Solar self-consumption" in p.inner_text("#energy")
        assert p.evaluate("data.energy.today.dc_wh >= 865 && data.energy.today.solar_self_pct > 0")
        assert p.evaluate("document.documentElement.scrollWidth <= innerWidth"), width
        if width==1380 and os.environ.get("DOC_IMAGE"):
            p.screenshot(path=str(root/"docs/dashboard.jpg"),quality=82)
        p.locator("#range").select_option("5")
        p.locator("#metric").select_option("voltage")
        for i in [0,1,2,3,4]:
            p.locator("nav button").nth(i).click()
            if i==2:
                p.wait_for_selector("td")
                assert p.locator("tbody tr").count()==31
                with p.expect_download() as download:
                    p.locator("#export").click()
                assert "CSV" in download.value.suggested_filename.upper()
                with download.value.path().open() as f:
                    rows = list(csv.DictReader(f))
                assert len(rows) == 31 and rows[0]["wh"] == "1340"
                assert rows[-1]["offset"] == "30" and rows[-1]["errors"] == "0|0|0|0"
            if i==3:
                p.fill("#filter","EDBB")
                assert p.locator("tbody tr").count()==1
                with p.expect_download() as download:
                    p.locator("#export").click()
                snapshot = json.loads(download.value.path().read_text())
                assert snapshot["demo"] and snapshot["v"]["pv_v"] > 0
                assert all(key not in snapshot for key in ["admin", "apKey", "secret", "wifiKey"])
            if i==4:
                assert p.input_value("[name=inverterEfficiency]") == "90"
                for invalid in ("0","101","89.5",""):
                    p.fill("[name=inverterEfficiency]", invalid)
                    assert not p.evaluate("document.querySelector('[name=inverterEfficiency]').checkValidity()")
                p.fill("[name=inverterEfficiency]", "85")
                assert p.input_value("[name=ntp]") == "pool.ntp.org"
                assert p.input_value("[name=sunday]") == "true"
                p.fill("[name=ntp]", "https://bad")
                p.click('[type=submit]')
                assert "NTP hostname" in p.inner_text("#toast")
                p.fill("[name=ntp]", "time.example")
                p.select_option("[name=timeZone]","7")
                p.select_option("[name=sunday]","false")
                p.fill("[name=topic]", "s"*80)
                assert p.evaluate("document.documentElement.scrollWidth <= innerWidth"), width
                assert p.evaluate("document.querySelector('#simProtection').getBoundingClientRect().right <= innerWidth"), width
                p.fill("[name=name]", "é"*20)
                p.click("[type=submit]")
                assert "UTF-8" in p.inner_text("#toast")
                p.select_option("#units", "F")
                p.fill('[name=name]',"Bench")
                p.select_option('[name=vrx]',"17")
                p.click('[type=submit]')
                assert "unique" in p.inner_text("#toast")
                p.select_option('[name=vrx]',"16")
                p.click('[type=submit]')
                assert p.inner_text("#station")=="Bench"
                p.locator("nav button").first.click()
                assert "Weeks start Monday" in p.inner_text("#energy")
                assert "UTC" in p.inner_text("#energy")
                assert "85% efficiency" in p.inner_text("#energy")
                assert p.evaluate("data.v.ac_est_w===55.25 && data.v.dc_load_w===65")
                assert "100.2" in p.inner_text("#dynamic") and "°F" in p.inner_text("#dynamic")
            assert p.evaluate("document.documentElement.scrollWidth <= innerWidth"), (width,i)
        assert not errors,errors
        print("passed",width)
        p.close()
    # Render the actual Pages output at a project subpath over simulated HTTP.
    p = br.new_page()
    p.set_default_timeout(16000)
    errors, requests = [], []
    p.on("pageerror", lambda err: errors.append(str(err)))
    def public(route):
        requests.append(route.request.url)
        route.fulfill(path=root/"_site/index.html", content_type="text/html")
    p.route("**/*", public)
    p.goto("https://example.invalid/Sunrail/")
    for scene in ["night", "fault", "shade", "day"]:
        p.select_option("#scene", scene)
        assert ("Charger fault" in p.inner_text("#alert")) == (scene == "fault")
    p.select_option("#scene","night")
    assert p.evaluate("data.v.solar_direct_w===0 && data.v.ac_est_w===58.5")
    p.select_option("#scene", "veLost")
    assert p.evaluate("!data.v.load_ok && !data.energy.recording && data.energy.today.dc_wh>=865 && data.v.ac_est_w===null")
    assert "VE.Direct" in p.inner_text("#alert")
    assert p.evaluate("!data.v.ok && data.b.ok && data.v.pv_w == null")
    p.locator("nav button").nth(3).click()
    p.wait_for_selector("td")
    assert "Timeout" in p.inner_text("tbody") and "OK" not in p.inner_text("tbody")
    p.locator("nav button").nth(2).click()
    p.wait_for_selector("td")
    assert "Cached records" in p.inner_text("#view")
    p.select_option("#scene", "bmsLost")
    assert p.evaluate("data.v.ok && !data.b.ok && data.v.load_w == null")
    assert p.evaluate("!data.v.load_ok && data.v.dc_load_w===null && data.v.ac_est_w===null")
    p.select_option("#scene", "day")
    p.locator("#load").fill("350")
    assert p.evaluate("data.v.load_w === 350 && data.b.a < 0")
    assert p.evaluate("data.v.ac_est_w===315 && data.v.solar_direct_w===data.v.out_a*data.b.v")
    p.locator("nav button").nth(4).click()
    p.once("dialog", lambda d: d.dismiss())
    p.click("#disableCharge")
    assert p.evaluate("data.v.mode===1")
    p.on("dialog", lambda d: d.accept())
    p.click("#disableCharge")
    assert p.evaluate("data.v.mode===4 && data.v.pv_w===0 && data.v.out_a===0 && data.b.a<0")
    p.select_option("#scene", "bmsLost")
    assert p.is_disabled("#enableCharge")
    p.select_option("#scene", "veLost")
    assert p.is_disabled("#disableCharge") and p.is_disabled("#enableCharge")
    p.select_option("#scene", "night")
    p.click("#enableCharge")
    assert p.evaluate("data.v.mode===1 && data.v.stage===0 && !data.v.out_a")
    p.select_option("#scene", "day")
    assert p.evaluate("data.v.out_a>0")
    p.click("#discover")
    p.select_option("#nearby", "Workshop")
    for key in ["wifiKey", "admin", "apKey", "secret", "ssid","commandKey","clearKey"]:
        assert p.locator(f"[name={key}]").is_disabled()
    assert not p.locator("#image").count()
    live, config = p.evaluate("[data, mock]")
    assert p.is_disabled("#chargeFet") and not p.locator("#relay_pulse").count()
    p.check("[name=bmsWrite]")
    p.select_option("[name=relayMode]", "2")
    p.select_option("[name=relayPin]", "16")
    p.click("[type=submit]")
    assert "separate" in p.inner_text("#toast")
    p.select_option("[name=relayPin]", "25")
    p.fill("[name=pulseMs]", "450")
    p.check("[name=relayLow]")
    p.click("[type=submit]")
    p.click("#chargeFet")
    assert p.evaluate("data.b.fets===2 && data.v.out_a===0")
    p.click("#chargeFet")
    p.click("#dischargeFet")
    assert p.evaluate("data.b.fets===1")
    p.click("#dischargeFet")
    p.click("#relay_pulse")
    assert p.evaluate("data.d.relay.contact && mock.relayLow && mock.pulseMs===450")
    p.get_by_text("Simulated pulse complete.").wait_for()
    assert p.evaluate("!data.d.relay.contact")
    p.select_option("[name=relayMode]","1")
    p.click("[type=submit]")
    p.click("#relay_on")
    assert p.evaluate("data.d.relay.contact")
    p.click("#relay_off")
    assert p.evaluate("!data.d.relay.contact")
    assert p.is_disabled("#setLimit")
    assert "28.8 Wh" in p.inner_text("#savingEstimate")
    p.check("[name=schedule]")
    p.select_option("[name=relayMode]","2")
    p.click("[type=submit]")
    assert "maintained" in p.inner_text("#toast")
    p.select_option("[name=relayMode]","1")
    p.fill("[name=offMinute]","23:30")
    p.fill("[name=onMinute]","23:30")
    p.click("[type=submit]")
    assert "different" in p.inner_text("#toast")
    p.fill("[name=onMinute]","03:00")
    p.fill("[name=limitCap]","20")
    p.click("[type=submit]")
    assert p.evaluate("mock.schedule && mock.offMinute===1410 && mock.onMinute===180")
    p.click("#relay_on")
    p.click("#simulateTime")
    assert p.evaluate("data.d.relay.restart_pending && !data.d.relay.contact")
    p.click("#simulateTime")
    assert p.evaluate("data.d.relay.contact && !data.d.relay.restart_pending")
    p.click("#simulateTime")
    p.click("#relay_off")
    assert p.is_disabled("#simulateTime")
    p.fill("#amps","21")
    p.click("#setLimit")
    assert "ceiling" in p.inner_text("#toast")
    p.fill("#amps","5")
    p.click("#setLimit")
    assert p.evaluate("data.v.limit_a===5 && data.v.out_a<=5.001")
    p.click("#profile_supply_only")
    assert p.evaluate("data.b.fets===2 && data.v.out_a===0")
    assert p.is_disabled("#setLimit")
    p.click("#profile_charge_only")
    p.click("#relay_on")
    p.click("#simulateTime")
    p.click("#simulateTime")
    assert p.evaluate("data.d.relay.schedule_state==='restart_blocked' && !data.d.relay.contact")
    p.click("#profile_both_on")
    assert p.evaluate("data.b.fets===3")
    p.uncheck("[name=schedule]")
    p.fill("[name=limitCap]","0")
    p.select_option("#p_heater","3")
    p.click("[type=submit]")
    assert "external temperature" in p.inner_text("#toast")
    p.select_option("#p_probes","1")
    p.click("[type=submit]")
    assert p.evaluate("data.plant.heater && mock.plant.heater===3")
    p.select_option("#simProtection","32")
    assert p.evaluate("data.plant.charge_cold_only && !data.plant.heater_permit && !data.plant.heater")
    p.check("#p_heatCold")
    p.select_option("#p_packNtc","2")
    p.click("[type=submit]")
    assert p.evaluate("mock.plant.packNtc===2 && data.plant.cold_c===data.b.temps_c[1]")
    assert p.evaluate("mock.plant.heatCold===1 && data.plant.heater_permit && data.plant.heater && !data.plant.permit")
    assert p.evaluate("data.b.protect===32 && data.b.fets===2 && !data.control.battery_ok && !data.v.out_a && (data.plant.alarm&8)")
    assert "0x0020" in p.inner_text("#plantStatus")
    for mask in ("128","160","40"):
        p.select_option("#simProtection",mask)
        assert p.evaluate("!data.plant.charge_cold_only && !data.plant.heater_permit && !data.plant.heater")
    p.select_option("#simProtection","32")
    p.check("#simLost")
    assert p.evaluate("!data.plant.heater && data.plant.heat_state==='sensor'")
    p.uncheck("#simLost")
    p.select_option("#simProtection","0")
    assert p.evaluate("data.b.fets===3 && data.plant.permit && !data.plant.charge_cold_only && data.plant.heater")
    p.fill("#simExt","25")
    p.locator("#simExt").press("Tab")
    assert p.evaluate("data.plant.trip && !data.plant.heater")
    p.locator("summary").filter(has_text="Configuration backup").click()
    with p.expect_download() as backup:
        p.click("#backup")
    saved_json=backup.value.path()
    backup_config=json.loads(saved_json.read_text())
    assert backup_config["config"]["plant"]["heater"]==3 and backup_config["config"]["plant"]["heatCold"]==1
    assert not set(backup_config["config"]) & {"admin","wifiKey","commandKey","apKey","secret"}
    p.select_option("#p_heater","0")
    p.click("[type=submit]")
    p.locator("summary").filter(has_text="Configuration backup").click()
    p.set_input_files("#restore",str(saved_json))
    p.locator("#review").filter(has_text="plant.heater").wait_for()
    assert p.input_value("#p_heater")=="3"
    assert p.evaluate("mock.plant.heater===0")
    p.select_option("#p_heater","0")
    p.uncheck("[name=bmsWrite]")
    p.fill("[name=host]", "")
    p.uncheck("[name=bms]")
    p.click("[type=submit]")
    assert p.evaluate("!data.d.enabled && !data.d.mqtt && !data.b.ok")
    assert "MQTT off" in p.inner_text("#links")
    assert p.evaluate("data.v.ac_est_w===null && data.energy.today===null && data.energy.last_60m===null")
    assert p.input_value("[name=ssid]") == "Workshop"
    assert requests == ["https://example.invalid/Sunrail/"] and not errors, (requests, errors)
    p.evaluate("go(0)")
    p.wait_for_selector("#cells")
    assert "BMS polling is off" in p.inner_text("#cells")
    assert p.is_hidden("#energy") and "Charge limit" in p.inner_text("#dynamic")
    assert "At charger terminals" in p.text_content("#dynamic")
    assert p.evaluate("document.documentElement.scrollWidth <= innerWidth")
    p.close()
    print("Passed isolated Pages preview and scenario changes")

    # The device serializes its effective DHCP mode even for old NVS records.
    config["ipMode"]="dhcp"
    # The embedded HTML should land on Settings when connected to the setup AP.
    live["control"] = {"status":"No requests", "battery_ok": True}
    live["d"].update(ap=True, ota_open=False, slot="ota_0", slot_bytes=1310720)
    p = br.new_page(viewport={"width":390,"height":844})
    p.set_default_timeout(20000)
    p.on("pageerror", lambda err: errors.append(str(err)))
    p.on("dialog", lambda dialog: dialog.accept())
    posted = {}
    connected = True
    def device(route):
        req = route.request
        key = req.url.rsplit("/", 1)[-1]
        if not key:
            return route.fulfill(path=root/"web/index.html", content_type="text/html")
        if not connected:
            return route.abort()
        if req.method == "POST":
            assert req.headers["x-sunrail"] == "1"
            if key == "scan":
                return route.fulfill(json={"networks":[{"ssid":"Bench <test>", "rssi":-61}]})
            if key == "charger":
                assert req.post_data_json == {"enable":False, "challenge": 3012345678}
                live["control"] = {"busy":True, "status":"Checking product"}
            if key == "ota":
                assert req.headers["content-type"] == "application/octet-stream"
            posted[key] = req.post_data_buffer if key == "ota" else req.post_data_json
            return route.fulfill(body="Verified test response")
        return route.fulfill(json={"live":live, "config":config}[key])
    p.route("**/*", device)
    p.goto("http://example.invalid/")
    p.wait_for_selector("#discover")
    assert p.locator("#links span").first.is_visible()
    assert p.locator("#sandbox").is_hidden()
    p.select_option("#units", "F")
    p.click("[type=submit]")
    assert "No device changes" in p.inner_text("#toast") and not posted
    p.reload()
    p.wait_for_selector("#discover")
    assert p.input_value("#units") == "F"
    p.click("#discover")
    p.select_option("#nearby", "Bench <test>")
    assert p.input_value("[name=ssid]") == "Bench <test>"
    assert not p.locator("#install").count()
    assert p.is_disabled("#disableCharge") and p.is_disabled("#enableCharge")
    live["d"].update(ota_open=True, maintenance=True)
    live["control"]["challenge"] = 3012345678
    p.wait_for_selector("#image")
    live["d"].update(pid=0xa057)
    p.wait_for_function("data.d.pid===0xa057 && document.querySelector('#disableCharge').disabled")
    live["d"].update(pid=0xa058,bms_enabled=False)
    p.wait_for_function("data.d.pid===0xa058 && !document.querySelector('#disableCharge').disabled")
    p.click("#disableCharge")
    p.wait_for_function("data.control.busy")
    assert p.is_disabled("#disableCharge") and p.is_disabled("#enableCharge")
    assert "charger" in posted and p.input_value("[name=ssid]") == "Bench <test>"
    live["control"] = {"busy":False, "status":"Verified disabled.", "battery_ok":True}
    live["v"].update(mode=4,stage=0,out_a=0)
    p.wait_for_function("document.querySelector('#commandResult').textContent.includes('Verified disabled')")
    connected = False
    p.wait_for_function("offline && !document.querySelector('#install')")
    assert p.is_disabled("#disableCharge") and p.is_disabled("#enableCharge")
    assert p.input_value("[name=ssid]") == "Bench <test>"
    p.click("[type=submit]")
    assert "Reconnect" in p.inner_text("#toast") and "config" not in posted
    connected = True
    p.wait_for_selector("#image")
    p.set_input_files("#image", {"name":"too-small.sru", "mimeType":"application/octet-stream",
                                 "buffer":b"X"*512})
    p.click("#install")
    assert "ota" not in posted and "valid .sru" in p.inner_text("#toast")
    p.set_input_files("#image", {"name":"test.sru", "mimeType":"application/octet-stream",
                                 "buffer":b"X"*70000})
    p.click("#install")
    p.wait_for_function("document.querySelector('#updateMsg').textContent.includes('Verified')")
    assert posted["ota"] == b"X"*70000
    p.fill("[name=inverterEfficiency]", "92")
    p.fill("[name=ntp]", "192.0.2.8")
    p.fill("[name=wifiKey]", "simulated-key")
    p.check("[name=clearWifi]")
    p.click("[type=submit]")
    assert "clear option" in p.inner_text("#toast") and "config" not in posted
    p.uncheck("[name=clearWifi]")
    p.click("[type=submit]")
    p.wait_for_function("document.querySelector('#toast').textContent.includes('Verified')")
    assert p.input_value("[name=wifiKey]") == ""
    assert posted["config"]["ipMode"]=="dhcp" and "lanIp" not in posted["config"]
    assert posted["config"]["inverterEfficiency"] == 92
    assert posted["config"]["ntp"] == "192.0.2.8" and posted["config"]["sunday"] is True
    assert posted["config"]["ssid"] == "Bench <test>" and not errors, errors
    print("Passed setup portal, scan, settings and mocked OTA transfer")
    br.close()
