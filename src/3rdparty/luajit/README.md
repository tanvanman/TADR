# LuaJIT, for the widgets in `src/widgets/` and the unit scripts in `src/units/`

Upstream: https://github.com/LuaJIT/LuaJIT, branch `v2.1`, commit
`b82d612fe6d4d9901e63cb9fb9d7ddd201b03180`. MIT licence, see `COPYRIGHT`.

Left out of the copy: what other processors need (their `src/lj_asm_*.h`, `lj_emit_*.h`,
`lj_target_*.h`, `vm_*.dasc` and `dynasm/dasm_*` but x86's), the makefiles (`Makefile`,
`src/Makefile`, `src/Makefile.dep`), `src/msvcbuild.bat` and the consoles' `src/*build.bat`, the
`luajit.exe` command line (`src/luajit.c`) and its Lua modules (`src/jit`), the documentation and the
rest of upstream's top folder (`doc/`, `etc/`, `README`, `.relver`, `.gitattributes`, `.gitignore`,
`src/.gitignore`, `src/host/README`). `src/luajit_relver.txt` holds the release number that
upstream's build takes from `.relver` and git.

Four changes were made to the files that are here. `grep -rn TADR src` finds each place, by a comment at its head, and a diff of `src/` against upstream's at the commit above shows every line of them.
Each makes work one instruction does in C count toward the count hook, as instructions do: upstream
calls the hook between instructions only, so one instruction that works on megabytes, or backtracks,
takes as long as it likes, and a host that limits a call by its count of instructions cannot stop it.
With no count hook set, nothing differs.

- The pattern matcher counts its steps (`match_work` in `src/lib_string.c`, through
  `lj_dispatch_work` in `src/lj_dispatch.c` and `.h`): one `string.find` whose pattern backtracks
  without end is one instruction that takes hours. Matching is about a tenth slower.
- `table.sort` counts each comparison the same way (`sort_comp` in `src/lib_table.c`): one sort of a
  large table is one instruction that takes seconds.
- Texts and `table.insert` count by their size (`WORK_BYTES` and `WORK_SLOT` in
  `src/lj_dispatch.h`): a text made, by its length, whether or not the string table has it already
  (`lj_str_new`, `src/lj_str.c`), two texts compared (`lj_meta_comp`, `src/lj_meta.c`), a text
  searched for a plain one (`str_find_aux`, `src/lib_string.c`), and the values `table.insert` moves
  (`src/lib_table.c`). Where no hook may be called, inside the VM or the runtime,
  `lj_dispatch_debt` counts it as debt (`hookdebt` in `global_State`, `src/lj_obj.h`) and sets the
  countdown to end at the next instruction, where `lj_dispatch_ins` hands the debt to the hook;
  `lua_sethook` clears it.
- Each charge is a size the call itself decides: a length, a count of values moved. None is taken
  from what differs between two machines running the same script: where a key hashes (the string
  seed is drawn for each state, and tables hash by address), when a table is rehashed, the shared
  buffer's size (the collector halves it), or what the string table already holds. So a host that
  ends a call by its count ends it at the same instruction on every machine. A buffer's growth and
  a table's rehash are not charged for that reason: both are paid for by the instructions that
  filled them, except a table kept near full while keys come and go.
- `lua_tadr_getcount` and `lua_tadr_setcount` (`src/lj_dispatch.c`) read and set the countdown to
  the hook's next call, and the debt. Upstream's `lua_gethookcount` gives only the count the hook
  was set with. A host that runs a call inside another, where the inner one may run on one machine
  only, gives the outer one back exactly what it had left.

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
(`git show -s --format=%ct`) in `src/luajit_relver.txt`, and change the commit here. Both hosts' tests
(`src/widgets/test/host_test.py`, `src/units/test/host_test.py`) fail by running out of time if
one is lost.
