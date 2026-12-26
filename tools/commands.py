"""Generate executable aliases and verify the requested command inventory."""
import re
from pathlib import Path
names=Path("abi/commands.txt").read_text().split()
extra=Path("tools/obtools/names.txt").read_text().split()
busy=re.findall('^"([^"]+)" ',Path("build/busybox/include/applet_tables.h").read_text(),re.M)
if len(names)!=len(set(names)):
    raise SystemExit("duplicate command")
rows=[]
for name in names:
    provider='obtop' if name=='obtop' else 'obtools' if name in extra else 'busybox' if name in busy else 'ash' if name=='ulimit' else None
    if not provider:
        raise SystemExit("missing applet "+name)
    rows.append(name+'\t'+provider)
Path("build/commands.tsv").write_text('\n'.join(rows)+'\n')
for name in extra:
    print('"'+name+'\\0"')
Path("build/native/requested.inc").write_text("".join('"'+name+'\\0"\n' for name in names))
Path("build/native/bin.inc").write_text("".join('"'+name+'",\n' for name in ['.', '..', *sorted(set(extra+busy+['drive']))]))
