# Repository analysis run overview

| Item | Value |
| --- | --- |
| Analysis run | `a5c530292a9b42acb5658a960dfc60e2` |
| Evaluated source commit | `0e5f629ff8b432157b9dc954ea7ea640ae6e22a7` ("Let the host swap ports in a running rollback match") |
| Date | 2026-12-08 |
| Request | Security, logic, edge cases, boundaries, concurrency, persistence, failure recovery and test coverage review, with grouped Markdown reports |
| Result | 48 deduplicated issues: 1 High, 19 Medium, 27 Low, 1 Info. No Critical issues. One issue was added and two were extended after independent QA (see [Independent QA resolution](#independent-qa-resolution)). |
| Completeness | **Not a complete analysis.** See [Coverage gaps](#coverage-gaps). |

## Reports

- [findings.md](findings.md) contains every issue. The original 47 are ordered by severity; the one issue added after QA is appended at the end so earlier designations stay stable. Each issue section starts with its own designation heading and has these fields: Summary, Severity, Confidence, Source locations, Trigger, Evidence, Impact, Remediation, Verification status, Proposed validation.

This overview contains supporting notes only and lists no issue designations.

## How the analysis was done

1. **Planning.** The lead listed the pinned tree with `git ls-tree -r --name-only` and split first-party code across three read-only specialist reviews:
   - **Security Sage**, the network and trust-boundary surface:
     - the n02 Kaillera/P2P client (`Source/n02/`);
     - rollback netcode integration (`rmgk_gekko`, `RollbackNetcode`, `Netplay`, `NetplaySave`, `LobbyIce`, `Kaillera`);
     - vendored GekkoNet packet handling;
     - `LobbyClient`, StreamViewer, `KailleraSessionManager` and `KailleraUIBridge`;
     - the update dialogs and AppImage updater;
     - the scripting Network and Netplay modules;
     - `docs/RMGR_SPEC.md`.
   - **Backend Betty**, core logic, persistence, plugins and concurrency:
     - the rest of `Source/RMG-Core/`;
     - `RMG-Input`, `RMG-Input-GCA`, `RMG-Audio` and `RMG-Audio-Capture`;
     - the scripting engine core;
     - KRec replay export (`Source/RMG/Utilities/KailleraExport/`);
     - `Source/RMG/Thread/`, `Callbacks.cpp` and `VidExt.cpp`.
   - **QA Quincy**, the Qt UI and lobby dialogs, the OSD, build, CI and packaging scripts, `Data/Scripts/`, and the test-coverage inventory.
2. **Specialist review.** All three specialists completed. They read the pinned commit with `git show`, `sed` and `grep`, edited nothing, built nothing and made no network requests. Together they returned 49 candidate findings plus file-coverage lists.
3. **Lead validation.** For most candidates, the lead re-read the primary cited code at the pinned commit and confirmed the defect. Some secondary locations, such as call-site lists, sanitization sites and per-frame Kaillera core ranges, were taken from the specialist's reading. The RMGR spec issue and the KRec record-stride issue rest on specialist reading. Where this matters, the issue's "Verification status" says so. No candidate was rejected outright; one candidate's severity was lowered from High to Medium because its trigger needs local file corruption. Three candidates were also reproduced with small local harnesses (see [Local checks](#local-checks-run-by-the-lead)).
4. **Deduplication.** 49 candidates became 47 issues:
   - The peer-left/guest-drop regression, reported by both Security and QA, was merged into one issue.
   - The port-swap layout validation and failure-path findings from Security and QA were merged into one issue.
   - The updater findings were split by root cause: unsigned download/execute and zip path traversal (`CoreUnzip`) are separate issues, and each references the other.
   - Each issue names the specialist candidate IDs it came from.
5. **Report validation.** A script parsed `findings.md`. It confirmed that all designations are unique, all 10 fields are present and in order, and every `path:line` reference points to an existing file and line range at the pinned commit. The final run after the QA corrections covered 48 issues and 233 references in 67 files.
6. **Independent QA and corrections.** QA passed the structure checks, re-ran two of the lead's harnesses with matching output, and reported three gaps. The lead re-checked each gap against the pinned source and accepted all three. See [Independent QA resolution](#independent-qa-resolution).

### Verification levels used in findings.md

- **Reproduced locally:** 3 issues: the n02 `k_message` send-buffer overwrite, the unclamped input deadzone (reproduced in both RMG-Input and RMG-Input-GCA), and the Kaillera chat `linkify` href mismatch.
- **Suspected:** 4 issues whose outcome depends on unobserved runtime, plugin or server behaviour: peer-supplied state blobs reaching the core loader, the export frame-size race, the KRec record stride, and the narrow-path audio capture. Several other issues are verified at the client-code level but state explicitly that their end-to-end trigger depends on lobby-server behaviour or thread timing.
- **Verified by code reading:** all remaining issues. Nothing in these issues was executed.

## Local checks run by the lead

The checks ran on Windows 11 with MSYS2 UCRT64 `g++ 15.1.0` and Qt 6.9.1. They used a temporary extraction of the pinned commit made with `git archive 0e5f629f ... | tar -x`, outside the repository. Harness sources, build logs and run logs are kept in `%TEMP%\rmgk-a5c5\checks\`. None of them were added to the repository.

| # | Check | Command (abridged) | Result |
| --- | --- | --- | --- |
| 1 | n02 `k_message::send_message` bounds | `g++ -O0 -fstack-protector-all kmsg_overflow.cpp k_socket.cpp -lws2_32`, then a second build against an **instrumented copy** of the pinned `k_message.h` with 16 guard bytes after `buf[0x1000]` (diff saved as `kmsg_instrumentation.diff`). Three queued bodies of 10, 2087 and 2000 bytes. No sockets are initialised and no traffic is sent. | Uninstrumented: exit 0, stack canary not tripped (the overwrite lands in frame padding). Instrumented: `GUARD_BYTE_OVERWRITTEN offset=0x1000..0x1003 sent_t=2 len=4096`, exit 0. **4-byte write past the buffer reproduced.** |
| 2 | `ScaleUsbStickAxis` deadzone math | `g++ -Istub deadzone.cpp`, using the pinned `Source/RMG-Input/UsbStickRange.hpp` and a stub `RMG-Core/Settings.hpp` | With range 83: deadzone -0.50 gives output 27 for idle input 0.00. Deadzone 1.00 or 1.50 gives 0 at full deflection. **Reproduced.** |
| 3 | Kaillera chat `linkify` escaping | `g++ linkify.cpp -lQt6Gui -lQt6Core` (the two statements of `KailleraServerBrowserDialog::linkify` copied verbatim), run with `QT_QPA_PLATFORM=offscreen` | `toHtmlEscaped("a'b\"c<d")` returns `a'b&quot;c&lt;d`. For the benign input `https://a.example/x'title='spoof`, the anchor is rendered with `href=[https://a.example/x]` while the text shows the full string. **Reproduced.** |
| 4 | AddressSanitizer availability | `clang++ -fsanitize=address asan_probe.cpp` | **Unavailable**: the MinGW clang ASan runtime (`libclang_rt.asan_dynamic_runtime_thunk.a`) is not installed, so no sanitizer runs were possible. |
| 5 | Report structure and line references | `python -I validate_report.py analysis/findings.md` (re-run after the QA corrections; log `report_validation.log`) | 48 issues, unique designations, fields complete and in order, 233 line references in 67 files all resolve at `0e5f629f`. Severity counts: High 1, Medium 19, Low 27, Info 1. |
| 6 | Test inventory | `git ls-tree -r --name-only 0e5f629f`, plus grep of CMake files and `.github/workflows/build.yml` for `enable_testing`, `add_test` and `ctest` | No first-party automated tests and no CI test step (see below). |
| 7 | GameCube adapter `scale_axis` deadzone math (after QA) | `git show 0e5f629f:Source/RMG-Input-GCA/main.cpp \| sed -n 499,514p > gca_scale_axis.inc`, then `g++ -std=c++20 gca_deadzone.cpp` (includes that file verbatim) and run with an illustrative peak of 80 | Deadzone -0.50 gives 26 for idle input and 29 for input 0.05. Deadzone 1.00 or 1.50 gives 0 at full deflection. Deadzone 0.09 behaves normally. **Reproduced**, matching QA's independent result. Logs: `gca_deadzone_build.log`, `gca_deadzone_run.log`. |

No network, dependency-advisory or CVE checks were run in this task, and no earlier network-dependent results were reused. Nothing contacted an external system.

## Test coverage assessment

- The repository contains **no first-party automated tests**. There are no test directories or test sources outside vendored code, and no `enable_testing`/`add_test` in the first-party CMake files.
- `.github/workflows/build.yml` only configures, builds, packages and publishes. It has no `ctest` step and no headless UI smoke test.
- `Data/Scripts/smash_test.js` is an in-emulator logging script, and `Source/Script/Start-LatencyTest.ps1` is a manual harness. Neither runs in CI.
- Vendored GekkoNet ships its own workflow files under `GekkoNet-main/.github/`, but this repository's CI does not run them.
- The highest-risk areas with no regression coverage are:
  - network parsers (n02 Kaillera/P2P, lobby envelopes, admit and keyframe blobs);
  - the rollback late-join and port-swap hand-off state machine changed by the evaluated commit;
  - file parsers (KRec, ROM cache, cheats, zip/7z);
  - the scripting engine's callback dispatch;
  - shared state across threads (OSD, Settings, Kaillera).

  `findings.md` has a dedicated issue that lists concrete first tests.

## Areas reviewed with no issues found

These areas were checked by the specialists, and the lead spot-checked some of them. Remaining uncertainty is noted for each.

- **n02 receive path** (`k_message::check_recv`): the length cap of 0x4E20, the cache index bounds and the source-address filter look correct. P2P message sizes are bounded at 255 and the ssrv queue is capped at 64. GAMEDATA and GAMCDATA lengths are bounded. *Uncertainty:* not fuzzed.
- **GekkoNet packet deserialization** (`net.cpp`, `compression.h`): body/type checks, the 64K input cap, `input_count × size` checked against the payload, and the RLE trailing-byte handling were all bounded. *Uncertainty:* vendored; only the integration boundary was reviewed.
- **LobbyClient blobs**: the keyframe and admit-blob chunk and byte caps, exact-size inflate and prematch fragment caps are bounded. **LobbyIce**: per-channel packet and byte caps are in place. **StreamViewer**: a 40 MiB frame cap and per-stream token are in place. *Uncertainty:* the lobby server's validation is not in this repository.
- **NetplaySave**: reads are bounded and writes use a temp file and rename. **SaveState** rollback save uses a temp file and rename.
- **GameOptions** netplay (de)serialization and `check_limits`, **StageList** decoding and ROM file-table/vpk0 parsing, and **Cheats** option combination: all bounded.
- **KailleraPifSyncCallback** (`Emulation.cpp`): it validates channel lengths, resets per-session caches, and clears `s_SyncedThisFrame` once per frame. The specialists found no defect in the one-sync-per-frame logic. *Uncertainty:* not executed (Windows-only Kaillera).
- **Port-swap locking (evaluated commit)**: admit-layout state is guarded by `g_GekkoAdmitMutex`, pending drops by `g_GekkoDisconnectMutex`, and seat-peer state is touched only on the emulation thread. No data race was found in the new code. The logic and validation problems found are reported in `findings.md`.
- **Scripting Netplay module**: it exposes read-only getters only. (This says nothing about the scripting engine overall, which has no sandbox and is reported as an issue after QA.)
- **Data/Scripts/tsh_integration.js**: its network use is limited to a configured local scoreboard server.

## Independent QA resolution

QA passed these checks:
- AC-001 to AC-007 and AC-009 to AC-013.
- CHANGE-001 to CHANGE-003 and CHANGE-005 to CHANGE-007.
- Re-runs of the n02 guard-byte harness and the RMG-Input deadzone harness, both with identical output.

QA failed AC-008 and CHANGE-004 and raised three findings. The lead re-checked each against the pinned commit, and all three are **corrected** in `findings.md`:

1. **Scripting runs without a sandbox (QA severity P2): accepted, added as a new Medium issue.**
   - `Source/RMG-Scripting/ScriptEngine.cpp:83-105` registers the QuickJS `std` and `os` modules and assigns them to `globalThis`.
   - The pinned `quickjs-libc.c` registers `open`, `popen`, `exit`, `loadFile`, `evalScript`, `setenv` and more with no platform guard, plus `os.exec` on non-Windows builds.
   - `API.md:295-304` documents the globals as a feature, so the report treats this as a trust-model and capability gap, not a hidden bug.
   - The scripting `fetch` issue now says its curl-protocol fix is only partial containment. The scripting time-limit issue now notes that native blocking calls cannot be interrupted.
   - The earlier "Areas reviewed with no issues found" did not claim the scripting sandbox was sound, so it needed no retraction.
2. **The GameCube adapter plugin has the same deadzone defect (P3): accepted, merged into the existing unclamped-deadzone issue.** That issue now cites `Source/RMG-Input-GCA/main.cpp:468`, `:499-514` and `:786-791`. The lead reproduced it independently (local check 7).
3. **Port-swap abort after release (P3): accepted, the existing port-swap layout/failure-path issue is extended.**
   - The issue now covers the Player `go_timeout` abort (`RollbackLobbyDialog.cpp:11045-11048`) and the fact that an abort from any sender is applied (`:10693-10696`).
   - It also covers the window in which released PCs keep hand-off state until the new session reaches frame 1 (`:10957-10964`), and the reseat branch of `abortLateJoin`, which skips the cancel and shows a false "Couldn't swap" (`:11181-11206`).
   - Remediation and proposed validation were extended to match. This is verified by code reading only.

Nothing was dismissed and nothing is unresolved from QA. QA's own limits still apply: it spot-checked about 10 of the original 47 issues against the source and did not re-run the linkify harness.

## Coverage gaps

This analysis is **not complete**. The following were skipped, only partly reviewed, or not possible:

**No skipped or refused assignments.** All three specialist assignments completed. No provider refusals occurred and no work was reassigned.

**Large files reviewed only by targeted reading or search:**
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp` (~487 KB): the full diff of the evaluated commit, plus selected ranges around the hand-off, port-swap, peer-left, chat and roster code. Everything else was grep only.
- `Source/RMG/UserInterface/MainWindow.cpp` (~278 KB): grep for threading, OSD, update and URL calls, plus small ranges.
- `Source/RMG-Core/rmgk_gekko.cpp` (~273 KB): the commit diff hunks and the port-swap, drop and join-state ranges. Pacing, lag metering and save/load internals were not reviewed.
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp` (~200 KB): selected ranges (connect, TURN, admit/keyframe blobs, reseat, send paths). The social, chat, UDP-anchor and ping paths were not reviewed.
- `Source/RMG-Core/Settings.cpp`: only the config helpers. The large settings table was not reviewed.
- `Source/RMG-Core/GameOptions.cpp`: limits and the deserializer only. Pack and JSON parsing beyond that was not reviewed.
- `Source/RMG-Core/Emulation.cpp`, `Kaillera.cpp`, `Plugins.cpp`, `Cheats.cpp`, `n02_client.cpp`, `p2p_core.cpp`, `kaillera_core.cpp` and GekkoNet `backend.cpp`: partial ranges only.

**Not reviewed, or grep only:**
- **UI:**
  - Main window and lobby panels: `MainWindowChrome.cpp`, `MainWindowStreamViewer.cpp`, `GameSettingsDialog.cpp`, `StageListDialog.cpp`, `LobbyBrowsePanels.cpp`, `LobbyWidgets.cpp`, `LobbyPanelLayout.cpp`, `LobbyChallengeTray.cpp`, `LobbyPrivateChats.cpp`, `LobbyRoomWindow.cpp`, `LobbyWatchTracker.cpp`, `LobbyTheme.cpp`. A cross-file grep for rich-text sinks was the only coverage.
  - Settings, input and cheats: `SettingsDialog.cpp`, `UnifiedInputDialog.cpp`, the Cheats dialogs, `ScriptingConsoleDialog.cpp` (beyond the callback setup).
  - Kaillera dialogs: `KailleraNetplayDialog.cpp`, `KailleraP2PDialog.cpp`, `KailleraPlaybackDialog.cpp`, `KailleraWaitingGamesDialog.cpp`, `PlaybackTimeline.cpp`.
  - Render widgets and ROM library: OGL, VK and Dummy widgets, `RomLibrary.cpp`.
  - No dangling-pointer or teardown review was done for these files.
- **Core and plugins:**
  - Input: `Source/RMG-Input-GCA/` (main and UI). After QA, only the deadzone loading and axis-scaling path was reviewed; adapter I/O, threading and the UI were not. Also the RMG-Input UI widgets and `InputProfileDB.cpp`.
  - Core helpers: `RomSettings.cpp`, `Directories.cpp`, `Library.cpp`, `Screenshot.cpp`, `Volume.cpp`, `SpeedLimiter`, `SpeedFactor`, `PreciseWait`, `ReportSchedule`, `LobbyButtonHints.cpp`, `Core.cpp`, the `m64p/` wrappers.
  - Scripting and export: `InputModule.cpp`, `VidExtProxy.cpp`, `FfmpegEncoder.cpp`, `ChatOverlay.cpp`.
  - App entry and saves: `EmulationThread.cpp`, most of `Source/RMG/main.cpp`, most of `SaveState.cpp`.
- **n02 support files:** `errr.cpp`, `stats.cpp`, `nSettings`, `nThread`, `dlist.h`, `slist.h`, `odlist.h`, `kailleraclient.h`, `p2p_appcode.h`.
- **Network UI:** `StreamViewerClient.cpp` (grep only), `KailleraSessionManager.cpp` (grep only), `RollbackNetcode.cpp` (function index only).
- **Data and scripts:**
  - `Data/GameOptions/` (JSON, asm, py), `Data/InputProfileDB.json`, the remaining `Data/Scripts/` examples, `Data/Cheats/` content.
  - `Package/ArchLinux/PKGBUILD`, `Package/Fedora/RMG.spec`, the desktop and metainfo files.
  - `Source/Script/GenerateCheatFiles.sh`, `GenerateInputProfileDbEntry.sh`, `UpdateCopyrightYear.sh`, `UpdateMupenHeaders.sh`, `Start-LatencyTest.ps1`.
  - The `Source/RMG/CMakeLists.txt` and `Source/RMG-Core/CMakeLists.txt` details, and `Source/RMG-Scripting/API.md`.
- **Prebuilt binaries:** `lib/libGGPO.a` and the companion header `include/ggponet.h`.

**Vendored third-party code (integration boundaries only):**
- **GekkoNet** (`GekkoNet-main/`): only `net.cpp`, `net.h`, `compression.h`, `player.cpp`, and parts of `backend.cpp` and `input.cpp` were reviewed. Not reviewed: `game_session.cpp`, `spectator_session.cpp`, `stress_session.cpp`, `sync.cpp`, `storage.cpp`, `event.cpp`, `gekkonet.cpp`.
- **`Source/3rdParty/`**: mupen64plus-core and its plugins, GLideN64, parallel-RDP/RSP, angrylion, QuickJS, libjuice, SDL_net, lzma, minizip and imgui. These were read only where first-party code calls into them. The mupen64plus-core savestate and rollback loader, which one suspected issue depends on, was **not reviewed**.

**Checks not performed:**
- No full project build. The CMake build of the whole tree (Qt, SDL3 and the plugins) was not attempted in this task.
- No AddressSanitizer or ThreadSanitizer runs (ASan runtime unavailable locally, and TSan needs a Linux build). No fuzzing. All concurrency findings therefore rest on code reading.
- No runtime execution of the emulator, the lobby or the Kaillera/n02 client. **Kaillera and n02 netplay are Windows-only** and need a server, so they were not exercised.
- The **lobby server source is not in this repository**. Server-side authorization, message ordering and sanitization were not verified. This affects the port-swap, peer-left, admit-step and rich-text issues.
- No `7z` tool was available, so the solid-archive offset issue was not reproduced with a fixture.
- `shellcheck`, `actionlint` and `zizmor` were not installed. The script and workflow issues rest on code reading. The destructive `BundleDependencies.sh` path was deliberately not executed.
- No network, dependency-advisory or CVE scans. No external systems were contacted, and no updater, packaging script or CI workflow was run.

## Repository state

- Agents changed no source files and did not stage, commit, switch, reset or otherwise mutate Git. The worktree HEAD stayed at `0e5f629ff8b432157b9dc954ea7ea640ae6e22a7`.
- This run's only outputs are `analysis/README.md` and `analysis/findings.md`. No earlier analysis directory existed in this checkout, so none was modified. Temporary harnesses and logs are outside the repository.
- The host is responsible for committing these reports and publishing them to the analysis branch.
