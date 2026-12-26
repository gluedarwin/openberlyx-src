from pathlib import Path
for name in ('ob', 'store', 'demo'):
    data = Path(__file__).with_name(name+'.lua').read_bytes()
    print('static const char '+name+'[] = {' + ','.join(map(str,data)) + '};')
