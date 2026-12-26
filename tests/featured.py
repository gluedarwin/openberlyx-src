"""Invoke the native fix resolver inside QEMU for each original Store path."""
import re,sys,os
from boot import boot, setup, Path, tempfile, subprocess, time
ports = re.findall(r"^  \{'[^']+','([^']+/[^']+)'", Path('gui/store.lua').read_text(), re.M)
assert len(set(ports)) == len(ports) == 105
with tempfile.TemporaryDirectory(dir="build") as t:
    folder=Path(t).resolve()
    script=folder/'probe'
    group=sys.argv[1] if len(sys.argv)>1 else 'all'
    script.write_text('group='+repr(group)+'\nports='+repr(ports)+'\n'+Path('tests/featured_guest.py').read_text())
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
            if group != 'source':
                vm.wait(lambda: 'Terminal raw mode' in vm.log().partition('EXEC editors/mg mg')[2] or 'BEGIN editors/ed' in vm.log(),150)
                if 'BEGIN editors/ed' not in vm.log():
                    time.sleep(1)
                    vm.key('ctrl','x')
                    time.sleep(.4)
                    vm.key('ctrl','c')
            vm.expect('END MATRIX',1000)
        finally:
            print(vm.log())
