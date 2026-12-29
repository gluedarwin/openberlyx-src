"""Headless checks for the native compositor. Use emulator presentation times
for diagnostics only. QMP and software emulation add their own jitter."""
from boot import boot, setup, TOUCH
from PIL import Image, ImageChops
import time
import re

def move(vm, x, y):
    vm.command('input-send-event', events=[
        {'type':'abs', 'data':{'axis':a,'value':v*32767//size}}
        for a,v,size in [('x',x,1920), ('y',y,1080)]])

def button(vm, down):
    vm.command('input-send-event',events=[
        {'type':'btn', 'data':{'button':'left','down':down}}])

def drag(vm, x, y, dx, dy, steps):
    move(vm,x,y)
    time.sleep(.14)
    button(vm,True)
    time.sleep(.15)
    for i in range(1,steps+1):
        move(vm,x+dx*i//steps,y+dy*i//steps)
        time.sleep(.004)
    button(vm,False)
    time.sleep(.5)

def stats(vm):
    before=vm.log().count('Full-resolution alpha')
    vm.type('compositor')
    vm.wait(lambda:vm.log().count('Full-resolution alpha')>before)
    report=vm.log().rsplit('$ compositor',1)[-1]
    print(report,flush=True)
    return report

def compare_heads(vm):
    path=vm.path/'second.ppm'
    vm.command('screendump',filename=str(path.absolute()),device='second',head=0)
    with Image.open(path) as second:
        assert second.size==(1920,1080)
        assert ImageChops.difference(second,vm.screen()).getbbox() is None

with boot(None) as vm:
    setup(vm)
    time.sleep(3)
    vm.key('f2')
    vm.expect('Open Terminal')
    time.sleep(.6)
    # Check the actual title bar color at the expected destination and the
    # absence of stale pixels on the retired framebuffer after two flips.
    first=vm.screen()
    color=first.getpixel((720,176))
    assert first.getpixel((480,176))==color
    drag(vm,812,184,300,92,280)
    moved=vm.screen()
    assert moved.getpixel((1020,268))==color
    assert moved.getpixel((480,176))!=color
    report=stats(vm)
    assert int(re.search(r'reused (\d+)',report)[1])>5
    assert int(re.search(r'flips (\d+)',report)[1])>0
    drag(vm,1794,939,-110,-100,50)
    smaller=vm.screen()
    assert smaller.getpixel((1750,270))!=color
    assert smaller.getpixel((1150,270))==color
    vm.key('f5')
    time.sleep(.6)
    vm.click(535,623)
    before=vm.screen()
    for y in (352,415,480):
        vm.click(1408,y)
    after=vm.screen()
    for y in (352,415,480):
        assert before.getpixel((1406,y))!=after.getpixel((1406,y))
    print('PASS drag, resize, frame reuse, accessibility',flush=True)
    vm.key('f2')
    time.sleep(.65)
    vm.click(1598,280)
    time.sleep(.5)
    vm.key('f2')
    time.sleep(.5)
    vm.key('f12')
    vm.expect('Overlay 502')
    vm.key('esc')
    assert 'fault' not in vm.log().lower()

with boot(None,devices=['-device','secondary-vga,id=second,xres=1920,yres=1080,refresh_rate=120000']) as vm:
    setup(vm)
    vm.key('f2')
    vm.expect('Open Terminal')
    time.sleep(1)
    compare_heads(vm)
    report=stats(vm)
    assert 'Displays 2' in report and 'Output 2  8333 us' in report
    vm.key('meta_l')
    time.sleep(.75)
    compare_heads(vm)
    print('PASS dual 1080p display, independently paced 60/120 Hz mirror',flush=True)
