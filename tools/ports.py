from pathlib import Path
for f in sorted(Path('gui/apps').glob('*.lua')):
    data = f.read_bytes()
    assert len(data)<32768 and b'\0' not in data
    print('static const char app_'+f.stem+'[] = {'+','.join(map(str,data))+',0};')
