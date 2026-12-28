"""Emit only a static, network-disabled demonstration for GitHub Pages."""
from pathlib import Path

html = Path("web/index.html").read_text()
flag = 'location.protocol === "file:" || false /* PREVIEW */'
assert html.count(flag) == 1
html = html.replace(flag, 'true /* PREVIEW */')
policy = """<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data:; connect-src 'none'; form-action 'none'; base-uri 'none'">"""
html = html.replace("<head>", "<head>\n" + policy)
assert policy in html
out = Path('_site')
out.mkdir(exist_ok=True)
(out/'index.html').write_text(html)
assert list(out.iterdir()) == [out/'index.html']
