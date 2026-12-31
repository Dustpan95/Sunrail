"""Compile the production HTTP handlers against host doubles for Wi-Fi and WebServer."""
from pathlib import Path

source = Path("src/main.cpp").read_text()

def emit(start, stop):
    begin = source.index(start)
    print(source[begin:source.index(stop, begin)])

emit("bool stationOnline()", "QueueHandle_t queueOut")
emit("bool stationClient(", "sunrail::LanGrant grant;")
print("void registerRoutes() {")
emit('#if !defined(SUNRAIL_HELTEC) || defined(SUNRAIL_WIRED)\n  http.on("/api/ca"', '  http.onNotFound(')
emit('  http.on("/api/live"', '  http.begin();')
print("}")
