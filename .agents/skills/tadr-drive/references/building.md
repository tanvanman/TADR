# Building what an instance runs

An instance runs `tdraw.dll` built with `TADR_DEBUG_PIPE`, for the mod's config (`references/mods.md`).
The build sits beside the plain one, in `src/DDraw/Public/<config>-tadr_debug_pipe/tdraw.dll`,
which is where `tadr-cli create` looks. The recorder is the committed one,
`prebuilt/recorder/<config>/`.

```
tadr-cli build --config prota      # one config; --config all builds the seven
```

- **Windows:** Visual Studio's MSBuild (found with `vswhere`; Visual Studio or its Build Tools, with
  the C++ workload) builds `src/DDraw/ddraw.vcxproj` as `ReleasePublic|x86`, as the CI does, with
  `TDRAW_CONFIG` set to the config's define and `TADR_DEBUG_PIPE`. By hand:
  ```
  msbuild src\DDraw\ddraw.vcxproj /p:Configuration=ReleasePublic /p:Platform=x86 ^
      /p:TDRAW_CONFIG=TDRAW_CONFIG_PROTA%3BTADR_DEBUG_PIPE ^
      /p:OutDir=Public\prota-tadr_debug_pipe\ /p:IntDir=Release\prota-tadr_debug_pipe\
  ```
  `%3B` is a `;` that MSBuild keeps inside the value instead of splitting the property there.
- **Linux:** `scripts/build-linux.sh` builds with msvc-wine's `cl` and `link`
  (https://github.com/mstorsjo/msvc-wine), compiling the `.cpp` files `ddraw.vcxproj` lists, and
  the display backend's that `DisplayBackend/CncCore.vcxproj` lists, so a
  new source file must be added to `ddraw.vcxproj` (and `ddraw.vcxproj.filters`) to be built.
  `MSVC_BIN` names msvc-wine's x86 `bin` folder and `MSVC_WINEPREFIX` its prefix; `JOBS` the
  compiles at once. It also builds the relay, `src/DDraw/Release/tadrpipe/tadrpipe.exe`, which
  only Linux needs.

**After a rebuild**, relaunch: `launch` copies the instance's DLL into its folder each time, and
`launch --dll PATH` records another one. Then check the log:

```
tadr-cli log <name> --grep "DebugPipe|input hooks"
```

shows `[DebugPipe] server started on \\.\pipe\tadr-<name>`, and `input hooks: 4 of 4 in the exe`
and `3 of 4 in tdraw` (tdraw.dll imports no `GetFocus`), and
`input hooks: the mouse thread's pointer call hooked`.
