"""Generate compact masks and contextual forms from the Unicode database."""
import os
import unicodedata as ud
from pathlib import Path
from PIL import ImageFont

root = Path("desktop/assets/fonts")
forms = {}
for c in range(0xfb50, 0xff00):
    d = ud.decomposition(chr(c)).split()
    if len(d) == 2 and d[0] in ('<isolated>', '<final>', '<initial>', '<medial>'):
        forms.setdefault(int(d[1],16), [0]*4)[['<isolated>', '<final>', '<initial>', '<medial>'].index(d[0])] = c
codes = sorted(set(range(32,127)) | set(range(0x600,0x700)) | set(range(0xa0,0x100)) |
               {0x2013,0x2014,0x2018,0x2019,0x201c,0x201d,0x20ac,0x2190,0x2192,0x2197} |
               {c for row in forms.values() for c in row if c} | {0xb0,0xd7,0xf7,0xbb,0xab,0xfdfc,0x2026,0x2022,0x2713})
print('static const unsigned short shapes[256][4]={')
for c,row in forms.items():
    if 0x600 <= c < 0x700:
        print('[%d]={%s},' % (c-0x600, ','.join(map(str,row))))
print('};')
masks=bytearray()
print('static const struct glyph fonts[][%d]={' % len(codes))
for style,size in [('',16),('-Bold',16),('',19),('-Bold',25),('Mono',18)]:
    def face(name):
        weight = 'Bold' if style == '-Bold' else 'Regular'
        return ImageFont.truetype(root / f'{name}-{weight}.ttf',size,layout_engine=ImageFont.Layout.BASIC)
    regular,arabic=face("Lato"),face("Vazirmatn")
    print('{')
    for c in codes:
        f=arabic if 0x600<=c<=0x6ff or c>=0xfb50 else regular
        mask,(x,y)=f.getmask2(chr(c),mode="L",anchor="ls")
        advance = round(f.getlength(chr(c)))
        if style == 'Mono' and c < 128:
            x = (11-mask.size[0])//2
            advance = 11
        print('{%d,%d,%d,%d,%d,%d,%d},'%(len(masks),c,x,y,*mask.size,advance))
        masks.extend(bytes(mask))
    print('},')
print('};\nstatic const unsigned char masks[]=')
for i in range(0,len(masks),40):
    print('"'+''.join('\\%03o'%n for n in masks[i:i+40])+'"')
print(';')
