import contextlib,io,sys,unittest,tempfile,inspect
from unittest.mock import patch,Mock
from types import SimpleNamespace
from pathlib import Path
import esptool.cmds as api
import esp32backup as b
from esptool.targets.esp32 import ESP32ROM
from esptool.targets.esp32c6 import ESP32C6ROM
from serial.tools import list_ports

# The transport is simulated. The size lookup, read command, file checks and
# comparison use the actual esptool and application functions.
image = bytes(range(256))*(4*b.MIB//256)
class ROM:
    CHIP_NAME='ESP32'
    IS_STUB=True
    FLASH_32BIT_ADDR_SUPPORTED=False
    secure_download_mode=False
    def __init__(self):
        self.data=[image,image]
        self.id=0x1640ef
        self.reset=False
        self.req=[]
    def __enter__(self):return self
    def __exit__(self,*a):pass
    def get_flash_encryption_enabled(self):return False
    def get_secure_boot_enabled(self):return False
    def flash_id(self,cache=True):return self.id
    def flash_set_parameters(self,size): self.size=size
    def change_baud(self,speed): self.baud=speed
    def hard_reset(self):self.reset=True
    def read_flash(self,offset,size,cb):
        self.req.append((offset,size))
        return self.data.pop(0)
class Test(unittest.TestCase):
    def setUp(self):
        self.rom=ROM()
        stack=contextlib.ExitStack()
        self.addCleanup(stack.close)
        self.d=Path(stack.enter_context(tempfile.TemporaryDirectory()))
        stack.enter_context(contextlib.redirect_stdout(io.StringIO()))
        stack.enter_context(patch.object(api,'run_stub',autospec=True,side_effect=lambda r:r))
        stack.enter_context(patch.object(api,'attach_flash',autospec=True))
    def read(self):return b.read_twice(api,self.rom,460800)
    def test_full_image_roundtrip(self):
        data=self.read()
        self.assertEqual(self.rom.req,[(0,4194304)]*2)
        self.assertEqual(self.rom.baud,460800)
        self.assertEqual(data,image)
        a=b.save(data,self.d,'test')
        self.assertEqual(b.verify(a)['sha256'],b.digest(image))
        self.assertEqual((a/b.FILENAME).read_bytes(),image)
        self.assertNotEqual(a,b.save(data,self.d,'test'))
    def test_c6_backup(self):
        self.rom.CHIP_NAME=ESP32C6ROM.CHIP_NAME
        self.rom.id=0x1740ef
        data=bytearray(image*2)
        data[0]=0xe9
        data[0x8000:0x8002]=bytes((0xaa,0x50))
        self.rom.data=[bytes(data)]*2
        result=self.read()
        self.assertEqual(self.rom.req,[(0,8*b.MIB)]*2)
        path=b.save(result,self.d,'test',self.rom.CHIP_NAME)
        info=b.verify(path)
        self.assertEqual(info['chip'],'ESP32-C6')
        self.assertTrue(info['boot_header_at_0x0'] and info['partition_magic_at_0x8000'])
        self.assertTrue(path.name.startswith('ESP32-C6-'))
        self.assertEqual(info['boot_offset'],0)
    def test_c6_protection(self):
        self.rom.CHIP_NAME=ESP32C6ROM.CHIP_NAME
        self.rom.get_secure_boot_enabled=lambda:True
        self.assertRaisesRegex(ValueError,'Protected',self.read)
        api.run_stub.assert_not_called()
    def test_size_is_detected(self):
        self.rom.id=0x1740ef
        self.rom.data=[image*2]*2
        self.assertEqual(len(self.read()),8*b.MIB)
        self.assertEqual(self.rom.req,[(0,8*b.MIB)]*2)
    def test_short(self):
        self.rom.data[0]=image[:-1]
        self.assertRaisesRegex(ValueError,'Incomplete',self.read)
    def test_mismatch(self):
        self.rom.data[1]=image[:-1]+b'x'
        self.assertRaisesRegex(ValueError,'differ',self.read)
    def test_blank(self):
        for value in (0,255):
            self.rom.data=[bytes([value])*len(image)]
            self.assertRaisesRegex(ValueError,'blank',self.read)
    def test_unsupported_size(self):
        self.rom.id=0xffffff
        self.assertRaisesRegex(ValueError,'Unknown',self.read)
        self.assertFalse(self.rom.req)
    def test_encrypted(self):
        self.rom.get_flash_encryption_enabled=lambda:True
        self.assertRaisesRegex(ValueError,'Protected',self.read)
        api.run_stub.assert_not_called()
    def test_secure_boot(self):
        self.rom.get_secure_boot_enabled=lambda:True
        self.assertRaisesRegex(ValueError,'Protected',self.read)
        api.run_stub.assert_not_called()
    def test_secure_download(self):
        self.rom.secure_download_mode=True
        self.assertRaisesRegex(ValueError,'Protected',self.read)
        api.run_stub.assert_not_called()
    def test_wrong_family(self):
        self.rom.CHIP_NAME='ESP32-S3'
        self.assertRaisesRegex(ValueError,'classic',self.read)
        api.run_stub.assert_not_called()
    def test_modified_file(self):
        f=b.save(image,self.d,'test')
        (f/b.FILENAME).write_bytes(image[:-1]+b'x')
        self.assertRaisesRegex(ValueError,'digest',b.verify,f)
    def test_reject_repo(self):
        (self.d/'.git').mkdir()
        self.assertRaisesRegex(ValueError,'private',b.save,image,self.d/'new','test')
    def test_unknown_port(self):
        self.assertRaisesRegex(ValueError,'not in',b.choose_port,'COM7',[SimpleNamespace(device='COM5',description='mock')])
    def test_interactive(self):
        with patch.object(list_ports,'comports',return_value=[SimpleNamespace(device='COM5',description='mock')]),patch.object(api,'connect_esp',autospec=True,return_value=self.rom) as conn,patch('builtins.input',side_effect=['com5','BACKUP']),patch.object(sys,'argv',['backup','--output',str(self.d),'--baud','115200']):
            b.main()
            conn.assert_called_once_with(port='COM5',chip='auto')
            self.assertTrue(self.rom.reset)
            self.assertEqual(len(list(self.d.rglob(b.FILENAME))),1)
            self.assertFalse(hasattr(self.rom,'baud'))
    def test_cancel(self):
        with patch.object(list_ports,'comports',return_value=[SimpleNamespace(device='COM5',description='mock')]),patch.object(api,'connect_esp') as conn,patch('builtins.input',side_effect=['COM5','NO']),patch.object(sys,'argv',['backup']):
            self.assertRaisesRegex(ValueError,'Canceled',b.main)
            conn.assert_not_called()
    def test_signatures(self):
        for method in ('get_secure_boot_enabled','get_flash_encryption_enabled','change_baud','read_flash','hard_reset'):
            self.assertTrue(hasattr(ESP32ROM,method))
            self.assertTrue(hasattr(ESP32C6ROM,method))
if __name__=='__main__':unittest.main(verbosity=2)
