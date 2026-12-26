import os,time
env={'__name__':'probe'}
exec(open('/usr/lib/fix.py').read(),env)
def write(name,data):
    with open(name,'wb') as f:f.write(data)
def read(name):
    with open(name,'rb') as f:return f.read()
os.chdir('/tmp')
text=b'alpha\nbeta\n'
write('sample',text)
write('tiny.aff',b'SET UTF-8\n')
write('tiny.dic',b'1\nbeta\n')
for ext,blob in fixtures.items():write('input.'+ext,blob)
write('dos',b'a\r\nb\r\n')
write('doc',b'<n>rain</n>')
write('src',b'db 0x61,0x62\n')
write('makefile',b'all:\n\t@echo made\n')
write('html',b'<html><body>sampleword</body></html>')
write('json',b'{"a":12}\n')
write('sum',b'12+25\n')
write('other',b'alpha\ngamma\n')
write('patchfile',b'--- target\n+++ target\n@@ -1,2 +1,2 @@\n alpha\n-beta\n+gamma\n')
write('target',text)
write('edscript',b'1s/alpha/omega/\nw edited\nq\n')
write('macro',b"define(`x',`hello')x\n")
write('asm',b'bits 64\ndb 0x61,0x62\n')
cases={
'tree':('-L 1 .','sample'),'rg':('alpha sample','alpha'),'fd':('-j 1 sample .','sample'),
'jq':('.a json','12'),'sqlite3':(":memory: 'select 6*7;' ",'42'),'bc':('<sum','37'),
'nasm':('-f bin asm -o result; cat result','ab'),'gawk':("'{print toupper($1)}' sample",'ALPHA'),
'diff':('sample other','gamma'),'patch':('target <patchfile; cat target','gamma'),
'dos2unix':('-n dos unix; cat unix','a\nb'),'xmlstarlet':('sel -t -v /n doc','rain'),
'm4':('macro','hello'),'ed':('-s sample <edscript; cat edited','omega'),
'pv':('-q sample','beta'),'pcre2grep':('^a sample','alpha'),'gmake':('-f makefile','made'),
'bmake':('-f makefile','made'),'python312':("-c 'print(sum(range(11)))'",'55'),
'curl':('-s file:///tmp/sample','alpha'),'lynx':('-dump -force_html html','sampleword'),
'links':('-dump -force_html html','sampleword'),'elinks':('-dump html','sampleword'),'w3m':('-T text/html -dump html','sampleword'),
'less':('sample','alpha'),'most':('sample','alpha'),'zip':('-q a.zip sample; /Home/.fix/unzip -p a.zip sample','beta'),
'lunzip':('-dc input.lz','alpha'),'cabextract':('-p input.cab','beta'),'unzip':('-p input.zip sample','alpha'),'bsdtar':('-cf b.tar sample && /Home/.fix/bsdtar -xOf b.tar sample','alpha'),
'pax':('-wf p.tar sample && /Home/.fix/pax -f p.tar','sample'),
'7zz':('a a.7z sample && /Home/.fix/7zz x -so a.7z sample','beta'),
'rsync':('sample copied && cat copied','alpha'),'units':('-t km m','1000'),
'vim':("-Nu NONE -n -es -c 'w saved' -c 'q!' sample; cat saved",'alpha'),
'fortune':('/usr/share/fortune/fortunes',None),'lsof':('-p 100','100'),'dust':('-d 0 .','tmp'),
'ccache':('--show-config','cache_dir'),
'gnuchess':("--xboard <chess",'move'),'calcurse':('-a',None)}
write('chess',b'go\nquit\n')
for c in ['gzip','bzip2','xz','lz4','zstd','lunzip']:
    if c!='lunzip':cases[c]=('-c sample >packed && /Home/.fix/'+c+' -dc packed','alpha\nbeta')
cases.update({
'pngcrush':('-q input.png crush.png','PNG'),'optipng':('-out opt.png input.png','PNG'),
'jpegoptim':('-f input.jpg','OK'),'gifsicle':('--info input.gif','8x8'),
'flac':('-s -f input.wav -o sound.flac','fLaC'),'oggenc':('-Q -o sound.ogg input.wav','OggS'),
'opusenc':('--quiet input.wav sound.opus','OggS'),'lame':('--silent input.wav sound.mp3',None),
'mpg123':('-q -w decoded.wav sound.mp3','RIFF'),'wavpack':('-q input.wav -o sound.wv','wvpk'),
'tmux':('new-session -d -s t && /Home/.fix/tmux list-sessions','t:'),
'aspell':('list <sample','alpha'),'hunspell':('-d /tmp/tiny -l <sample','alpha'),
'calcurse':('-G -Q --days=1',None),'tig':('show HEAD',None),'wget':('-O copy file:///tmp/sample && cat copy','beta')
})
outputs={'pngcrush':'crush.png','optipng':'opt.png','flac':'sound.flac','oggenc':'sound.ogg','opusenc':'sound.opus','lame':'sound.mp3','mpg123':'decoded.wav','wavpack':'sound.wv'}
for p in ports:
    cmd=p.split('/')[1]
    try:
        env['main'](['install',p])
        cmd=env['receipt'](cmd)[3][0]
        if cmd not in cases:
            print('SKIP',p,flush=True);continue
        args,expected=cases[cmd]
        write('out',b'')
        sh='( /Home/.fix/'+cmd+' '+args+' ) >out 2>err'
        pid=os.spawnv(os.P_NOWAIT,'/bin/sh',['sh','-c',sh])
        until=time.monotonic()+6
        while True:
            done,status=os.waitpid(pid,os.WNOHANG)
            if done:break
            if time.monotonic()>until:
                os.kill(pid,9);os.waitpid(pid,0);status=124;break
            time.sleep(.04)
        data=read(outputs.get(cmd,'out'))
        ok=(expected.encode() in data if expected else bool(data)) and (status==0 or (cmd=='diff' and status==256))
        if cmd=='lynx' and b'<html>' in data:ok=False
        print('GOOD' if ok else 'BAD',p,status,repr(data[:15]),repr(read('err')[:55]),flush=True)
    except Exception as e:print('BAD',p,str(e),flush=True)
print('END MATRIX',flush=True)
