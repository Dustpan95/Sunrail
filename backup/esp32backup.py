"""Classic ESP32 and ESP32-C6. Read SPI NOR twice in one session. No flash writes."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile
from datetime import datetime, timezone
from importlib.metadata import version

MIB = 1024 * 1024
SIZES = {x * MIB for x in (1, 2, 4, 8, 16)}
FILENAME = 'full-flash.bin'
# Expected bootloader offset and capacity for the supported Sunrail targets.
LAYOUTS = {'ESP32': (0x1000, 4*MIB), 'ESP32-C6': (0, 8*MIB)}
ROOT = Path.home() / 'Sunrail-Backups'

def digest(b):
    return hashlib.sha256(b).hexdigest()

def valid(data, size):
    if not isinstance(data, (bytes, bytearray)) or len(data) != size:
        raise ValueError('Incomplete flash read. Stop before uploading.')
    if data.count(data[0]) == len(data):
        raise ValueError('Flash is blank or returned one repeated byte. No usable backup.')

def read_twice(api, rom, baud):
    if rom.CHIP_NAME not in LAYOUTS:
        raise ValueError('Only classic ESP32 and ESP32-C6 are supported. Check the selected port.')
    if rom.secure_download_mode or rom.get_flash_encryption_enabled() or rom.get_secure_boot_enabled():
        raise ValueError('Protected device. Stop and check its official recovery procedure.')
    esp = api.run_stub(rom)
    if baud != 115200:
        esp.change_baud(baud)
    api.attach_flash(esp)
    label = api.detect_flash_size(esp)
    n = api.flash_size_bytes(label) if label else None
    if n not in SIZES:
        raise ValueError('Unknown or unsupported flash size. No fallback size will be used.')
    print(f'Detected {n:,} bytes. Leave power and USB connected for both passes.')
    for i in (1, 2):
        print(f'Full read {i} of 2')
        raw = api.read_flash(esp, 0, n, flash_size=label)
        valid(raw, n)
        if i == 1:
            first = bytes(raw)
        elif raw != first:
            raise ValueError('Reads differ. Try 115200 baud or another USB cable. Do not flash.')
    return first

def verify(folder):
    info = json.loads((folder / 'backup.json').read_text(encoding='utf-8'))
    path = folder / FILENAME
    if info['bytes'] not in SIZES or path.stat().st_size != info['bytes']:
        raise ValueError('Backup length mismatch.')
    data = path.read_bytes()
    valid(data, info['bytes'])
    if digest(data) != info['sha256']:
        raise ValueError('Backup digest mismatch.')
    return info

def save(data, root, tool, chip='ESP32'):
    if chip not in LAYOUTS:
        raise ValueError('Unknown chip family.')
    boot_offset = LAYOUTS[chip][0]
    if len(data) not in SIZES:
        raise ValueError('Unsupported image length.')
    valid(data, len(data))
    root = root.expanduser().resolve()
    if any((p / '.git').exists() or (p / 'platformio.ini').is_file() for p in (root,*root.parents)):
        raise ValueError('Select a private backup location outside any source tree.')
    root.mkdir(mode=0o700, parents=True, exist_ok=True)
    now = datetime.now(timezone.utc)
    info = {'utc': now.isoformat(),'chip':chip,'offset':0,'bytes':len(data),
            'sha256':digest(data),'identical_reads':2,'esptool':tool,
            'boot_offset':boot_offset,
            f'boot_header_at_{boot_offset:#x}':data[boot_offset] == 0xe9,
            'partition_magic_at_0x8000':data[0x8000:0x8002] == b'\xaa\x50'}
    with tempfile.TemporaryDirectory(prefix='.pending-', dir=root) as working:
        p = Path(working)
        for name, payload in [(FILENAME,data),('backup.json',(json.dumps(info,indent=2)+'\n').encode()),
                              ('SHA256SUMS',(info['sha256']+'  '+FILENAME+'\n').encode())]:
            with (p / name).open('xb') as f:
                f.write(payload)
                f.flush()
                os.fsync(f.fileno())
        if verify(p) != info:
            raise ValueError('On-disk verification failed.')
        result = root / (chip+'-'+now.strftime('%Y%m%d-%H%M%SZ-')+p.name[9:])
        if result.exists():
            raise FileExistsError(result)
        p.rename(result)
    return result

def choose_port(requested, ports):
    available = {p.device.casefold():p.device for p in ports}
    if not available:
        raise ValueError('No serial ports found. Check USB data cable and drivers.')
    for p in ports:
        print(f'  {p.device}   {p.description}')
    port = requested or input('Enter the exact serial port, for example COM5 > ')
    if port.strip().casefold() not in available:
        raise ValueError('Port is not in the list. No device opened.')
    return available[port.strip().casefold()]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port')
    parser.add_argument('--baud',type=int,choices=(115200,230400,460800),default=460800)
    parser.add_argument('--output',type=Path,default=ROOT)
    parser.add_argument('--verify',type=Path,metavar='BACKUP_FOLDER',help='Recheck saved bytes offline')
    opts=parser.parse_args()
    if opts.verify:
        info=verify(opts.verify)
        print('OFFLINE CHECK PASSED',info['bytes'],'bytes',info['sha256'])
        return
    from serial.tools import list_ports
    import esptool.cmds as api
    port = choose_port(opts.port,list_ports.comports())
    print('This resets the ESP32 and pauses its application. Put equipment in a safe state.')
    print('Disconnect field wiring and use USB power only. Close the serial monitor.')
    print('The image can contain passwords. Keep it out of Git and cloud sync.')
    if input(f'Type BACKUP to read {port} > ').strip() != 'BACKUP':
        raise ValueError('Canceled before connecting.')
    with api.connect_esp(port=port,chip='auto') as rom:
        try:
            data = read_twice(api,rom,opts.baud)
            folder = save(data,opts.output,version('esptool'),rom.CHIP_NAME)
        finally:
            try:
                api.reset_chip(rom,'hard-reset')
            except Exception:
                print('Automatic restart failed. Press EN or cycle USB power safely.')
    info = verify(folder)
    print('\nBACKUP VERIFIED - two identical full reads and an on-disk check.')
    print(folder / FILENAME)
    print(f"{info['bytes']:,} bytes. SHA-256 {info['sha256']}")
    chip = info['chip']
    offset, expected = LAYOUTS[chip]
    print(f'{chip}, expected bootloader at {offset:#x}')
    if not (info[f'boot_header_at_{offset:#x}'] and info['partition_magic_at_0x8000']):
        print('STOP. Unusual boot or partition layout. Investigate before replacing this firmware.')
    if len(data)!=expected:
        print(f'STOP. The {chip} Sunrail image expects {expected//MIB} MiB of flash.')
    print('A matching backup does not prove bootability or compatibility. No firmware was installed.')

if __name__ == '__main__':
    try:
        main()
    except (Exception,KeyboardInterrupt) as exc:
        print('STOP - no verified result from this run.',exc,file=sys.stderr)
        print('Check the board has resumed normal operation. Do not proceed with flashing.',file=sys.stderr)
        sys.exit(1)
