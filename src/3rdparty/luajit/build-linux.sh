#!/usr/bin/env bash
# lua51.lib for the 32-bit tdraw.dll, with msvc-wine. The same steps as build.bat, which says why
# each flag is there. Does nothing when the library is newer than every source.
#   MSVC_BIN, MSVC_WINEPREFIX: as for .agents/skills/tadr-drive/scripts/build-linux.sh
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
MSVC="${MSVC_BIN:-$HOME/.local/opt/msvc/bin/x86}"
export WINEPREFIX="${MSVC_WINEPREFIX:-$HOME/.local/opt/msvc-wineprefix}" WINEDEBUG=-all
exec 9>"$here/.build.lock"; flock 9        # builds of several configs share this one library
lib="$here/out/lua51.lib"
if [ -f "$lib" ] && [ -z "$(find "$here" -path "$here/out" -prune -o -type f ! -name .build.lock ! -name '*.bat' ! -name '*.md' -newer "$lib" -print -quit)" ]; then
	exit 0
fi
tmp="$(mktemp -d "$here/out.XXXXXX")"; trap 'rm -rf "$tmp"' EXIT
cp -r "$here/src" "$here/dynasm" "$tmp/"; cd "$tmp/src"
CL_FLAGS=(/nologo /c /O2 /W3 /arch:SSE2 /D_CRT_SECURE_NO_DEPRECATE "/D_CRT_STDIO_INLINE=__declspec(dllexport)__inline"
          /DLUAJIT_DISABLE_FFI /DLUAJIT_ENABLE_CHECKHOOK)
LIBS=(lib_base.c lib_math.c lib_bit.c lib_string.c lib_table.c lib_io.c lib_os.c lib_package.c lib_debug.c lib_jit.c lib_ffi.c lib_buffer.c)
run() { wine "./$1" "${@:2}"; }
"$MSVC/cl" "${CL_FLAGS[@]}" host/minilua.c
"$MSVC/link" /nologo /out:minilua.exe minilua.obj
run minilua.exe ../dynasm/dynasm.lua -LN -D WIN -D JIT -D ENDIAN_LE -D FPU -o host/buildvm_arch.h vm_x86.dasc
run minilua.exe host/genversion.lua
"$MSVC/cl" "${CL_FLAGS[@]}" /I . /I ../dynasm host/buildvm*.c
"$MSVC/link" /nologo /out:buildvm.exe buildvm.obj buildvm_asm.obj buildvm_fold.obj buildvm_lib.obj buildvm_peobj.obj
run buildvm.exe -m peobj -o lj_vm.obj
for d in bcdef ffdef libdef recdef; do run buildvm.exe -m $d -o lj_$d.h "${LIBS[@]}"; done
run buildvm.exe -m folddef -o lj_folddef.h lj_opt_fold.c
"$MSVC/cl" "${CL_FLAGS[@]}" /MT /GS- ljamalg.c
"$MSVC/lib" /nologo /nodefaultlib /OUT:lua51.lib ljamalg.obj lj_vm.obj
mkdir -p "$here/out"; cp luajit.h "$here/out/"; mv -f lua51.lib "$lib"
echo "OK: $lib"
