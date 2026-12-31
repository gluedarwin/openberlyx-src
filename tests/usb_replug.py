"""Switch between the built-in Ethernet jack and a USB network device."""
from boot import boot, setup
with boot(None, devices=['-device','pci-ohci,id=ohci','-m','2048','-netdev',
                        'user,id=phone,net=10.44.0.0/24,host=10.44.0.2,dns=10.44.0.3']) as v:
    try:
        setup(v)
        v.expect("DHCP 10.0.2.15")
        for cycle in (1,2):
            v.command('device_add',driver='usb-net',bus='ohci.0',netdev='phone',id='tether')
            v.wait(lambda:v.log().count('DHCP 10.44.0.15')>=cycle,22)
            v.command('device_del',id='tether')
            v.wait(lambda:v.log().count('DHCP 10.0.2.15')>cycle,22)
        print('PASS two hot-plug cycles with wired DHCP fallback')
    finally:
        print(v.log()[-780:])
