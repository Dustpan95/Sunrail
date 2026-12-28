"""Optional UI smoke test. Requires playwright and a local Chromium."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import os
root = Path(__file__).resolve().parents[1]
with sync_playwright() as pw:
    br=pw.chromium.launch(executable_path=os.environ.get("CHROME_PATH"))
    for width,height in [(1380,940),(390,844)]:
        p=br.new_page(viewport={"width":width,"height":height})
        errors=[]
        p.on("pageerror",lambda err:errors.append(str(err)))
        p.goto((root/"web/index.html").as_uri())
        p.wait_for_selector(".machine",timeout=4000)
        p.screenshot(path=f"/tmp/sunrail{width}.png")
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
            if i==3:
                p.fill("#filter","EDBB")
                assert p.locator("tbody tr").count()==1
            if i==4:
                p.fill('[name=name]',"Bench")
                p.select_option('[name=vrx]',"17")
                p.click('[type=submit]')
                assert "unique" in p.inner_text("#toast")
                p.select_option('[name=vrx]',"16")
                p.click('[type=submit]')
                assert p.inner_text("#station")=="Bench"
            assert p.evaluate("document.documentElement.scrollWidth <= innerWidth"), (width,i)
        assert not errors,errors
        print("passed",width)
        p.close()
    # Render the actual Pages output at a project subpath over simulated HTTP.
    p = br.new_page()
    p.set_default_timeout(5000)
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
    p.locator("nav button").nth(4).click()
    p.click("#discover")
    p.select_option("#nearby", "Workshop")
    for key in ["wifiKey", "admin", "apKey", "secret", "ssid"]:
        assert p.locator(f"[name={key}]").is_disabled()
    assert not p.locator("#image").count()
    live, config = p.evaluate("[data, mock]")
    assert requests == ["https://example.invalid/Sunrail/"] and not errors, (requests, errors)
    p.close()
    print("Passed isolated Pages preview and scenario changes")

    # The embedded HTML should land on Settings when connected to the setup AP.
    live["d"].update(ap=True, ota_open=False, slot="ota_0", slot_bytes=1310720)
    p = br.new_page()
    p.set_default_timeout(5000)
    p.on("pageerror", lambda err: errors.append(str(err)))
    p.on("dialog", lambda dialog: dialog.accept())
    posted = {}
    def device(route):
        req = route.request
        key = req.url.rsplit("/", 1)[-1]
        if not key:
            return route.fulfill(path=root/"web/index.html", content_type="text/html")
        if req.method == "POST":
            assert req.headers["x-sunrail"] == "1"
            if key == "scan":
                return route.fulfill(json={"networks":[{"ssid":"Bench <test>", "rssi":-61}]})
            if key == "ota":
                assert req.headers["content-type"] == "application/octet-stream"
            posted[key] = req.post_data_buffer if key == "ota" else req.post_data_json
            return route.fulfill(body="Verified test response")
        return route.fulfill(json={"live":live, "config":config}[key])
    p.route("**/*", device)
    p.goto("http://example.invalid/")
    p.click("#discover")
    p.select_option("#nearby", "Bench <test>")
    assert p.input_value("[name=ssid]") == "Bench <test>"
    assert not p.locator("#install").count()
    live["d"].update(ota_open=True, maintenance=True)
    p.wait_for_selector("#image")
    p.set_input_files("#image", {"name":"test.sru", "mimeType":"application/octet-stream",
                                 "buffer":b"X"*70000})
    p.click("#install")
    p.wait_for_function("document.querySelector('#updateMsg').textContent.includes('Verified')")
    assert posted["ota"] == b"X"*70000
    p.fill("[name=wifiKey]", "simulated-key")
    p.click("[type=submit]")
    p.wait_for_function("document.querySelector('#toast').textContent.includes('Verified')")
    assert posted["config"]["ssid"] == "Bench <test>" and not errors, errors
    print("Passed setup portal, scan, settings and mocked OTA transfer")
    br.close()
