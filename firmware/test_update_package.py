"""The ROM rolls the app storage window down to XIP_BASE before execution."""
import struct
import unittest
import package_update as p

class PackageRuntimeAddress(unittest.TestCase):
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

if __name__=='__main__':unittest.main()
