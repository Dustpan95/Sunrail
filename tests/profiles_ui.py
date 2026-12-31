"""Verify the actual embedded dashboard against isolated profile fixtures and real packages."""
import json, os, sys
from pathlib import Path
from playwright.sync_api import sync_playwright
sys.path.insert(0, str(Path("tools").resolve()))
from package import PROFILES

html=Path("web/index.html").read_text()
with sync_playwright() as pw:
    br=pw.chromium.launch(executable_path=os.environ.get("CHROME_PATH"))
    for name,(tag,chip,size,_) in PROFILES.items():
        print("Testing",name)
        wired=chip==9
        c6=chip==13
        full=not name.endswith("victron")
        pins=(4,5,6,7) if wired else (18,19,-1,-1) if c6 else (16,17,26,27)
        stored={}
        station=False
        commands=[]
        editor=[]
        actual=dict(mode=1,stage=4,off=0,mask=2,network=0,managed=0,profile=255,caps=0xc0e72,tx=0,rx=0,
                    min_v=8,max_v=17.4,configured_v=12,system_v=12,terminal_v=13.25,out_a=4.5,temperature_c=None,
                    limit_a=20,rated_a=30,absorb_v=14.2,float_v=13.5,adaptive=1,absorb_h=4,tail_a=2,rebulk_v=.1,
                    cold_limit_a=-1,cold_cutoff_c=5,comp_mv_k=0,equalize_pct=8,equalize_v=16.1,equalize_h=1,
                    equalize_days=0,equalize_stop=1,load_mode=5,low_v=12,high_v=13,lighting=0,clock_min=None,
                    event0=dict(anchor=1,offset_min=-20,percent=80))
        page=br.new_page(viewport={"width":390,"height":810})
        errors,saves,posts=[],[],[]
        page.on("pageerror",lambda err: errors.append(str(err)))
        page.on("dialog",lambda dialog:dialog.accept())
        def serve(route):
            req=route.request
            path=req.url.split("/")[-1]
            if not path:
                return route.fulfill(body=html,content_type="text/html")
            reply=dict()
            base=dict(profile=name,heltec=wired,wired=wired,name="Bench")
            if req.method=="POST":
                assert req.headers["x-sunrail"]=="1"
                posts.append(path)
                if path in ("output","charger"): commands.append(req.post_data_json)
                if path=="victron":
                    editor.append(req.post_data_json)
                    return route.fulfill(status=202,body="82318")
                if path=="config": saves.append(req.post_data_json)
                return route.fulfill(body="Saved")
            if path=="victron":
                applied="changes" in editor[-1]
                reply=dict(snapshot=82318,busy=False,ready=not applied,saving=applied,ok=True,values=actual,
                           ceiling_a=25,verified=editor[-1].get("changes",{}),status="Verified" if applied else "Read")
            if path=="config":
                reply=dict(**base,bms=full,vrx=pins[0],vtx=pins[1],brx=pins[2],btx=pins[3],topic="solar",
                           port=1883,period=5,timeZone=0,sunday=True,limitCap=0,relayPin=47 if wired else -1 if c6 else 25,
                           relayMode=0,relayLow=wired,pulseMs=500,offMinute=60,onMinute=240,restartSoc=25,
                           ntp="clock.example",inverterEfficiency=90,ssid="",host="",user="")
                reply.update(stored)
            if path=="live":
                reply=dict(d=dict(**base,ap=True,maintenance=True,ve={},jbd={},relay={},node="fixture",bms_enabled=full,
                                  ota_open=True,slot_bytes=size,ota_target=tag.decode()),v={},b={},energy={},
                           plant=dict(heat_switch=False,heat_state="switch_open",aux1={},aux2={}))
                if station:
                    reply["d"].update(ap=False,maintenance=False,wifi=True,ota_lan=True,
                                      pid=0xA056,fw=0x174,veDuplex=True,
                                      relay=dict(ready=True,mode=1,contact=False))
                    reply.update(control=dict(local=True,challenge=40123+len(commands),battery_ok=True,
                                              bms_write=full,busy=False),
                                 v=dict(ok=True,mode=1,stage=3,error=0,out_a=2.4),
                                 b=dict(ok=full,protect=0,series=4,fets=3))
            route.fulfill(content_type="application/json",body=json.dumps(reply))
        page.route("**/*",serve)
        page.set_default_timeout(4500)
        page.goto("http://isolated.test/")
        page.wait_for_selector("#chargerControl")
        assert not errors, errors
        for selector in ["#chargeFet","#setLimit","#p_heater","[name=bms]","[name=relayMode]"]:
            assert page.locator(selector).is_visible()==full, (selector,errors)
        if full:
            assert ("GPIO41" if wired else "GPIO13") in page.inner_text("#plantStatus")
        else:
            assert page.inner_text("#sample")=="solar/victron/live"
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
        assert name in page.inner_text("#fw")
        # The fast editor smoke job runs before release packages exist.
        for other in (() if "--editor-smoke" in sys.argv else PROFILES):
            if other==name: continue
            page.set_input_files("#image",f".pio/build/{other}/Sunrail-{other}.sru")
            page.click("#install")
            page.wait_for_function('document.querySelector("#toast").textContent.includes("Wrong OTA profile")')
            page.evaluate('document.querySelector("#toast").textContent=""')
        # A large package for the correct profile still cannot be uploaded.
        page.set_input_files("#image", {"name":"oversize.sru","mimeType":"application/octet-stream",
                                        "buffer":tag+bytes(size+49-len(tag))})
        page.click("#install")
        page.wait_for_function('document.querySelector("#toast").textContent.includes("exceeds")')
        assert not posts
        if c6:
            assert "ESP32-C6" in page.locator("body").inner_text()
            for k in ["vrx","vtx"]:
                assert page.locator(f"[name={k}] option").all_text_contents()==[str(i) for i in range(18,24)]
            assert page.input_value("[name=veDuplex]")=="rx"
            page.select_option("[name=veDuplex]","both")
            page.select_option("[name=vrx]","19")
            page.click("form [type=submit]")
            page.wait_for_function('document.querySelector("#toast").textContent.includes("different GPIOs")')
            assert not posts
            page.select_option("[name=vtx]","22")
            pins=(19,22,-1,-1)
        assert page.input_value("[name=ipMode]")=="dhcp"
        assert not page.is_visible("#ipFields")
        page.select_option("[name=ipMode]","static")
        assert page.is_visible("#ipFields") and page.input_value("[name=lanMask]")=="255.255.255.0"
        lan=dict(ipMode="static",lanIp="10.20.7.42",lanMask="255.255.254.0",
                 lanGateway="10.20.6.1",lanDns="10.20.6.16",lanDns2="10.20.6.17")
        page.fill("[name=ssid]","Test station")
        for key in list(lan)[1:]:
            page.fill(f"[name={key}]",lan[key])
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
        if c6:
            for key,value,reason in [
                ("lanMask","255.0.255.0","contiguous"),
                ("lanIp","10.20.7.255","usable host"),
                ("lanIp","192.168.4.1","setup IP"),
                ("lanIp","10.20.7.000","unicast"),
                ("lanGateway","10.20.8.1","same subnet"),
                ("lanDns","10.20.07.1","DNS server"),
                ("lanDns2","10.20.6.16","DNS server")]:
                page.fill(f"[name={key}]",value)
                page.click("form [type=submit]")
                assert reason in page.inner_text("#toast") and not posts,(key,value,posts,errors)
                page.fill(f"[name={key}]",lan[key])
            page.select_option("[name=ipMode]","dhcp")
            assert not page.is_visible("#ipFields")
            page.select_option("[name=ipMode]","static")
        page.fill("[name=name]","Station")
        page.click("form [type=submit]")
        page.wait_for_timeout(300)
        assert not errors and posts==["config"],(errors,posts,page.locator("#toast").text_content())
        obj=saves[0]
        assert obj["profile"]==name and obj["name"]=="Station" and obj["bms"]==full
        if c6: assert obj["veDuplex"] is True
        assert [obj[k] for k in ("vrx","vtx","brx","btx")]==list(pins)
        assert not any(obj[k] for k in ("bmsWrite","veWrite","remote","relayMode","relayWrite","limitCap"))
        assert not obj["plant"]["heater"] and not obj["plant"]["probes"]
        assert all(obj[key]==value for key,value in lan.items())
        # Simulate a reboot with the saved settings, then go back to DHCP.
        stored.update(lan,ssid="Test station")
        page.reload()
        page.wait_for_selector("#ipFields")
        assert all(page.input_value(f"[name={k}]")==v for k,v in lan.items())
        page.select_option("[name=ipMode]","dhcp")
        page.click("form [type=submit]")
        page.wait_for_timeout(300)
        assert not errors and len(saves)==2 and saves[1]["ipMode"]=="dhcp",(posts,errors,page.inner_text("#toast"))
        assert not set(list(lan)[1:]).intersection(saves[1])
        print("Passed static IPv4, DHCP restore and controls",name)
        station=True
        stored.update(veDuplex=True,bmsWrite=full,relayMode=1 if full else 0)
        page.reload()
        page.locator("nav button").nth(4).click()
        page.wait_for_selector("#disableCharge:enabled")
        assert "LAN" in page.inner_text("#chargerControl")
        assert "Wi-Fi update ready" in page.inner_text("#fw")
        assert "maintenance AP" not in page.inner_text("form")
        page.click("#disableCharge")
        page.wait_for_function("data.control.challenge===40124")
        assert commands==[dict(enable=False,challenge=40123)]
        if full:
            page.click("#relay_on")
            page.wait_for_function("data.control.challenge===40125")
            page.click("#chargeFet")
            page.wait_for_function("data.control.challenge===40126")
            assert commands[1:]==[dict(op="inverter.on",challenge=40124),dict(op="bms.charge_off",challenge=40125)]
        # Reading, staging and restoring never post a SET. Verify the exact
        # transaction body and ensure the independent result is displayed.
        assert not editor and page.is_visible("[name=limitCap]")
        page.click("#veRead")
        page.wait_for_selector("#ve_limit_a")
        assert editor==[dict(read=True)] and page.input_value("#ve_limit_a")=="20"
        assert "No sensor reading" in page.inner_text("#veBody")
        if not full: page.select_option("#veBank","lfp")
        assert page.is_disabled("#ve_equalize_v") and page.is_disabled("#veSave")
        page.locator("#veEditor summary").filter(has_text="Charge curve").first.click()
        page.fill("#ve_absorb_v","13.2")
        assert page.is_disabled("#veSave")
        page.fill("#ve_absorb_v","14.1")
        page.locator("#veEditor summary").filter(has_text="My charge curves").click()
        page.fill("#vePresetName","My curve")
        page.click("#veStore")
        page.fill("#ve_absorb_v","14.2")
        page.click("#veUse")
        assert page.input_value("#ve_absorb_v")=="14.1"
        page.click("#veUndo")
        if not full: page.select_option("#veBank","lfp")
        page.fill("#ve_limit_a","18.5")
        assert "20 A → 18.5 A" in page.inner_text("#veChanges")
        assert page.evaluate("document.documentElement.scrollWidth<=innerWidth")
        assert editor==[dict(read=True)]
        page.click("#veSave")
        page.wait_for_function("document.querySelector('#veStatus').textContent.includes('Verified')")
        assert editor[-1]==dict(snapshot=82318,challenge=40123+len(commands),battery="lfp",changes=dict(limit_a=18.5))
        assert len(editor)==2 and not errors,errors
        print("MPPT editor, preset staging, dependencies and changed-only save passed",name)
        page.fill("[name=admin]","fixture-password")
        page.check("[name=veWrite]")
        page.click('form [type=submit]')
        page.wait_for_function("document.querySelector('#toast').textContent.includes('Saved')")
        assert len(saves)==3 and saves[-1]["veWrite"] and saves[-1]["admin"]=="fixture-password",errors
        assert not errors,errors
        print("LAN dashboard, API challenges, admin and permissions passed", name)
        page.close()
    br.close()
