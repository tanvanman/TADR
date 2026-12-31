#!/usr/bin/env bash
# Build TADR's tdraw.dll (src/DDraw/ddraw.vcxproj, ReleasePublic|Win32) on Linux with msvc-wine's
# cl/link (https://github.com/mstorsjo/msvc-wine), without msbuild, which needs .NET under Wine.
# The flags mirror the project's ReleasePublic settings plus msbuild's v143 defaults.
#
#   build-linux.sh <tadr-checkout> <config> [-DNAME[=VALUE] ...]
#     config: ota prota escalation tazero bta mayhem twilight
#     -> src/DDraw/Public/<config><suffix>/tdraw.dll (+ .map), objects in src/DDraw/Release/<config><suffix>/
#     each -D adds a define and a suffix to the output folder (-DTADR_DEBUG_PIPE: -tadr_debug_pipe),
#     so a pipe build sits beside the plain one
#   build-linux.sh <tadr-checkout> --relay
#     -> src/DDraw/Release/tadrpipe/tadrpipe.exe, the line relay to the debug pipe
#
# MSVC_BIN is msvc-wine's x86 bin folder and MSVC_WINEPREFIX the prefix it runs in; the defaults are
# where msvc-wine's own install script puts them under ~/.local/opt.
set -euo pipefail

TADR="$(cd "$1" && pwd)"; CONF="$2"; shift 2
EXTRA=("$@")
MSVC="${MSVC_BIN:-$HOME/.local/opt/msvc/bin/x86}"
export WINEPREFIX="${MSVC_WINEPREFIX:-$HOME/.local/opt/msvc-wineprefix}" WINEDEBUG=-all
JOBS="${JOBS:-8}"
[ -x "$MSVC/cl" ] || { echo "no msvc-wine at $MSVC (set MSVC_BIN)" >&2; exit 2; }

DDRAW="$TADR/src/DDraw"
if [ "$CONF" = "--relay" ]; then
	mkdir -p "$DDRAW/Release/tadrpipe"
	# Builds of several configs may run at once, each ending here: each links in a folder of its own
	# and renames the result into place, so none finds the file open or half written.
	cd "$DDRAW/Release/tadrpipe"
	tmp="$(mktemp -d ./build.XXXXXX)"; trap 'rm -rf "$DDRAW/Release/tadrpipe/$tmp"' EXIT
	(cd "$tmp" && "$MSVC/cl" /nologo /O2 /EHsc /MT "$TADR/src/DebugPipeClient/tadrpipe.cpp" /Fe:tadrpipe.exe)
	mv -f "$tmp/tadrpipe.exe" tadrpipe.exe
	echo "OK: $DDRAW/Release/tadrpipe/tadrpipe.exe"
	exit 0
fi

DEF="TDRAW_CONFIG_$(echo "$CONF" | tr a-z A-Z)"
SUFFIX=""; for d in "${EXTRA[@]}"; do SUFFIX="$SUFFIX-$(echo "${d#-D}" | cut -d= -f1 | tr A-Z a-z)"; done
OBJ="Release/$CONF$SUFFIX"; OUT="Public/$CONF$SUFFIX"
cd "$DDRAW"; mkdir -p "$OBJ" "$OUT"

CLFLAGS=(/c /nologo /W3 /WX- /O2 /Ob1 /GF /Gm- /EHsc /MT /GS /Gy /fp:precise
         /Zc:wchar_t /Zc:forScope /Zc:inline /Gz /TP /FS
         /DWIN32 /DNDEBUG /D_WINDOWS /D_USRDLL /DDDRAW_EXPORTS /D_WINDLL /D_MBCS
         /D_WIN32_WINNT=0x0601 /DWINVER=0x0601 /D_STL_WIN32_WINNT=0x0601 "/D$DEF")
for d in "${EXTRA[@]}"; do CLFLAGS+=("/D${d#-D}"); done
CORE=DisplayBackend/CncCore.vcxproj     # the embedded display backend: a library of its own, mostly C, with its own flags
[ ! -f $CORE ] || CLFLAGS+=('/IVulkan\inc' '/IVulkan\shaders')

# The sources the project compiles, in project order (no file is excluded from the build).
mapfile -t SRCS < <(grep -o '<ClCompile Include="[^"]*"' ddraw.vcxproj | sed 's/.*Include="//; s/"$//; s#\\#/#g')
NEWEST_H=$(find . ../lua ../widgets ../units \( -iname '*.h' -o -iname '*.hpp' \) -printf '%T@\n' | sort -n | tail -1)

todo=()
for s in "${SRCS[@]}"; do
	o="$OBJ/$(echo "$s" | tr '/' '_' | sed 's/\.[^.]*$//').obj"
	# The project can spell a name in another case than the file's (Dialog.cpp is dialog.cpp). cl
	# opens it all the same, but -nt takes the file for absent, and so never newer than its object.
	# $o keeps the project's spelling: the link derives the same name, and Wine would write another
	# spelling into an object that is already there.
	if [ ! -f "$s" ]; then
		f="$(find . -ipath "./$s" -printf %P -quit)"
		[ -n "$f" ] || { echo "ddraw.vcxproj lists $s, which is not in $DDRAW" >&2; exit 1; }
		s="$f"
	fi
	if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || awk -v a="$(stat -c %Y "$o")" -v b="$NEWEST_H" 'BEGIN{exit !(b>a)}'; then
		todo+=("$s|$o")
	fi
done
"$TADR/src/3rdparty/luajit/build-linux.sh"
echo "tdraw $CONF$SUFFIX: ${#todo[@]} of ${#SRCS[@]} sources to compile"

export MSVC
[ ${#todo[@]} -eq 0 ] || printf '%s\n' "${todo[@]}" | xargs -P "$JOBS" -I{} bash -c '
	s="${1%%|*}"; o="${1##*|}"; shift
	rm -f "$o"                  # a failed compile must leave no object behind to be linked
	# The .c files are what runs Lua: C, and /Gd as the LuaJIT headers expect.
	case "$s" in *.c)
		for f; do shift; case "$f" in /Gz|/TP) ;; *) set -- "$@" "$f";; esac; done
		set -- "$@" /TC /Gd "/I../3rdparty/luajit/src" "/I../3rdparty/luajit/out";;
	esac
	"$MSVC/cl" "$@" "/Fo$o" "$s" 2>&1 | grep -v -E "^[^ ]+\.(cpp|CPP|c)\s*$" || true
	[ -f "$o" ] && [ "$o" -nt "$s" ] || { echo "COMPILE FAILED: $s"; exit 255; }
