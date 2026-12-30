# LuaJIT, for the widgets in `src/widgets/` and the unit scripts in `src/units/`

Upstream: https://github.com/LuaJIT/LuaJIT, branch `v2.1`, commit
`b82d612fe6d4d9901e63cb9fb9d7ddd201b03180`. MIT licence, see `COPYRIGHT`.

Left out of the copy: what other processors need, the makefiles, `msvcbuild.bat`, the `luajit.exe`
command line and its Lua modules (`src/jit`), the documentation. `src/luajit_relver.txt` holds the release number that upstream's
build takes from git.

Two changes were made to the files that are here; `grep -rn 'TADR\|match_work' src` finds every line of them:

- The pattern matcher counts its steps toward the count hook (`match_work` in `src/lib_string.c`,
  `lj_dispatch_work` in `src/lj_dispatch.c` and `.h`). Upstream calls the hook between instructions
  only, and one `string.find` whose pattern backtracks without end is one instruction that takes
  hours. With no count hook set, nothing differs. Matching is about a tenth slower.
- `table.sort` counts each comparison the same way (`sort_comp` in `src/lib_table.c`): one sort of a
  large table is one instruction that takes seconds.

`build.bat` (Windows, run by `src/DDraw/ddraw.vcxproj`) and `build-linux.sh` (msvc-wine) make
`out/lua51.lib` and `out/luajit.h`, and do nothing when those are newer than the sources. Both
differ from upstream's `msvcbuild.bat` in this:

- `/DLUAJIT_ENABLE_CHECKHOOK`: compiled loops look at the debug hook, so a script that never ends can
  be stopped. Nothing is compiled at present: `src/lua/core.c` turns the compiler off for every state,
  since its guards count instructions. The flag stays for the day a host turns it on again.
- `/DLUAJIT_DISABLE_FFI`: no access to memory or to Windows functions from Lua.
- `/MT`: the C runtime `tdraw.dll` uses.

To take a newer LuaJIT: copy its `src/` and `dynasm/` over these, delete what is listed above, make the
changes above again (`git log -p` of those files shows them), put the commit's date
(`git show -s --format=%ct`) in `src/luajit_relver.txt`, and change the commit here. Both hosts' tests
(`src/widgets/test/host_test.py`, `src/units/test/host_test.py`) fail by running out of time if
one is lost.
