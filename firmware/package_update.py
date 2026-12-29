#!/usr/bin/env python3
"""Package the relocated RP2350 app and resident loader for local qualification."""
import argparse,hashlib,json,struct
from pathlib import Path
APP=0x10000;MAX=0x1f0000;META=0xfee000;SECTOR=4096;VERSION='2026.12.29.1';BUILD=2026122901
MARKER=b'SLOFO-RP2350-MIDI-ABI1\0'
def claim(data):return {'size':len(data),'sha256':hashlib.sha256(data).hexdigest()}
def padded_app(app):
 if not 512<=len(app)<=MAX:raise ValueError('Image exceeds its partition')
 # Existing deployed loaders pass the declared payload size straight to ROM.
 # Sector padding makes updates bootable on those loaders as well as new ones.
 return app.ljust((len(app)+SECTOR-1)&~(SECTOR-1),b'\xff')
def package(app,loader):
 app=padded_app(app)
 if not 512<=len(app)<=MAX or not 256<=len(loader)<=APP:raise ValueError('Image exceeds its partition')
 sp,pc=struct.unpack_from('<II',app)
 if not (0x20000000<=sp<=0x20082000 and sp%8==0 and pc&1 and 0x10000000<=pc<0x10000000+len(app)):raise ValueError('Wrong RP2350 runtime vectors')
 if pc>=0x10001000:raise ValueError('Reset entry must be in the runtime first page; do not link at the storage offset')
 if MARKER not in app or VERSION.encode()+b'\0' not in app:raise ValueError('App ABI/version marker missing')
 # Each UF2 block is self-addressed. Clearing metadata prevents an old staging
 # intent from replacing this freshly installed bootstrap application.
 chunks=[]
 for offset,data in [(0,loader),(APP,app),(META,b'\xff'*256)]:
  for i in range(0,len(data),256):chunks.append((0x10000000+offset+i,data[i:i+256].ljust(256,b'\xff')))
 out=bytearray()
 for i,(address,data) in enumerate(chunks):out+=struct.pack('<8I',0x0a324655,0x9e5d5157,0x2000,address,256,i,len(chunks),0xe48bff59)+data+b'\0'*220+struct.pack('<I',0x0ab16f30)
 return bytes(out)
def write(app,loader,dest):
 app=padded_app(app)
 dest.mkdir(parents=True,exist_ok=True);uf2=package(app,loader)
 for name,data in [('SloFO.uf2',uf2),('SloFO-MIDI.bin',app),('SloFO-loader.bin',loader)]: (dest/name).write_bytes(data)
 midi={'schema':1,'target':'slofo-rp2350-matrix','hardware':'waveshare-rp2350-matrix','method':'sysex','url':'installer/SloFO-MIDI.bin','version':VERSION,'build':BUILD,'abi':1,'address':0x10000000+APP,**claim(app)}
 installer={'schema':1,'target':'slofo-rp2350-matrix','hardware':'waveshare-rp2350-matrix','method':'uf2','url':'installer/SloFO.uf2','version':VERSION,'build':BUILD,**claim(uf2),'midi':midi}
 meta={'schema':1,'product':'slofo','version':VERSION,'build':BUILD,'target':installer['target'],'hardware':installer['hardware'],'method':'uf2','url':installer['url'],'files':{n:claim((dest/n).read_bytes()) for n in ('SloFO.uf2','SloFO-MIDI.bin','SloFO-loader.bin')},'installer':installer}
 (dest/'metadata.json').write_text(json.dumps(meta,indent=2)+'\n')
 (dest/'SHA256SUMS').write_text(''.join(f"{v['sha256']}  {n}\n" for n,v in meta['files'].items()))
 print(f'Local candidate: app {len(app)}, loader {len(loader)}, UF2 {len(uf2)} bytes; NOT hardware-qualified')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--app',required=True,type=Path);p.add_argument('--loader',required=True,type=Path);p.add_argument('--output',required=True,type=Path);a=p.parse_args();write(a.app.read_bytes(),a.loader.read_bytes(),a.output)
