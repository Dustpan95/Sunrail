"""Turn a PlatformIO classic ESP32 application into a Sunrail OTA file."""
from pathlib import Path
import hashlib
import struct
import sys

def pack(data):
    if not 65536 <= len(data) <= 0x140000:
        raise ValueError('Image does not fit the application slot')
    if (data[0] != 0xe9 or data[12:14]!=bytes(2) or data[23]!=1
            or data[32:36]!=bytes.fromhex('3254cdab') or b'SR-WROOM-V1!' not in data):
        raise ValueError('Expected a Sunrail WROOM application, not a combined flash image')
    if hashlib.sha256(data[:-32]).digest()!=data[-32:]:
        raise ValueError('Invalid ESP-IDF image digest')
    return struct.pack('<12sI32s', b'SR-WROOM-V1!',len(data),hashlib.sha256(data).digest())+data

if __name__=='__main__':
    path=Path(sys.argv[1] if len(sys.argv)>1 else '.pio/build/esp32dev/firmware.bin')
    output=path.with_name('Sunrail-WROOM.sru')
    raw=path.read_bytes()
    output.write_bytes(pack(raw))
    print(f'{output}: {len(raw):,} application bytes, {0x140000-len(raw):,} spare in EACH OTA slot')
    print(hashlib.sha256(output.read_bytes()).hexdigest(),output.name)
