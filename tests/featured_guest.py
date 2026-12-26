import os,sys,time
env={'__name__':'probe'}
exec(open('/usr/lib/fix.py').read(),env)
args=dict(tree='--version',htop='--version',nano='--version',vim='--version',joe='--version',mg='-V',
          ncdu='-v',less='--version',most='-v',tmux='-V',dvtm='-v',sl='-h',pv='--version',lsof='-v',
          lynx='-version',links='-version',elinks='-version',w3m='-version',sqlite3='-version',nasm='-v',
          fortune='-f',cmatrix='-V',minicom='-v',zip='-v',unzip='-v',pax='-Z',pngcrush='-version',
          optipng='-v',jpegoptim='--version',wavpack='--version',lame='--version',calcurse='-v')
args.update({'bmake':'-V','7zz':'i','gnuchess':'--version','ccache':'--version','bc':'--version','units':'--version','xmlstarlet':'--version'})
runtime=env['runtime_packages']()
for p in ports:
    if group == 'elf' and p not in runtime:continue
    if group == 'source' and p in runtime:continue
    print('BEGIN',p,flush=True)
    try:
        env['main'](['install',p])
        cmd=env['receipt'](p.split('/')[1])[3][0]
        print('EXEC',p,cmd,flush=True)
        path='/Home/.fix/'+cmd
        options={'bmake':['-V','MAKE_VERSION'], 'bzip2':['-k','/tmp/compress-me'], 'pax':['-w','-f','/tmp/check.tar','/etc/hosts'], 'sl':[], 'mg':['-n'], 'joe':['-help']}
        if cmd=='bzip2':
            with open('/tmp/compress-me','w') as f: f.write('OpenBerlyx'*200)
        pid=os.spawnv(os.P_NOWAIT,path,[path]+options.get(cmd,[args.get(cmd,'--version')]))
        end=time.monotonic()+(30 if cmd in ('sl','mg') else 5)
        while True:
            done,status=os.waitpid(pid,os.WNOHANG)
            if done:
                rc=os.waitstatus_to_exitcode(status)
                break
            if time.monotonic()>end:
                os.kill(pid,9)
                os.waitpid(pid,0)
                rc=124
                break
            time.sleep(.04)
        if cmd=='bzip2' and rc==0:
            assert open('/tmp/compress-me.bz2','rb').read(3)==b'BZh'
        print('EXIT',p,rc,flush=True)
    except Exception as e:
        print('FAIL',p,str(e)[:140],flush=True)
print('END MATRIX',flush=True)
