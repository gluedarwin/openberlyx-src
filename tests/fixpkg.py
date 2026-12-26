from boot import boot, setup, time

with boot(None) as vm:
    setup(vm)
    vm.key("f2")
    vm.expect("Open Terminal")
    time.sleep(1)
    vm.type("fixpkg install par --offline --opt=s --define=TEST=1")
    vm.expect("Custom build textproc/par -Os -DTEST=1", 90)
    vm.expect("Installed Par-", 180)
    vm.type("echo words > words.txt")
    time.sleep(1)
    vm.type("par < words.txt")
    vm.expect("\nwords\n")
    vm.type("fixpkg install par --opt=9")
    vm.expect("unknown or invalid build option")
    print("PASS custom GCC arguments, execution and invalid option rejection")
