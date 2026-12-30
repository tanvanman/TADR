# LuaJIT, for the unit scripts in `src/units/`

Upstream: https://github.com/LuaJIT/LuaJIT, branch `v2.1`, commit
`b82d612fe6d4d9901e63cb9fb9d7ddd201b03180`. MIT licence, see `COPYRIGHT`.

Left out of the copy: what other processors need, the makefiles, `msvcbuild.bat`, the `luajit.exe`
command line and its Lua modules (`src/jit`), the documentation. `src/luajit_relver.txt` holds the release number that upstream's
build takes from git.

Three changes were made to the files that are here. `grep -rn TADR src` finds each place, by a comment at its head, and a diff of `src/` against upstream's at the commit above shows every line of them.
Each makes work one instruction does in C count toward the count hook, as instructions do: upstream
calls the hook between instructions only, so one instruction that works on megabytes, or backtracks,
takes as long as it likes, and a host that limits a call by its count of instructions cannot stop it.
With no count hook set, nothing differs.

- The pattern matcher counts its steps (`match_work` in `src/lib_string.c`, through
  `lj_dispatch_work` in `src/lj_dispatch.c` and `.h`): one `string.find` whose pattern backtracks
  without end is one instruction that takes hours. Matching is about a tenth slower.
- `table.sort` counts each comparison the same way (`sort_comp` in `src/lib_table.c`): one sort of a
  large table is one instruction that takes seconds.
- Texts and tables count by their size (`WORK_BYTES`, `WORK_SLOT` and `WORK_NODE` in
  `src/lj_dispatch.h`): a text made (`lj_str_new`, `src/lj_str.c`), a buffer grown (`buf_grow`,
  `src/lj_buf.c`), two texts compared (`lj_meta_comp`, `src/lj_meta.c`), a text searched for a plain
  one (`str_find_aux`, `src/lib_string.c`), values moved by `table.insert` (`src/lib_table.c`) and a
  table resized (`lj_tab_resize`, `src/lj_tab.c`). Where no hook may be called, inside the VM or
  the runtime, `lj_dispatch_debt` counts it as debt (`hookdebt` in `global_State`, `src/lj_obj.h`)
  and sets the countdown to end at the next instruction, where `lj_dispatch_ins` hands the debt to
  the hook; `lua_sethook` clears it. A host that ends a call by its count then ends one that
  repeats such work at the same instruction on every machine.

`build.bat` (Windows, run by `src/DDraw/ddraw.vcxproj`) and `build-linux.sh` (msvc-wine) make
`out/lua51.lib` and `out/luajit.h`, and do nothing when those are newer than the sources. Both
differ from upstream's `msvcbuild.bat` in this:

- `/DLUAJIT_ENABLE_CHECKHOOK`: compiled loops look at the debug hook, so a script that never ends can
  be stopped. Nothing is compiled at present: `src/lua/core.c` turns the compiler off for every state,
  since its guards count instructions. The flag stays for the day a host turns it on again.
- `/DLUAJIT_DISABLE_FFI`: no access to memory or to Windows functions from Lua.
- `/MT`: the C runtime `tdraw.dll` uses.

To check this copy against upstream: `git clone https://github.com/LuaJIT/LuaJIT`, check out the commit
above, and `diff -r` its `src/` and `dynasm/` with these. Only the files that hold the changes above
differ, with `src/luajit_relver.txt` here alone and what is listed as left out there alone.

To take a newer LuaJIT: copy its `src/` and `dynasm/` over these, delete what is listed above, make the
changes above again (`git log -p` of those files shows them), put the commit's date
(`git show -s --format=%ct`) in `src/luajit_relver.txt`, and change the commit here. The host's test
(`src/units/test/host_test.py`) fails by running out of time if one is lost.
