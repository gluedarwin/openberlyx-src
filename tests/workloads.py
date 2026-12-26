"""Invoke the native fix resolver inside QEMU for each original Store path."""
import re,os,io,wave,lzma,struct,zlib,zipfile
from PIL import Image
from boot import boot, setup, Path, tempfile, subprocess, time
ports = re.findall(r"^  \{'[^']+','([^']+/[^']+)'", Path('gui/store.lua').read_text(), re.M)
assert len(set(ports)) == len(ports) == 105
with tempfile.TemporaryDirectory(dir="build") as t:
    folder=Path(t).resolve()
    script=folder/'probe'
    ports=[p.split()[0] for p in Path("vendor/ports/ports.tsv").read_text().splitlines()]
    if os.getenv('OB_ONLINE'):ports.append('archivers/lunzip')
    ports.sort(key=lambda p: (p=='archivers/zip',p=='audio/mpg123'))
    if os.getenv('OB_ONLY'): ports=[p for p in ports if p in os.environ['OB_ONLY'].split()]
    data=b'alpha\nbeta\n'
    raw=lzma.compress(data,format=lzma.FORMAT_RAW,filters=[dict(id=lzma.FILTER_LZMA1,dict_size=4096)])
    buf=io.BytesIO()
    with zipfile.ZipFile(buf,'w') as z:z.writestr('sample',data)
    fixtures={'zip':buf.getvalue(),'lz':b'LZIP\x01\x0c'+raw+struct.pack('<IQQ',zlib.crc32(data),len(data),len(raw)+26)}
    member=struct.pack('<IIHHHH',len(data),0,0,0x5821,0,32)+b'sample\0'
    offset=44+len(member)
    fixtures['cab']=struct.pack('<4sIIIIIBBHHHHH',b'MSCF',0,offset+8+len(data),0,44,0,3,1,1,1,0,1,0)+struct.pack('<IHH',offset,1,0)+member+struct.pack('<IHH',0,len(data),len(data))+data
    for ext in ['png','gif','jpg']:
        buf=io.BytesIO()
        Image.new('RGB',(8,8),'blue').save(buf,format='JPEG' if ext=='jpg' else ext.upper())
        fixtures[ext]=buf.getvalue()
    buf=io.BytesIO()
    with wave.open(buf,'wb') as w:
        w.setparams((1,2,44100,0,'NONE',''))
        w.writeframes(bytes(8820))
    fixtures['wav']=buf.getvalue()
    script.write_text('ports='+repr(ports)+'\nfixtures='+repr(fixtures)+'\n'+Path('tests/work_guest.py').read_text())
    bundle=folder/'test'
    subprocess.run(['python3','tools/elfpack.py',bundle,'/probe='+str(script)],check=True)
    devices=[]
    for name in ('ca','proxy'):
        path=os.getenv('OB_'+name.upper())
        if path:devices+=['-fw_cfg','name=opt/ob/'+name+',file='+path]
    with boot(None,bundle=bundle,local=bool(devices),devices=devices) as vm:
        setup(vm)
        vm.key('f2')
        vm.expect('Open Terminal')
        time.sleep(.8)
        vm.type('python3 /probe')
        try:
            vm.expect('END MATRIX',1000)
        finally:
            print(vm.log())
