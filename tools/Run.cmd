@echo off
setlocal
cd /d "%~dp0"
where qemu-system-x86_64.exe >nul 2>nul || set "PATH=%ProgramFiles%\qemu;%PATH%"
if not exist OpenBerlyx.raw goto error
for %%F in (OpenBerlyx.raw) do if not "%%~zF"=="536870912" goto error
set "sound="
if "%OB_AUDIO%"=="dsound" set "sound=-audiodev dsound,id=snd -device AC97,audiodev=snd"
set "touch="
qemu-system-x86_64.exe -device help 2>nul | findstr /C:"virtio-multitouch-pci" >nul && set "touch=-device virtio-multitouch-pci"
qemu-system-x86_64.exe -name OpenBerlyx -machine pc -m 2048 -smp 1 -cpu max -vga none -device VGA,edid=on,xres=1920,yres=1080,refresh_rate=60000 %touch% -device virtio-tablet-pci %sound% -nic user,model=rtl8139 -serial none -drive file=OpenBerlyx.raw,if=none,id=ob,format=raw -device ide-hd,drive=ob,bus=ide.0,unit=0,serial=OPENBERLYX-VM -boot c
if errorlevel 1 goto error
exit /b
:error
echo Check that QEMU for x86_64 is installed and the complete archive has been extracted.
pause
exit /b 1
