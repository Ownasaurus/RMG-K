# macOS support: research, plan and status

Status, December 2026, on top of master at 0f8b52e8: the code, the packaging and the CI workflow are written,
but **nothing has run on a Mac yet**. Everything below that says "done" was
checked on a Windows PC only (see [What has been checked](#what-has-been-checked)).

## Do we need a Mac?

- **To compile and package: no.** GitHub Actions has Apple Silicon runners, and
  `.github/workflows/macos.yml` builds `RMG-K.app` and a `.dmg` on one.
- **To test: yes**, one Apple Silicon Mac (M1 or newer), ours or a tester's.
  A CI runner can start the app, but it can't tell whether a game renders
  correctly, has working sound, keeps a steady 60 FPS, reads a controller, or
  stays in sync in netplay. Don't release without this.
- **An Apple Developer account** (paid, yearly) isn't needed for testing, only
  for a download that opens without warnings. Without it users have to allow
  the app by hand under System Settings > Privacy & Security.

## What decides the approach

- RMG has already been ported to Apple Silicon:
  [RMG-macOS](https://github.com/estefan3112/RMG-macOS), a GPLv3 fork of the
  original RMG with signed releases. It has no netplay, raphnet or VRU support,
  and it isn't based on RMG-K, but its changes to the core, the plugins and the
  window code apply to us.
- mupen64plus-core has an arm64 recompiler that works on macOS since
  [#1184](https://github.com/mupen64plus/mupen64plus-core/pull/1184) and
  [#1198](https://github.com/mupen64plus/mupen64plus-core/pull/1198).
  Netplay depends on the recompiler for speed.
- Intel is on its way out. macOS 27 doesn't run on Intel Macs and is the last
  release with full Rosetta 2 support. Homebrew stopped building Intel packages
  in September 2026. GitHub's last Intel runner goes away in 2027.
- Apple's OpenGL stops at 4.1. That is enough for GLideN64. paraLLEl-RDP needs
  Vulkan, which MoltenVK provides on top of Metal.

## Plans

### Plan A: native Apple Silicon app (recommended)

Take the two core pull requests and the relevant changes of RMG-macOS, and port
what only RMG-K has: netplay, rollback, the lobby, scripting, replays and the
Vulkan OSD. This is what has been implemented.

For: fast, has a future, and most of the hard problems were already solved by
others. Against: arm64 and x64 use different recompilers, so netplay between a
Mac and a PC depends on both giving exactly the same results.

### Plan B: Intel app, run through Rosetta 2

Build the same sources for x86_64. Mac players then run the same recompiler as
everyone else, which removes most of the desync risk of plan A. But it is slower,
stops working for good with macOS 28, and there are no Homebrew packages for it
any more, so we would have to build Qt, SDL and the rest ourselves.

Keep it only as a fallback if plan A turns out to desync in a way we can't fix.
The core still cross-compiles for x86_64 macOS.

### Plan C: the Windows build through Wine or CrossOver

No work for us, but no support either: controllers, raphnet and GameCube
adapters, and Vulkan are all uncertain, and it depends on Rosetta too. Fine as
something players try on their own until plan A is out.

## Steps for plan A

### Phase 1: core and recompiler. Done, needs testing on a Mac

- [x] Core #1184 and #1198: code cache with `MAP_JIT`, W^X, the reserved `x18`
- [x] Rollback save states with the arm64 recompiler
- [x] Bring arm64 results in line with x64 where they differed (see
      [Netplay between Macs and PCs](#netplay-between-macs-and-pcs))
- [x] paraLLEl RSP: `MAP_JIT` code cache

### Phase 2: the app. Done, needs testing on a Mac

- [x] Libraries, plugins and paths: `.dylib`, `RMG-K.app/Contents/Resources`,
      `~/Library/Application Support/RMG-K`, `~/Library/Caches/RMG-K`
- [x] OpenGL 4.1 core profile, with swapping from the emulation thread through CGL
- [x] Vulkan through MoltenVK for paraLLEl-RDP and its OSD
- [x] Frame timing with `mach_wait_until`, no App Nap, no display sleep
- [x] Fonts for the OSD, ffmpeg from Homebrew for replay export
- [x] Processor, memory and macOS version in match reports
- [x] Netplay, rollback, lobby, scripting, raphnet and GameCube adapter code
      compiles for macOS

### Phase 3: build, package, CI. Written, has not run yet

- [x] CMake and `Source/Script/Build.sh`
- [x] `Package/macOS/Create.sh`: `RMG-K.app`, optional `.dmg`, signing
- [x] `.github/workflows/macos.yml`: build, package, start the app, upload
- [ ] Push a branch named `macos` (or `macos-...`) to run the workflow, and fix
      what it finds. Expect a few rounds: this is the first build
      with Apple's compiler and linker, and Homebrew's current libraries

### Phase 4: testing on a Mac

In this order, because each step depends on the ones before it:

1. [ ] The app opens from the `.dmg`, finds its plugins, keeps its settings
2. [ ] A game runs with GLideN64: picture, resizing, fullscreen, vsync on and off
3. [ ] Speed: full speed with the recompiler, no crash within 30 minutes,
       and again with the window in the background
4. [ ] Sound with RMG-Audio, and volume and mute
5. [ ] Input: keyboard (Cmd and Ctrl may be swapped), gamepad, hotkeys
6. [ ] raphnet adapter, GameCube adapter (macOS may not give up the device)
7. [ ] Save states, SRAM, screenshots, cheats, scripts
8. [ ] paraLLEl RSP and paraLLEl-RDP, with the OSD over it
9. [ ] Chat and OSD text, including Japanese
10. [ ] Replay playback and export to MP4 (export renders to a hidden window)
11. [ ] Netplay **Mac to Mac**: Kaillera, P2P, rollback, lobby. macOS asks for
        local network access the first time
12. [ ] Netplay **Mac to PC**: at least an hour for each game that matters, with
        no desync in either player's match report. See the next section

### Phase 5: release

- [ ] Developer ID certificate. Add the secrets `MACOS_CERTIFICATE` (base64 of
      the .p12), `MACOS_CERTIFICATE_PWD`, `APPLE_ID`, `APPLE_TEAM_ID` and
      `APPLE_APP_PASSWORD`; the workflow then signs and notarizes
- [ ] Decide on the bundle identifier before the first release, it can't change
      later without users losing their permissions. It is now
      `io.github.jay-day.RMG-K` (`BUNDLE_ID` in `Create.sh`), like the
      app ID on Linux; Apple doesn't allow the underscore
- [ ] Add the `.dmg` to the releases in `build.yml`
- [ ] Say in the release notes which macOS version is needed. That is the one of
      the runner (15), because Homebrew's libraries don't run on older ones

### Later

- Track memory writes, as Windows and Linux do, so that rollback saves copy only
  what changed. On a Mac every save copies all of the game's memory for now
- Updates from within the app (the updater is off on macOS)
- Opening games by double-clicking them in Finder
- KosmicKrisp instead of MoltenVK on macOS 26 and newer
- Metal instead of OpenGL, if Apple ever removes OpenGL

VRU and angrylion-plus aren't planned for macOS.

## Netplay between Macs and PCs

This is the biggest risk, and only testing can settle it.

Every player's emulator has to compute exactly the same thing. Macs use the
arm64 recompiler, PCs the x64 one, and those are separate code. Tests with random
N64 programs found places where they differed. The ones on the arm64 side are
fixed: division by zero, NaN and out-of-range float conversions, and sign
extension of some 32-bit values.

PCs do the game's floating point on the x87 unit, which rounds a `double` to 64
bits first and then again to 53. That changes the last bit now and then, so
arm64 calls `device/r4300/x87_compat.c`, which gives the x87's results, instead
of using its own instructions. `Tests/X87Compat` compares it with a real x87 and
only runs on x86-64. A change to what the x64 recompiler computes needs the same
change on arm64. The core and plugins are also built without fused multiply-adds
on arm64, because those round once where x64 rounds twice.

These differences remain, and they are in the **x64** recompiler that all current
players use:

- A `MULT`, `MULTU`, `DIV`, `DIVU` or `DSUBU` in the delay slot of a
  branch-likely instruction can give a wrong result. arm64 is correct here.
- `0x80000000 / -1`, and `DSLLV` with all three registers the same, crash on x64
  only.

One wrong result is the same on both, so it can't cause a desync: `SLTI` ignores
the upper half of a 64-bit value.

Commercial games probably rarely do any of this. Fixing the x64 side changes
results for existing players too, so all of them would have to update at the same
time. It should be a separate change.

Rollback matches now show this by themselves. With match reports, every 10th
frame's state is hashed, compared with the other players', and written to the
report. After each Mac to PC match, look in the match reports for a desync. It
is far more reliable than comparing pictures. Kaillera matches have no such
check.

The Enhanced frame buffer finds what games read from the frame buffer only on
64-bit Windows, so on a Mac (as on Linux) some of its effects can be missing. It
is made so that players with different settings stay in sync.

## Changes that also affect Windows and Linux

Review these with more care than the rest:

- `new_dynarec.c`: some 32-bit values lost their upper half in a branch delay
  slot, in `LWU`, or when kept in a register across a loop. This changes results
  for games that were affected, so **versions with and without this change
  shouldn't play each other**. `DSLL32` no longer crashes when nothing reads the
  upper half of its result
- `LobbyButtonHints.cpp`: `std::jthread` replaced, Apple's C++ library doesn't
  have `std::stop_callback`
- `RMG-Scripting`: QuickJS headers are included as `<quickjs/...>`. Its `VERSION`
  file hides the C++ header `<version>` on file systems that ignore case
- `wsi.cpp` of paraLLEl: waiting for a frame to be shown now has a time limit
- `GLideN64`: falls back to `glTexImage2DMultisample` if the newer function is
  missing

## What has been checked

All on Windows, without a Mac:

| Check | Result |
|---|---|
| The changed tree builds on Windows, starts, loads the core and plugins | passed |
| All C and C++ files of the app (about 290, and the generated ones) compile for arm64 macOS | passed |
| No symbols of other platforms left in those files | passed |
| The core compiles and links for arm64 and x86_64 macOS | passed |
| The plugins compile for arm64 macOS | passed, except for one file of GLideN64 that needs Apple's own OpenGL header |
| arm64 recompiler against a reference interpreter, in an ARM emulator: about 12,000 random blocks of 32-bit code | no differences |
| The same with 64-bit code, about 4,000 blocks | 3 differences, all `SLTI`, the same as on x64 |
| Both recompilers with and without rollback, on random code | identical |
| CMake configures as macOS (with a stand-in for Qt) | passed |
| Packaging script with stand-ins for Apple's tools; workflow and script linted | passed, except for the last step of the `.dmg` |

The compile checks used Zig's Clang with stand-ins for some of Apple's headers.
Linux was not built.

## Credits

The changes to the core are from the authors of the two pull requests above. Large
parts of the window, plugin and packaging changes are based on RMG-macOS.
