#!/bin/sh
set -eu
mkdir -p build/busybox
tar xjf vendor/busybox.tar.bz2 --strip-components=1 -C build/busybox
cd build/busybox
# Configure only requested applets, with their upstream option defaults.
make defconfig >/dev/null 2>&1
cp .config .defaults
make allnoconfig >/dev/null
python3 - <<'PY'
from pathlib import Path
import re
cmd=Path('../../abi/commands.txt').read_text().split()
want={name.upper().replace('-','_') for name in cmd}
want.update('BUSYBOX ASH ASH_ECHO ASH_PRINTF ASH_TEST ASH_GETOPTS SH_IS_ASH BB_SYSCTL TEST1 TEST2 SHOW_USAGE FEATURE_VERBOSE_USAGE LFS LONG_OPTS INCLUDE_SUSv2 USE_BB_CRYPT USE_BB_CRYPT_SHA ASH_OPTIMIZE_FOR_SIZE ASH_INTERNAL_GLOB ASH_CMDCMD ASH_BASH_COMPAT ASH_HELP ASH_ALIAS ASH_RANDOM_SUPPORT UNICODE_SUPPORT DESKTOP FLOAT_DURATION GUNZIP BUNZIP2 TLS FEATURE_IPV6 FEATURE_SH_EXTRA_QUIET FEATURE_TAR_CREATE FEATURE_WGET_HTTPS'.split())
want.difference_update(['FEATURE_SH_STANDALONE','FEATURE_SH_NOFORK'])
lines=[]
for line in Path('.defaults').read_text().splitlines():
    m=re.match(r'(?:# )?CONFIG_(\w+)(.*)',line)
    if not m: continue
    key,value=m.groups()
    if key=="FEATURE_DEFAULT_PASSWD_ALGO": value='="sha512"'
    elif key in want: value='=y'
    elif key in ('FEATURE_SH_STANDALONE','FEATURE_SH_NOFORK','FEATURE_WGET_OPENSSL','FEATURE_SUID','FEATURE_SUID_CONFIG','FEATURE_EDITING','FEATURE_SYSLOGD_CFG','FEATURE_UTMP','FEATURE_WTMP','FEATURE_SH_EMBEDDED_SCRIPTS'): value=' is not set'
    elif value=='=y' and not key.startswith(('FEATURE_','IFUPDOWN_','NC_','UDHCP_','ASH_MATH')): value=' is not set'
    lines.append(('' if value.startswith('=') else '# ')+'CONFIG_'+key+value)
Path('.config').write_text('\n'.join(lines)+'\n')
PY
yes "" 2>/dev/null | make oldconfig >/dev/null
make -j4 CC="${MUSL_CC:-musl-gcc}" EXTRA_CFLAGS="-idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu" busybox
