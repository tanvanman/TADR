@echo off
rem lua51.lib and luajit.h for the 32-bit tdraw.dll. README.md says why each flag is there.
rem Run from a prompt, or a build, that has the x86 compiler on its path.
setlocal
set HERE=%~dp0
set OUT=%HERE%out
powershell -NoProfile -ExecutionPolicy Bypass -Command "$l = Get-Item '%OUT%\lua51.lib' -ErrorAction SilentlyContinue; if (-not $l -or -not (Test-Path '%OUT%\luajit.h')) { exit 1 }; $n = Get-ChildItem '%HERE%src', '%HERE%dynasm', '%HERE%build.bat' -Recurse -File | Where-Object { $_.LastWriteTime -gt $l.LastWriteTime } | Select-Object -First 1; if ($n) { exit 1 }"
if not errorlevel 1 exit /b 0

set TMPDIR=%HERE%out.build
if exist "%TMPDIR%" rmdir /s /q "%TMPDIR%"
xcopy /e /i /q /y "%HERE%src" "%TMPDIR%\src" >nul || exit /b 1
xcopy /e /i /q /y "%HERE%dynasm" "%TMPDIR%\dynasm" >nul || exit /b 1
pushd "%TMPDIR%\src"

set CF=/nologo /c /O2 /W3 /arch:SSE2 /D_CRT_SECURE_NO_DEPRECATE "/D_CRT_STDIO_INLINE=__declspec(dllexport)__inline" /DLUAJIT_DISABLE_FFI /DLUAJIT_ENABLE_CHECKHOOK
set LIBS=lib_base.c lib_math.c lib_bit.c lib_string.c lib_table.c lib_io.c lib_os.c lib_package.c lib_debug.c lib_jit.c lib_ffi.c lib_buffer.c

cl %CF% host\minilua.c || goto fail
link /nologo /out:minilua.exe minilua.obj || goto fail
.\minilua ..\dynasm\dynasm.lua -LN -D WIN -D JIT -D ENDIAN_LE -D FPU -o host\buildvm_arch.h vm_x86.dasc || goto fail
.\minilua host\genversion.lua || goto fail
cl %CF% /I . /I ..\dynasm host\buildvm.c host\buildvm_asm.c host\buildvm_fold.c host\buildvm_lib.c host\buildvm_peobj.c || goto fail
link /nologo /out:buildvm.exe buildvm.obj buildvm_asm.obj buildvm_fold.obj buildvm_lib.obj buildvm_peobj.obj || goto fail
.\buildvm -m peobj -o lj_vm.obj || goto fail
.\buildvm -m bcdef -o lj_bcdef.h %LIBS% || goto fail
.\buildvm -m ffdef -o lj_ffdef.h %LIBS% || goto fail
.\buildvm -m libdef -o lj_libdef.h %LIBS% || goto fail
.\buildvm -m recdef -o lj_recdef.h %LIBS% || goto fail
.\buildvm -m folddef -o lj_folddef.h lj_opt_fold.c || goto fail
cl %CF% /MT /GS- ljamalg.c || goto fail
lib /nologo /nodefaultlib /OUT:lua51.lib ljamalg.obj lj_vm.obj || goto fail
if not exist "%OUT%" mkdir "%OUT%"
copy /y luajit.h "%OUT%\" >nul || goto fail
copy /y lua51.lib "%OUT%\" >nul || goto fail
popd
rmdir /s /q "%TMPDIR%"
echo LuaJIT: %OUT%\lua51.lib
exit /b 0

:fail
popd
echo LuaJIT did not build
exit /b 1
