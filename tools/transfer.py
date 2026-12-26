"""Generate IEC sRGB and ST 2084 tables without kernel floating point."""
def linear(x):
    return x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4
def encode(x):
    return 12.92*x if x<=.0031308 else 1.055*x**(1/2.4)-.055
def pq(x):
    y=(x*203/10000)**(2610/16384)
    return ((3424/4096+2413/128*y)/(1+2392/128*y))**(2523/32)
for t,name,count,fn,maximum in [('uint16_t','linear12',256,linear,4095),('uint8_t','srgb8',4096,encode,255),('uint16_t','pq10',4096,pq,1023)]:
    print('static const '+t+' '+name+'[]={')
    for i in range(0,count,16):
        print(','.join(str(round(maximum*fn(j/(count-1)))) for j in range(i,i+16))+',')
    print('};')
