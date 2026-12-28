"""Embed the standalone console in flash, with no filesystem upload."""
from pathlib import Path
import gzip

root = Path(__file__).resolve().parents[1] if "__file__" in globals() else Path.cwd()
src = (root/"web/index.html").read_bytes()
output = root/"include/Dashboard.h"
data = gzip.compress(src, compresslevel=9, mtime=0)
body = "#pragma once\nconst uint8_t page[] PROGMEM = {\n"
body += ",\n".join(",".join(map(str,data[i:i+24])) for i in range(0,len(data),24))
body += "\n};\n"
if not output.exists() or output.read_text() != body:
    output.write_text(body)
