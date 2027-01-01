"""The ROM rolls the app storage window down to XIP_BASE before execution."""
import struct
import unittest
import tempfile
import json
import hashlib
import subprocess
import sys
from pathlib import Path
import package_update as p

class PackageRuntimeAddress(unittest.TestCase):
    def test_image_guard_matches_application_partition(self):
        with tempfile.TemporaryDirectory() as d:
            image = Path(d) / 'app.bin'
            guard = Path(__file__).with_name('check_image.py')
            for size, expected in ((p.MAX, 0), (p.MAX + 1, 1)):
                with image.open('wb') as stream:
                    stream.truncate(size)
                result = subprocess.run([sys.executable, str(guard), str(image)], capture_output=True)
                self.assertEqual(result.returncode, expected)

    def app(self, pc=0x10000101):
        data=bytearray(87040)
        struct.pack_into('<II',data,0,0x20082000,pc)
        data[0x100:0x104]=b'CODE'
        data[512:512+len(p.MARKER)]=p.MARKER
        version=p.VERSION.encode()+b'\0'
        data[600:600+len(version)]=version
        return bytes(data)
    def test_stored_after_loader_but_executes_at_runtime_base(self):
        raw=p.package(self.app(),bytes(256))
        pages={struct.unpack_from('<I',raw,i+12)[0]:raw[i+32:i+288]
               for i in range(0,len(raw),512)}
        start=0x10000000+p.APP
        sp,pc=struct.unpack_from('<II',pages[start])
        physical_pc=start+((pc&~1)-0x10000000)
        self.assertEqual(sp,0x20082000)
        self.assertEqual(pages[physical_pc][:4],b'CODE')
        self.assertEqual(pages[start],self.app()[:256])
    def test_old_storage_link_address_is_rejected_even_inside_large_app(self):
        with self.assertRaisesRegex(ValueError,'runtime first page'):
            p.package(self.app(0x10010101),bytes(256))
    def test_midi_payload_maps_final_sector_on_existing_resident_loaders(self):
        with tempfile.TemporaryDirectory() as d:
            dest=Path(d);app=self.app();p.write(app,bytes(256),dest)
            midi=(dest/'SloFO-MIDI.bin').read_bytes()
            self.assertEqual(len(midi)%4096,0)
            self.assertEqual(midi[:len(app)],app)
            self.assertEqual(midi[len(app):],b'\xff'*(len(midi)-len(app)))
            # Legacy loader passes metadata.size directly: ROM truncation must
            # still expose every byte of the full payload, including its tail.
            m=json.loads((dest/'metadata.json').read_text())
            self.assertEqual(m['installer']['midi']['size'],len(midi))
            self.assertEqual(m['installer']['midi']['sha256'],hashlib.sha256(midi).hexdigest())
            self.assertEqual((len(midi)//4096)*4096,len(midi))
            raw=(dest/'SloFO.uf2').read_bytes()
            pages={struct.unpack_from('<I',raw,i+12)[0]:raw[i+32:i+288] for i in range(0,len(raw),512)}
            full=b''.join(pages[0x10000000+p.APP+i] for i in range(0,len(midi),256))
            self.assertEqual(full,midi)
    def test_padding_is_idempotent_and_partition_bounded(self):
        for n in (512,4095,4096,4097,p.MAX-1,p.MAX):
            raw=b'x'*n;aligned=p.padded_app(raw)
            self.assertLessEqual(len(aligned),p.MAX)
            self.assertEqual(len(aligned)%4096,0)
            self.assertEqual(p.padded_app(aligned),aligned)
        for n in (511,p.MAX+1):
            with self.assertRaises(ValueError):p.padded_app(b'x'*n)

if __name__=='__main__':unittest.main()
