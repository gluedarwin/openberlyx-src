"""Drive interactive applications using OB's real keyboard and terminal."""
from boot import boot, setup, time
with boot(None) as vm:
    setup(vm)
    vm.key('f2')
    vm.expect('Open Terminal')
    time.sleep(1)
    def cmd(line):
        n=len(vm.log())
        vm.type(line)
        vm.wait(lambda:'ELF exit' in vm.log()[n:],120)
        print(vm.log()[n:],flush=True)
    cmd('fix install nano joe mg ncdu htop cmatrix sl')
    for name,exitkeys in [('nano',[('ctrl','x'),('y',),('ret',)]),
                          ('joe',[('ctrl','k'),('x',)]),
                          ('ncdu',[('q',)]),('htop',[('q',)]),('cmatrix',[('q',)]),('sl',[]),('mg',[('ctrl','x'),('ctrl','s'),('ctrl','x'),('ctrl','c')])]:
        n=len(vm.log())
        editor=name in ('nano','mg','joe')
        vm.type(name+(' '+name+'.txt' if editor else ''))
        vm.wait(lambda: 'ELF exit' in vm.log()[n:] or 'Terminal raw mode' in vm.log()[n:],45)
        time.sleep(2)
        if 'ELF exit' not in vm.log()[n:]:
            if editor:vm.type('check'+name,False)
            for keys in exitkeys:
                vm.key(*keys)
                time.sleep(.6)
        try:vm.wait(lambda:'ELF exit' in vm.log()[n:],35)
        except AssertionError:
            print('TIMEOUT',name,flush=True)
            break
        print(vm.log()[n:],flush=True)
        if editor:cmd('cat '+name+'.txt')
