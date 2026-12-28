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
    br.close()