' _ {} "${CLFLAGS[@]}"

coreobjs=()
if [ -f $CORE ]; then
	COREFLAGS=(/c /nologo /W0 /O2 /GF /Gm- /EHsc /MT /GS /Gy /fp:precise /Zc:wchar_t /Zc:forScope /Zc:inline /Gd /FS
	           '/IDisplayBackend' '/IDisplayBackend\cnc-ddraw\inc' '/IDisplayBackend\cnc-ddraw\src\detours'
	           /FICncSymbolAliases.h /D_CRT_SECURE_NO_WARNINGS /DWIN32 /DNDEBUG /D_WINDOWS /D_USRDLL /D_MBCS
	           /D_WIN32_WINNT=0x0601 /DWINVER=0x0601 /D_STL_WIN32_WINNT=0x0601 "/D$DEF")
	todo=()
	while read -r s; do
		o="$OBJ/core_$(echo "$s" | tr '/' '_' | sed 's/\.[^.]*$//').obj"; s="DisplayBackend/$s"; coreobjs+=("$o")
		if [ ! -f "$o" ] || [ "$s" -nt "$o" ] || awk -v a="$(stat -c %Y "$o")" -v b="$NEWEST_H" 'BEGIN{exit !(b>a)}'; then todo+=("$s|$o"); fi
	done < <(grep -o '<ClCompile Include="[^"]*"' $CORE | sed 's/.*Include="//; s/"$//; s#\\#/#g')
	echo "display backend: ${#todo[@]} of ${#coreobjs[@]} sources to compile"
	[ ${#todo[@]} -eq 0 ] || printf '%s\n' "${todo[@]}" | xargs -P "$JOBS" -I{} bash -c '
		s="${1%%|*}"; o="${1##*|}"; shift; rm -f "$o"
		"$MSVC/cl" "$@" "/Fo$o" "$s" 2>&1 | grep -v -E "^[^ ]+\.(cpp|c)\s*$" || true
		[ -f "$o" ] || { echo "COMPILE FAILED: $s"; exit 255; }
	' _ {} "${COREFLAGS[@]}"
fi

"$MSVC/rc" /nologo /DNDEBUG "/D$DEF" /l 0x0409 "/fo$OBJ/ddraw.res" ddraw.rc

objs=(); for s in "${SRCS[@]}"; do objs+=("$OBJ/$(echo "$s" | tr '/' '_' | sed 's/\.[^.]*$//').obj"); done
"$MSVC/link" /nologo /DLL /MACHINE:X86 /INCREMENTAL:NO /DEF:tdraw.def "/OUT:$OUT/tdraw.dll" \
	"/MAP:$OUT/tdraw.map" "/IMPLIB:$OBJ/ddraw.lib" \
	"${objs[@]}" "${coreobjs[@]}" "$OBJ/ddraw.res" ../3rdparty/luajit/out/lua51.lib \
	imm32.lib user32.lib kernel32.lib gdi32.lib advapi32.lib winspool.lib comdlg32.lib shell32.lib \
	ole32.lib oleaut32.lib uuid.lib odbc32.lib odbccp32.lib avifil32.lib winmm.lib
echo "OK: $DDRAW/$OUT/tdraw.dll"
