from boot import *
import sys
with boot(None) as vm:
    setup(vm)
    vm.key('f2')
    vm.expect('Open Terminal')
    time.sleep(.9)
    for name in sys.argv[1:]:
        start=len(vm.log())
        vm.type('fix install '+name)
        vm.wait(lambda:'ELF exit' in vm.log()[start:],360)
        print(vm.log()[start:],flush=True)
        if 'ELF exit 0' not in vm.log()[start:]:continue
        start=len(vm.log())
        vm.type(name+(' /Home/.fix/.hexedit' if name=='hexedit' else ' -s' if name=='minicom' else ''))
        time.sleep(4)
        vm.screen().resize((960,540)).save('../'+name+'.png')
        print(vm.log()[start:],flush=True)
        vm.key('ctrl','c')
        time.sleep(.6)
