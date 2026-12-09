# RMG-K repository analysis: findings

Evaluated source commit: `0e5f629ff8b432157b9dc954ea7ea640ae6e22a7` ("Let the host swap ports in a running rollback match").
All file paths are relative to the repository root. All line numbers resolve against that commit (`git show 0e5f629f:<path>`).

Run overview, coverage gaps and the list of local checks: [README.md](README.md).

How to read "Verification status":

- **Reproduced locally**: the lead compiled and ran a small harness against the pinned source in a temporary extraction (see README, "Local checks").
- **Verified by code reading**: the lead re-read the cited lines at the pinned commit and confirmed the defect. Nothing was executed.
- **Suspected**: the code path is confirmed, but the outcome depends on runtime behaviour, plugin or server behaviour, or timing that was not observed.

N01 to N47 are ordered by severity (High, then Medium, then Low, then Info). N48 (Medium) was added after independent QA and is appended at the end, so the earlier designations stay stable. Each section names the specialist or QA candidate it came from.

---

## Issue Designation: N01

Summary: The rollback lobby control channel defaults to plaintext WebSocket (`ws://`). It carries room, admin and TURN passwords and ICE credentials, and it also carries the server-authoritative match commands (port swap, late join, game-state blobs). The client applies those commands without any end-to-end authentication.

Severity: High

Confidence: High

Source locations:
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyConnectDialog.cpp:32-36`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:776`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:803`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:1214-1215`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:4456-4460`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:4548-4549`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:4562-4563`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:2970-2981`

Trigger: A user connects to the default lobby from any network where someone else can observe or modify traffic (shared Wi-Fi, a hostile router, an ISP).

Evidence:
- The default URLs are plaintext: `constexpr const char* kDefaultLobbyUrl = "ws://64.177.116.159:8080/ws";` (test lobby) and `"ws://216.128.157.98:8080/ws"` (production).
- `m_ws->open(url)` opens the connection with no requirement for `wss`.
- The same channel carries the admin, room-create and room-join passwords (`d["password"] = password`), TURN credentials (`server.password = object.value("password")...`) and ICE SDP.
- It also delivers MATCH_RESEAT_BEGIN, MATCH_ADMIT_* and spectator keyframes. The client acts on these without any signature or MAC.

Impact:
- An on-path observer can read admin, room and TURN credentials.
- An active attacker can impersonate the lobby: forge port swaps and drops, inject game state or settings manifests, and rewrite ICE candidates to redirect peer traffic.
- This amplifies N08, N09 and N10.

Remediation:
- Make `wss://` with certificate validation the default, and refuse `ws://` except through an explicit developer override (for example, localhost only).
- Never send admin or room passwords over unencrypted transports.
- Consider pinning the lobby certificate or public key.

Verification status: Verified by code reading (default URLs, `open()` call and payload fields). Interception was not tested. Source candidate: SEC-01.

Proposed validation:
- Point the client at a local test lobby and capture loopback traffic to confirm the password fields travel in cleartext.
- After the fix, assert that `ws://` URLs are refused unless the override is set.

---

## Issue Designation: N02

Summary: The ROM header/settings cache reader trusts length and count fields from the cache file. It reads them straight into fixed stack buffers with no bound checks. The writer truncates the file in place and can also over-read its stack buffers.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG-Core/CachedRomHeaderAndSettings.cpp:153-160` (fixed buffers)
- `Source/RMG-Core/CachedRomHeaderAndSettings.cpp:178-182` (count and reserve)
- `Source/RMG-Core/CachedRomHeaderAndSettings.cpp:187-253` (read loop: 200-201, 216-221, 230-233)
- `Source/RMG-Core/CachedRomHeaderAndSettings.cpp:278` (in-place truncation)
- `Source/RMG-Core/CachedRomHeaderAndSettings.cpp:308-350` (writer)

Trigger:
- `CoreReadRomHeaderAndSettingsCache` runs at startup on a cache file whose length or count fields are corrupt. Causes include a disk error, a bit flip, a foreign or older file with the same magic, or a local process writing the file.
- On the writer side, a cached path longer than `CORE_DIR_MAX_LEN` wide characters, or a GoodName or header name longer than its buffer.

Evidence:
- `FREAD(size); FREAD_STR(fileNameBuf, size);` copies `size` bytes into `wchar_t fileNameBuf[CORE_DIR_MAX_LEN]` with no check. The same pattern fills `headerNameBuf`, `gameIDBuf`, `regionBuf`, `goodNameBuf` and `md5Buf`.
- `std::string(headerNameBuf)` over-reads when the field fills the whole buffer without a NUL.
- `l_CacheEntries.reserve(size)` uses the unvalidated 32-bit entry count. A huge value throws `std::length_error` or `std::bad_alloc` during startup.
- `while (!inputStream.eof())` pushes one extra garbage entry after the last record.
- The writer sets `size = cacheEntry.fileName.wstring().size() * sizeof(wchar_t)` and `size = Name.size()`, then copies `size` bytes from the fixed-size buffer. That can over-read stack memory into the file.
- The writer opens the real file with truncation (line 278) rather than writing a temp file and renaming it. `Source/RMG-Core/SaveState.cpp:136-176` already uses the temp-and-rename pattern.

Impact:
- Stack memory corruption or a crash at startup.
- A crash loop that persists until the user deletes the cache file by hand.
- Stack bytes leaked into the cache file.

Remediation:
- Bound every length against its destination (or read into a capped `std::string`) and cap the entry count.
- Check stream state after each read and discard the whole cache on any error.
- Write to a temp file, then rename it atomically, and add a format version or checksum.

Verification status: Verified by code reading. Not executed. Source candidate: CORE-03. The lead added the `reserve()` and count evidence.

Proposed validation: Fuzz `CoreReadRomHeaderAndSettingsCache` with mutated cache files (oversized lengths, huge counts, truncation) in a sanitizer build on Linux.

---

## Issue Designation: N03

Summary: The self-updater downloads release assets and runs them with no signature or checksum check. It does not restrict the download URL, and it builds a Windows batch script from unescaped asset names. The script's failure check can never trigger.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG/UserInterface/MainWindow.cpp:3356`
- `Source/RMG/UserInterface/Dialog/Update/UpdateDialog.cpp:78-102`
- `Source/RMG/UserInterface/Dialog/Update/DownloadUpdateDialog.cpp:34-35`
- `Source/RMG/UserInterface/Dialog/Update/DownloadUpdateDialog.cpp:87`
- `Source/RMG/UserInterface/Dialog/Update/DownloadUpdateDialog.cpp:103-131`
- `Source/RMG/UserInterface/Dialog/Update/InstallUpdateDialog.cpp:62-81`
- `Source/RMG/UserInterface/Dialog/Update/InstallUpdateDialog.cpp:114-131`

Trigger: The user accepts an update. The trust boundary is the GitHub release JSON and the asset bytes.

Evidence:
- `name` and `browser_download_url` come straight from the JSON. The URL's scheme and host are not checked, and redirects follow `NoLessSafeRedirectPolicy`.
- `temporaryDir.filePath(this->filename)` uses the unvalidated asset name.
- The bytes are written and then run without verification, in one of three ways: the `/SILENT` installer, `xcopy` over the install directory, or `std::rename` over `$APPIMAGE` followed by `startDetached`.
- `fullFilePath` (which contains the asset name) is concatenated into `update.bat` lines inside quotes with no escaping.
- `IF NOT ERRORLEVEL 0 (` is never true for non-negative exit codes, so the "failed to update" notice never appears.

Impact:
- Anyone who compromises the release account, a CI token (see N44) or the asset hosting can run code on every client that updates.
- A crafted asset name could break out of the batch quoting.
- Failed updates are silent.

Remediation:
- Publish signed checksums (minisign, or Authenticode for the Windows installer) and verify them before writing or running anything.
- Accept only `https` URLs on GitHub hosts.
- Validate the asset name against a strict pattern such as `^RMG-K-[A-Za-z0-9._-]+\.(exe|zip|AppImage)$`.
- Replace the error check with `IF ERRORLEVEL 1`.

Verification status: Verified by code reading. No update was performed. Source candidate: SEC-02. Zip extraction path safety is split out into N04.

Proposed validation:
- Serve a mock release JSON from a local server with a non-GitHub URL, and then with a tampered asset. Confirm both are refused.
- Run the generated batch script with a failing step and confirm the notice appears.

---

## Issue Designation: N04

Summary: `CoreUnzip`, which the Windows portable updater uses, writes zip entries to `path + "/" + entryName` without rejecting `..` or absolute paths (zip-slip). The sibling 7z extractor does check entry paths.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG-Core/Archive.cpp:533-536`
- `Source/RMG-Core/Archive.cpp:538-552`
- `Source/RMG-Core/Archive.cpp:564`
- Unused safe-path helper: `Source/RMG-Core/Archive.cpp:133-149`
- Caller: `Source/RMG/UserInterface/Dialog/Update/InstallUpdateDialog.cpp:102`

Trigger: The updater extracts an archive whose entry names contain `../` or are absolute or drive-rooted.

Evidence:
- The target path is built as `targetPath = path; targetPath += "/"; targetPath += fileName;`, followed by `create_directories(targetPath.parent_path())` and `outputStream.open(targetPath, std::ios::trunc ...)`.
- `is_safe_archive_path()` exists but is used only by `CoreExtract7zip`.
- `fileNamePath = fileName;` at line 533 is not wrapped in try/catch, unlike the other narrow-to-path conversions in the file.

Impact: A malicious or corrupted update archive can create or overwrite files outside the extraction directory with the user's privileges. Combined with N03, this lets a single tampered asset write anywhere the user can write.

Remediation:
- Reject entries that fail `is_safe_archive_path`.
- Build the target as `path / relative` and confirm that its `weakly_canonical` form stays under `path`.
- Catch path-conversion exceptions.
- Also close `zipFile` on the early `unzGetGlobalInfo` failure.

Verification status: Verified by code reading. No malicious archive was built (defensive scope). Source candidates: CORE-02, plus the zip part of SEC-02 (merged).

Proposed validation: Unit-test `CoreUnzip` in a temporary directory with benign entries named `../x.txt` and `/abs.txt`. Assert that nothing is written outside the directory and that the entries are rejected.

---

## Issue Designation: N05

Summary: Kaillera connection and recording state (`k_message` out_cache, KAILLERAC, the global RecordingBuffer, s_GameActive) is modified from the Qt UI thread (Drop, Leave, chat) while the emulation thread runs `kaillera_modify_play_values` on the same objects. Nothing synchronizes the two threads.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG/UserInterface/Dialog/Kaillera/KailleraServerBrowserDialog.cpp:2683-2690`
- `Source/n02/kcore/k_message.h:52-76`
- `Source/n02/kcore/kaillera_core.cpp:707-720`
- `Source/n02/kcore/kaillera_core.cpp:895-960`
- `Source/n02/n02_client.cpp:584-596`
- `Source/n02/n02_client.cpp:1313-1340`
- `Source/RMG/UserInterface/KailleraUIBridge.cpp:48-52`
- `Source/RMG-Core/Kaillera.cpp:28-31`

Trigger: During a running Kaillera game, the user clicks Drop or sends in-game chat, or `kaillera_core_cleanup` runs, while the emulation thread is inside the per-frame modify-play-values call.

Evidence:
- `onDropGame()` calls `kaillera_game_drop()` directly on the UI thread.
- That path calls `send_instruction`, which mutates `out_cache`, frees bodies and increments `last_sent_instruction`. It then appends to the global RecordingBuffer through the drop callback.
- The emulation thread sends on, receives on and records through the same objects.
- `kaillera_step_active` is a plain flag, and cleanup does not wait for an in-flight per-frame call.

Impact: Heap corruption or double free in `out_cache`, use-after-free during cleanup, corrupted `.krec` output, and crashes.

Remediation:
- Serialize all `k_message` and KAILLERAC access behind one mutex, or post UI actions to the thread that owns the connection.
- Make the shared flags atomic.
- Have cleanup wait for the per-frame call to exit.

Verification status: Verified by code reading (the concurrent call paths exist). The lead re-read `onDropGame`, `k_message::send`/`send_instruction` and the RecordingBuffer. The `kaillera_core.cpp` per-frame and cleanup ranges rest on the specialist's reading. Not reproduced: the Kaillera path runs only on Windows against a server, and this run did neither. Source candidate: SEC-04.

Proposed validation: Build n02 with ThreadSanitizer and a stub UDP server on loopback. Trigger `kaillera_game_drop` and chat sends while a loop calls `kaillera_modify_play_values`.

---

## Issue Designation: N06

Summary: The static socket registry in `k_socket` (`list`, `sockets` fd_set, `ndfs`) is changed by socket construction and destruction on `std::async` server-ping workers while other threads iterate it in `check_sockets`. It has no lock.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/n02/common/k_socket.cpp:13-28`
- `Source/n02/common/k_socket.cpp:30-61`
- `Source/n02/common/k_socket.cpp:173-194`
- `Source/n02/kcore/kaillera_core.cpp:969-991`
- `Source/RMG/UserInterface/Dialog/Kaillera/KailleraNetplayDialog.cpp:2260-2262`

Trigger: The server-list ping (`kaillera_ping_server` on a `std::async` thread) runs while a Kaillera connection or game is active.

Evidence:
- `k_socket psk;` runs the constructor, which calls `list.add(this)` and later `FD_SET`. The destructor removes the socket and rescans `ndfs`.
- `check_sockets` walks `list` and copies `sockets`.
- These are process-wide statics with no mutex.

Impact: A corrupted slist or fd_set, missed `has_data` flags that stall the protocol, and out-of-bounds list access or crashes.

Remediation: Guard the registry with a mutex, or give each socket its own `select`/poll and remove the global registry. Run pings on the network thread.

Verification status: Verified by code reading. Not reproduced. Source candidate: SEC-05.

Proposed validation: A TSan test that pings repeatedly on worker threads while another thread polls `check_sockets`.

---

## Issue Designation: N07

Summary: The scripting `fetch`/`fetchAsync` API places no restriction on URL scheme, response size or number of concurrent requests. Each `fetchAsync` call starts a detached thread whose error path calls an output callback that captures the scripting console dialog's `this`. Scripts are not sandboxed at all (see N48), so fixing this issue only removes one way to reach local files and does not make scripts safe to run.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG-Scripting/NetworkModule.cpp:24-28`
- `Source/RMG-Scripting/NetworkModule.cpp:101-146`
- `Source/RMG-Scripting/NetworkModule.cpp:188-204`
- `Source/RMG/UserInterface/Dialog/ScriptingConsoleDialog.cpp:132-137`
- `Source/RMG/UserInterface/Dialog/ScriptingConsoleDialog.cpp:173-177`

Trigger:
- A script (for example, a shared community script) calls `fetch` with a `file://` or other non-HTTP URL, fetches a very large response, or calls `fetchAsync` every frame.
- Separately, the console dialog is destroyed while a `fetchAsync` call that will fail is still in flight.

Evidence:
- `CURLOPT_PROTOCOLS` and `CURLOPT_REDIR_PROTOCOLS` are never set, and `FOLLOWLOCATION` is on.
- `CurlWriteCallback` appends without any limit.
- `std::thread([...]{...}).detach()` runs once per call, with no cap.
- `cb` is a copy of the engine's output callback. That lambda calls `QMetaObject::invokeMethod(this, ...)` on the dialog, and `~ScriptingConsoleDialog` only resets the manager's stored callback, not copies already held by threads.

Impact:
- A script can read local files through `file://` and post them to a remote host. This is not the only route: the QuickJS `std` and `os` globals (N48) give scripts direct file and process access anyway.
- Memory and thread exhaustion.
- A possible use-after-free of the dialog during shutdown.

Remediation:
- Restrict to `http`/`https` with `CURLOPT_PROTOCOLS_STR` and `CURLOPT_REDIR_PROTOCOLS_STR`. This only partly contains a script; N48 describes the broader capability fix.
- Cap the body size and the number of in-flight requests.
- Deliver results through a `QPointer` or a weak, guarded sink, and join or cancel outstanding requests when the engine shuts down.

Verification status: Verified by code reading for the missing scheme, size and thread limits. The use-after-free is suspected (timing-dependent, not reproduced). Source candidate: SEC-06.

Proposed validation:
- A script calling `fetch("file:///...")` on a test file must fail after the fix.
- Close the console during a slow local `fetchAsync` that fails, in a sanitizer build.

---

## Issue Designation: N08

Summary: Late-join state blobs and spectator keyframes received from peers through the lobby are decompressed (with size bounds) and passed straight into the emulator core's rollback state loader. Nothing authenticates the data or validates its structure first.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10766-10793`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:2900-2958`
- `Source/RMG-Core/rmgk_gekko.cpp:4228-4275`
- `Source/RMG-Core/RollbackNetcode.cpp:141-160`

Trigger: A malicious match host admitting a late joiner, a malicious broadcaster, or an on-path attacker (see N01) supplies a crafted state blob.

Evidence:
- Chunk counts and sizes are capped (`MAX_RECEIVED_CHUNK_COUNT`, `MAX_KEYFRAME_RAW_BYTES`), and the client checks that the blob came from the host.
- The bytes then flow `provide_join_state(...)` → `CoreRollbackLoadGameState`. There is no hash or signature tying them to the match, and no structural check in first-party code.

Impact:
- At minimum, a remote peer can force arbitrary emulated game state.
- If the vendored core's state loader mishandles hostile input (not reviewed), this could corrupt memory in the client process.

Remediation:
- Validate the state's structure (header, version, section lengths) before loading.
- Exchange a state digest over an authenticated path and compare it before loading.
- Fuzz the core's rollback load path.

Verification status: Suspected. The first-party data flow is verified by code reading. The robustness of the mupen64plus-core loader was not reviewed. Source candidate: SEC-03.

Proposed validation: Fuzz `CoreRollbackLoadGameState` with mutated valid states in a sanitizer build.

---

## Issue Designation: N09

Summary: Since 0e5f629f, an in-match MATCH_PEER_LEFT for a local guest user drops every seat on that guest's PC, including the PC owner who is still playing. The drop is now routed by PC identity (`peerId`) rather than by the departed user's slot.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:7673-7688`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10392-10399`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:5853`
- `Source/RMG-Core/rmgk_gekko.hpp:185-191`
- `Source/RMG-Core/rmgk_gekko.cpp:3586-3597`
- `Source/RMG-Core/rmgk_gekko.cpp:5805-5820`

Trigger: In a running rollback match, PC X seats its owner plus a local guest. The host kicks the guest (allowed: `canKick = iAmHost && !slotIsSelf`), or the guest otherwise leaves, and the server sends MATCH_PEER_LEFT for the guest's userId.

Evidence:
- `setMatchRoster` stores `MatchSeat{ peer.peerId, peer.slot }` per user. For a guest, `peerId` is the owning PC.
- `onMatchPeerLeft` then runs `if (departedPeer != 0 && departedPeer != selfId) rmgk_gekko::request_disconnect_peer(departedPeer); else if (slot > 0) request_disconnect_player(slot);`.
- `request_disconnect_peer` drops "every seat played on the remote PC" and excludes that PC from later sessions.

Impact:
- Every client receives the notice, so all of them give the remaining player on PC X idle input for the rest of the match.
- PC X is also left out of later late-join or port-swap sessions.

Remediation: Use the PC-wide drop only when the departed user is the PC owner (`userId == peerId`) or when no roster entry for that `peerId` remains. Otherwise call `request_disconnect_player(rosterIt->slot)`.

Verification status: Verified by code reading on the client side. Whether the lobby server sends MATCH_PEER_LEFT for a guest while the owner stays is not in this repository, so the end-to-end trigger is suspected. Source candidates: UI-01 and SEC-08 (merged).

Proposed validation: A unit test of `onMatchPeerLeft` routing with a stubbed `rmgk_gekko`, covering guest vs owner departure. Also a 3-PC local lobby test that kicks a guest and inspects the GekkoNet log for `disconnect_peer_seats`.

---

## Issue Designation: N10

Summary: In late-join and port-swap hand-offs, the client does not check who sent the `cut`, `go`, `cut_ready` and `abort` steps. A MATCH_ADMIT_SIGNAL from any match participant is treated as if it came from the host. The blob path, by contrast, does check the sender.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10682-10750`
- `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:2895-2906`
- Sender check on the blob path, for comparison: `Source/RMG/UserInterface/Dialog/Lobby/LobbyClient.cpp:2916-2919`

Trigger: During a hand-off (MATCH_ADMIT_BEGIN or MATCH_RESEAT_BEGIN), a non-host participant running a modified or buggy client sends `cut` with an arbitrary frame, `go`, `cut_ready` or `abort`.

Evidence:
- The Player branch acts on `step == "cut" && frame > 0` (`arm_admit_cut(frame, false)`) and on `step == "go"` (`release_admit_cut` plus the roster update) without comparing `fromUserId` with `m_lateJoin.hostId`.
- The Host branch removes any sender from `awaitingCut`.
- `abort` from any sender aborts the hand-off.
- The blob path rejects senders other than `m_admitJoinHostId`.

Impact:
- One peer can stop the others at a wrong frame, release them into a new session early, or apply a port-swap layout early.
- Peers end up in different sessions, which causes a desync or stall.
- Whether the server enforces sender identity is not visible in this repository.

Remediation:
- Accept `cut` and `go` only from `m_lateJoin.hostId`, and `cut_ready` only from members of `awaitingCut`.
- Bound the cut frame relative to `rmgk_gekko::current_frame()`.

Verification status: Verified by code reading on the client. Server-side enforcement is unknown, so exploitability is suspected. Source candidate: UI-02.

Proposed validation: A unit test that feeds `onMatchAdmitStep` a `go` from a non-host `fromUserId` and asserts that `release_admit_cut` is not called.

---

## Issue Designation: N11

Summary: The on-screen-display message queue (`std::deque`) and the input-prompt state are modified on the Qt UI thread and iterated or erased on the emulation (render) thread with no lock. The same file protects other overlay state with mutexes.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG/OnScreenDisplay.cpp:73`
- `Source/RMG/OnScreenDisplay.cpp:115-116`
- `Source/RMG/OnScreenDisplay.cpp:170-215`
- `Source/RMG/OnScreenDisplay.cpp:1067`
- `Source/RMG/OnScreenDisplay.cpp:1166-1190`
- `Source/RMG/OnScreenDisplay.cpp:1194-1224`
- `Source/RMG/OnScreenDisplay.cpp:1252-1304`
- `Source/RMG/OnScreenDisplay.cpp:1441`
- `Source/RMG/VidExt.cpp:1046-1047`
- `Source/RMG/UserInterface/MainWindow.cpp:2473`
- `Source/RMG/UserInterface/MainWindow.cpp:5616-5671`
- `Source/RMG/UserInterface/MainWindow.cpp:5923`

Trigger: A chat line, drop notice or save-state message is posted from a MainWindow slot (UI thread) while the graphics plugin's `GL_SwapBuffers` → `OnScreenDisplayRender` runs on the emulation thread. Chat during a netplay match is the common case.

Evidence:
- `static std::deque<OnScreenDisplayMessageEntry> l_MessageQueue;` has no guard.
- `OnScreenDisplaySetMessage` and `OnScreenDisplaySetKailleraChatMessage*` call `push_back` and `erase`.
- The render path calls `pop_front` and `erase` (170-215) and loops over the queue (1441).
- Only `l_KailleraOverlayMutex` and `l_LiveReplayStatusMutex` exist, and neither covers this queue or `l_InputPrompt`.

Impact: A data race (undefined behaviour). Deque iterators and blocks can be invalidated mid-iteration, which can crash or corrupt the heap during play.

Remediation: Protect the queue and prompt state with a mutex, or have the UI thread post into a locked inbox that the render thread drains at the start of each frame.

Verification status: Verified by code reading (unsynchronized access from both threads). Not reproduced. The call from `Source/RMG/VidExt.cpp:1047` inside the swap callback places the render side on the plugin's (emulation) thread. Source candidate: UI-03.

Proposed validation: A TSan build on Linux, sending chat messages rapidly during emulation, or calling `OnScreenDisplaySetMessage` from a 1 ms QTimer.

---

## Issue Designation: N12

Summary: `CoreRead7zipFile` ignores the `offset` returned by `SzArEx_Extract`. For any file that is not first in its solid block, it returns bytes from the start of the block instead of the file's own data.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG-Core/Archive.cpp:404-427` (bug at 427)
- Correct use, for comparison: `Source/RMG-Core/Archive.cpp:771-772`

Trigger: Open a ROM or 64DD disk from a solid `.7z` archive where the ROM is not the first file in its solid block (for example, a readme followed by the ROM, or several ROMs in one archive).

Evidence:
- Line 427: `outBuffer.insert(outBuffer.begin(), readBuffer, readBuffer + outSizeProcessed);`
- The same file's `CoreExtract7zip` writes `readBuffer + offset` (line 771), which is the documented LZMA SDK contract.

Impact: The ROM image is wrong. The game fails to boot or gets a wrong MD5, which also breaks ROM-browser metadata and netplay ROM matching for such archives. The read stays inside the block, so memory is not corrupted.

Remediation: Use `readBuffer + offset` at line 427, and add a regression test with a solid multi-file archive.

Verification status: Verified by code reading (compared with the correct sibling function and the LZMA SDK contract). Not reproduced: no `7z` tool was available locally to build a fixture. Source candidate: CORE-01.

Proposed validation: Build a solid archive (`7z a -ms=on`) containing a small text file followed by a `.z64`, load it through `CoreReadArchiveFile`, and compare the MD5 with the original ROM.

---

## Issue Designation: N13

Summary: Script callbacks can register new callbacks while the engine is iterating the same containers. A JS callback that calls `emu.on_frame`, `emu.on_pc` or `emu.on_input` reallocates the vector or rehashes the map it is iterating.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG-Scripting/ScriptEngine.cpp:150-165`
- `Source/RMG-Scripting/ScriptEngine.cpp:175-179`
- `Source/RMG-Scripting/ScriptEngine.cpp:228-230`
- `Source/RMG-Scripting/ScriptEngine.cpp:240-247`
- `Source/RMG-Scripting/EventModule.cpp:175`
- `Source/RMG-Scripting/EventModule.cpp:201`
- `Source/RMG-Scripting/EventModule.cpp:238`

Trigger: A script registers a callback from inside a callback, for example `emu.on_frame(() => emu.on_frame(f))`.

Evidence:
- `for (JSValue fn : m_frameCallbackRefs) { CallWithTimeLimit(...) }` runs while the callee can reach `RegisterJSFrameCallback` → `m_frameCallbackRefs.push_back(fn)`.
- The comment at lines 152-153 assumes registration happens only during `LoadScript`, but the JS API allows it at any time.

Impact: Heap use-after-free or a crash on the emulation thread (or on the UI thread for `on_input`), triggered by an ordinary script.

Remediation: Iterate over a snapshot of the callback list (holding references with `JS_DupValue`), or queue registrations made during dispatch and merge them afterwards.

Verification status: Verified by code reading. Not reproduced. Source candidate: CORE-04.

Proposed validation: A sanitizer build running a script whose `on_frame` registers another `on_frame` each frame.

---

## Issue Designation: N14

Summary: When an emulation-thread script callback calls `emu.input()`, the thread blocks on a condition variable while still holding `ScriptManager::m_mutex` and the engine's JS mutex. Stopping emulation then blocks the UI thread on the same mutex, so the reply can never be delivered and the application hangs.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG-Scripting/ScriptManager.cpp:88-97`
- `Source/RMG-Scripting/ScriptManager.cpp:123-131`
- `Source/RMG-Scripting/ScriptManager.cpp:141-149`
- `Source/RMG-Scripting/EventModule.cpp:207-225`
- `Source/RMG-Scripting/ScriptEngine.cpp:183-192`
- `Source/RMG-Core/Emulation.cpp:1669-1670`
- `Source/RMG/UserInterface/Dialog/ScriptingConsoleDialog.cpp:154-166`
- `Source/RMG/UserInterface/Dialog/ScriptingConsoleDialog.cpp:173-177`

Trigger: `emu.on_frame(() => emu.input("x"))`, then the user presses Stop (or closes the console) before answering the prompt.

Evidence:
- `OnFrameUpdate` holds `m_mutex` while firing callbacks.
- On a non-UI thread, the prompt callback waits on `m_inputWaitCV` with no timeout or cancel.
- The interrupt handler fires only while bytecode runs, not during this native wait.
- `CoreStopEmulation` → `onEmulationStop` → `StopAll()` takes `lock_guard(m_mutex)` on the UI thread, which deadlocks.
- The dialog destructor only clears the callback, while the emulation thread is still waiting on the dialog's own members.

Impact: The application hangs, or a use-after-free occurs if the dialog is destroyed.

Remediation:
- Make the wait cancellable (a stop flag plus a timed wait), or reject `emu.input()` on the emulation thread.
- Release `m_mutex` before dispatching, by taking a snapshot of the engines.
- Cancel pending prompts in the dialog destructor and in `StopAll`.

Verification status: Verified by code reading across the scripting core and console dialog. Not reproduced at runtime. Source candidate: CORE-05.

Proposed validation: Run the trigger script and press Stop. The UI hangs before the fix and stops cleanly after it.

---

## Issue Designation: N15

Summary: The KRec MP4-export PIF replay callback writes fixed-size controller and pak responses into `rx_buf` without checking the channel's tx/rx lengths. The live netplay path added exactly this check.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG/Utilities/KailleraExport/PifReplay.cpp:98-143` (writes at 114-116, 123-126, 133, 140)
- Live-path check, for comparison: `Source/RMG-Core/Emulation.cpp:359-366`

Trigger: During replay export, the game (or a game-options patch embedded in the recording) issues a controller or pak command whose rx length is shorter than the fixed response, near the end of PIF RAM.

Evidence:
- `rx_buf[32] = 255` for PAK_READ and four bytes for CONTROLLER_READ are written regardless of `*rx & 0x3f`.
- `Emulation.cpp` has `pif_channel_has_lengths` with the comment: "a netplay host can patch the game's code, so check them before writing a fixed-size response into rx_buf".

Impact: Out-of-bounds writes of up to about 31 bytes past the 64-byte PIF RAM during export of a crafted recording or patched ROM.

Remediation: Share `pif_channel_has_lengths` with the export path and skip channels whose lengths do not match the command.

Verification status: Verified by code reading. The PIF channel bound semantics were checked against the vendored core by the specialist, not executed. Source candidate: CORE-08.

Proposed validation: A unit test of the replay callback with a synthetic `pif` struct whose channel has rx=1 at RAM offset 60, run in a sanitizer build.

---

## Issue Designation: N16

Summary: Replay export sizes the capture buffer from the first frame's dimensions, calls the plugin's `ReadScreen2` into it, and only afterwards checks whether the plugin's size changed.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG/Utilities/KailleraExport/FrameCapture.cpp:568-584`
- `Source/RMG/Utilities/KailleraExport/FrameCapture.cpp:626-646`
- `Source/RMG/Utilities/KailleraExport/EmulatorProxy.cpp:582-588`

Trigger: The graphics plugin's render size grows mid-export (a resolution change or framebuffer resize).

Evidence:
- `resize(s_FrameWidth*s_FrameHeight*3)`, then `readScreen(buffer, &width, &height)`, then `if (width != s_FrameWidth || ...) "render size changed unexpectedly"`.
- `ReadScreen2` writes at the plugin's current size.

Impact: Heap overflow or a crash during MP4 export.

Remediation: Query the size first (`readScreen(nullptr, &w, &h)`) and resize or abort before the real read.

Verification status: Suspected. The call order is verified by code reading. Whether a plugin can change size mid-export was not observed. Source candidate: CORE-09.

Proposed validation: Export with a mock plugin that grows its framebuffer mid-run, in a sanitizer build.

---

## Issue Designation: N17

Summary: The Settings layer keeps the currently open section handle and the section and key lists in process-wide globals, with no lock. Callers on the UI, emulation and hotkey threads can interleave.

Severity: Medium

Confidence: Medium

Source locations:
- `Source/RMG-Core/Settings.cpp:52-54`
- `Source/RMG-Core/Settings.cpp:1737-1764`
- `Source/RMG-Core/Settings.cpp:1766-1792`
- `Source/RMG-Core/Settings.cpp:1794-1826`
- `Source/RMG-Core/Settings.cpp:1828-1885`
- Concurrent callers: `Source/RMG-Input/main.cpp:1933-1945`, `Source/RMG-Input/UsbStickRange.hpp:17-29`, `Source/RMG-Audio/sdl_backend.cpp:141-152`, `Source/RMG-Input/Thread/HotkeysThread.cpp:43-65`

Trigger: The UI thread reads or writes settings while the emulation thread starts plugins (input `load_settings`, audio init) or a hotkey action runs.

Evidence:
- `config_section_open` stores into the global `l_sectionHandle`, and later calls use that global handle.
- `config_section_exists` and `config_key_exists` clear and refill the global `l_sectionList` and `l_keyList` from callbacks.
- There is no mutex in `Settings.cpp`.

Impact: Values written to or read from the wrong section (settings corruption, wrong per-ROM override), and heap corruption from concurrent vector mutation.

Remediation: Serialize all `CoreSettings*` entry points with a (recursive) mutex, and keep handles and lists local.

Verification status: The lack of synchronization is verified by code reading. Actual overlap between threads is suspected, not observed. Source candidate: CORE-10.

Proposed validation: A TSan stress test calling `CoreSettingsGet*` and `CoreSettingsSet*` from two threads.

---

## Issue Designation: N18

Summary: The AppImage packaging script downloads four executables from mutable URLs (a branch head, `continuous` and `latest` releases) and runs them or embeds them in the shipped AppImage. It verifies no checksum, and three of the downloads omit `curl --fail`.

Severity: Medium

Confidence: High

Source locations:
- `Package/AppImage/Create.sh:12-15`
- `Package/AppImage/Create.sh:24-46`
- `.github/workflows/build.yml:115-119`

Trigger: Every CI build of the Linux AppImage release.

Evidence:
- `LIB4BIN_URL=".../sharun/refs/heads/main/lib4bin"`, `APPIMAGETOOL_URL=".../releases/download/continuous/..."`, `RUNTIME_URL=".../continuous/..."` and `SHARUN_URL=".../releases/latest/download/..."`.
- Each is fetched with `curl -L` (only the runtime download has `--fail --retry`), made executable with `chmod +x`, and run.
- The runtime and sharun ship inside the released AppImage.
- The Windows job already pins and checks the SHA-256 of the CRT package.

Impact:
- A compromised or changed upstream release ends up in published artifacts.
- Builds are not reproducible.
- An HTTP error page could be saved as a tool and then executed.

Remediation: Pin each tool to a fixed release or commit, verify a SHA-256 for each, and use `curl --fail --proto =https`.

Verification status: Verified by code reading. The script was not run (it would make network requests). Source candidate: UI-08.

Proposed validation: Run packaging with a deliberately wrong checksum and confirm it aborts. Compare artifacts from two builds made at different times.

---

## Issue Designation: N19

Summary: The repository has no automated tests and CI has no test step. The highest-risk code has no regression coverage: the network parsers, the rollback hand-off and port-swap state machine, the file parsers and the threading boundaries.

Severity: Medium

Confidence: High

Source locations:
- `.github/workflows/build.yml:44-125`
- `.github/workflows/build.yml:143-233`
- `CMakeLists.txt` (no `enable_testing`/`add_test`)
- `Data/Scripts/smash_test.js:1-20`
- `Source/Script/Start-LatencyTest.ps1`

Trigger: Not applicable (missing coverage).

Evidence:
- `git ls-tree -r --name-only 0e5f629f`, excluding vendored code, lists no test directories or test sources.
- The first-party CMake files contain no `enable_testing` or `add_test`.
- The CI workflow only configures, builds, packages and publishes.
- `smash_test.js` is an in-emulator logging script, and `Start-LatencyTest.ps1` is a manual harness.
- Vendored GekkoNet ships its own workflow files, but they are not wired into this repository's CI.

Impact: Defects like N09, N10, N12, N13, N24 and N33 reach users in live matches or as data loss, with nothing to catch them earlier.

Remediation: Add a `ctest` target run in CI (under xvfb for Qt). Suggested first tests:
1. LobbyClient envelope parsing with JSON fixtures (MATCH_RESEAT_BEGIN out-of-range seats and slots, admit-blob chunk bounds).
2. The RollbackLobbyDialog hand-off state machine with a fake LobbyClient and an `rmgk_gekko` shim.
3. `onMatchPeerLeft` routing.
4. n02 `k_message` send/receive bounds and count loops.
5. KRec header and record parsing.
6. `CoreUnzip` and `CoreRead7zipFile` fixtures.
7. Cheat-file parsing.
8. The ROM-cache reader.
9. `ScaleUsbStickAxis`.
10. TSan stress tests for the OSD and Settings layers.
11. shellcheck and actionlint jobs.

Verification status: Verified by repository inspection (lead re-ran `git ls-tree` and grepped the CMake files and workflow). Source candidate: UI-12, corroborated by all three specialists.

Proposed validation: After tests are added, `ctest` passes in both CI jobs. The new tests for N09, N10 and N33 fail against this commit.

---

## Issue Designation: N20

Summary: The port-swap hand-off (new in 0e5f629f) checks the new seat layout only after it has destroyed the running GekkoNet session. Peers never confirm they agree on the layout. Several failure paths leave peers in different sessions or leave the host waiting, including any `abort` (for example a Player's `go_timeout`) that reaches peers after they have already released into the new session.

Severity: Low

Confidence: Medium

Source locations:
- `Source/RMG-Core/rmgk_gekko.cpp:3954-3976`
- `Source/RMG-Core/rmgk_gekko.cpp:3879-3914`
- `Source/RMG-Core/rmgk_gekko.cpp:4222`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10466-10478`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10728-10738`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10513-10538`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10693-10696`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10957-10964`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10985-11009`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:11045-11048`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:11181-11206`

Trigger:
- MATCH_RESEAT_BEGIN yields an invalid layout on one PC: a duplicate slot, a slot above the match's port count, or self missing, for example because MATCH_PEER_LEFT notices arrived in a different order.
- Or MATCH_RESEAT_BEGIN arrives while this PC is already in a hand-off.
- Or the host sends `go` and releases, but one Player loses the `go` message. That Player reaches `go_timeout` and broadcasts `abort` while the host and other Players are already released and waiting for the new session to start.

Evidence:
- `start_next_session` calls `gekko_destroy(&g_GekkoSession)` (line 3954) before `apply_seat_layout` (line 3971). On failure it returns false with no session, so this PC's match ends while the others continue.
- On `go`, a Player whose `reseatLayout()` returns `localPlayer == 0` calls `abortLateJoin("bad_layout", true)` and stays in the old session. The host, already released, only prints "Couldn't swap".
- `onMatchReseatBegin` returns without sending an abort when `m_lateJoin.role != None` (lines 10469-10470), so the host waits for `cut_ready` until its timeout.
- Abort after release:
  - The host sends `go`, calls `release_admit_cut` and runs `applyReseatRoster` (10985-11009). Its hand-off state stays active until the new session reaches frame 1 (10957-10964).
  - A Player that never received `go` calls `abortLateJoin("go_timeout", true)` (11045-11048), which broadcasts `abort` (11181-11182).
  - `onMatchAdmitStep` applies an `abort` from any sender (10693-10696). On the already-released PCs, the reseat branch of `abortLateJoin` skips `cancel_admit_cut` because `lj.released` is true. It then shows "Couldn't swap P%1 and P%2" (11185-11206) and drops the hand-off state without calling `finishLateJoin`.
  - The result: the released PCs are in the new session with the new ports, falsely told that the swap failed. The timed-out Player stays in the old session.
- No layout digest is exchanged.
- Individual values are range-bounded (`qBound` on seats, slot checks in `apply_seat_layout`), and the specialist found no data race: the admit state is under `g_GekkoAdmitMutex`.

Impact: One PC is dropped from the match instead of the swap being cancelled cleanly, or the match stalls until the GekkoNet silence timeout. Players can be shown a false "Couldn't swap" message after their ports have actually moved. A silent layout mismatch would desync.

Remediation:
- Validate the layout when MATCH_RESEAT_BEGIN arrives (before any cut) and again before `gekko_destroy`. On failure, call `cancel_admit_cut` and send `abort`.
- Send an `abort` with reason `admit_busy` when already in a hand-off.
- Include a layout digest in `cut_ready`/`go` and abort on mismatch.
- Define what happens to an `abort` after release. Either ignore it once released and let the new session's connect timeout decide, or have the host re-send `go` to Players that have not confirmed.
- Accept `abort` only from hand-off participants (see N10), and never show "Couldn't swap" on a PC that has already released.

Verification status: Verified by code reading for the destroy-before-validate order, the missing `admit_busy` abort and the abort-after-release path (the lead re-read 10693-10696, 10957-10964, 10985-11009, 11045-11048 and 11181-11206). Not executed. Whether rosters actually diverge depends on server message ordering and is suspected. Source candidates: SEC-07 and UI-05 (merged), plus the independent QA finding on the go_timeout and abort-after-release path.

Proposed validation:
- A unit test of `start_next_session` with a duplicate-slot layout, asserting the old session survives or the cut is cancelled.
- A 3-PC test with a staggered MATCH_PEER_LEFT during the cut.
- A hand-off state-machine test that drops `go` for one Player and asserts that every PC ends in the same session with no false failure message.

---

## Issue Designation: N21

Summary: The Kaillera client loops over server-supplied 32-bit counts in the LONGSUCC (player list) and GAMRSLST (user and game list) messages without bounding them by the payload size.

Severity: Low

Confidence: High

Source locations:
- `Source/n02/kcore/kaillera_core.cpp:432-440`
- `Source/n02/kcore/kaillera_core.cpp:511-535`

Trigger: A malicious or buggy Kaillera server sends a count such as 0x7FFFFFFF. Source-address filtering in `k_message.h` limits this to the server, or to an attacker who can spoof its address.

Evidence:
- `int numplayers = ki->load_int(); for (int x=0; x < numplayers; x++) { ... kaillera_player_add_callback(...) }`, and the same pattern for `userZ` and `gameZ`.
- Once the buffer is exhausted, the `load_*` calls return without filling their outputs, so the loop keeps going with uninitialized values.

Impact: The UI hangs on billions of callbacks and signals, and uninitialized values reach the UI.

Remediation: Stop when the instruction buffer is exhausted, or cap the count by remaining bytes divided by the minimum entry size. Zero-initialize the outputs.

Verification status: Verified by code reading. Source candidate: SEC-09.

Proposed validation: Feed a crafted LONGSUCC into the instruction processor in a unit test and assert that it returns promptly.

---

## Issue Designation: N22

Summary: The n02 P2P start handshake trusts timing values from the peer. It waits for START with no timeout, blocks in `select` for a peer-chosen time, and accepts an unbounded TTIME throughput. All of this runs on the emulation thread.

Severity: Low

Confidence: High

Source locations:
- `Source/n02/core/p2p_core.cpp:827-831`
- `Source/n02/core/p2p_core.cpp:1135`
- `Source/n02/core/p2p_core.cpp:1230-1240`
- `Source/n02/core/p2p_core.cpp:1248-1251`

Trigger: The connected P2P peer never sends START, sends a `start_time` far in the future, or sends a huge TTIME value.

Evidence:
- `while (start_time == 0){ ... }` has no timeout or stop check.
- `int tl = start_time - p2p_GetTime(); k_socket::check_sockets(tl / 1000, tl % 1000);` lets the peer choose how long `select` blocks.
- `P2PCORE.throughput = tx;` is unbounded.

Impact: The emulation thread freezes and the game cannot be stopped cleanly (denial of service by the opponent).

Remediation: Add a timeout and stop flag to the START wait. Clamp `tl` to a few seconds and `throughput` to a small range.

Verification status: Verified by code reading. Source candidate: SEC-10.

Proposed validation: A stub peer on loopback that never sends START. After the fix, the wait times out.

---

## Issue Designation: N23

Summary: KRec playback and live-stream header fields `numplayers` and `playerno` are not validated. A huge `numplayers` makes `player_EndGame` invoke the drop callback up to INT_MAX times.

Severity: Low

Confidence: High

Source locations:
- `Source/n02/n02_client.cpp:798-804`
- `Source/n02/n02_client.cpp:961-972`
- `Source/n02/n02_client.cpp:1566-1569`

Trigger: Opening a crafted `.krec` file, or watching a live stream whose header has `numplayers = 0x7FFFFFFF`.

Evidence: `numplayers = pb.load_int();` feeds `for (int i = numplayers; i >= 1; i--) { ... infos.clientDroppedCallback(dropname, i); }`. Only the first 16 entries are skipped via `player_was_dropped`.

Impact: A long hang or a flood of UI signals when playback ends, triggered by an untrusted replay or stream.

Remediation: Reject headers unless `1 <= numplayers <= 16` (or the supported maximum) and `0 <= playerno <= numplayers`.

Verification status: Verified by code reading. Source candidate: SEC-11.

Proposed validation: A parser unit test with `numplayers = INT_MAX` that expects rejection.

---

## Issue Designation: N24

Summary: `k_message::send_message` writes each 4-byte instruction header into its 4 KiB stack buffer before the bounds check. When the queued instructions fill the buffer to its end, the next header is written up to 4 bytes past `buf[0x1000]`.

Severity: Low

Confidence: High

Source locations:
- `Source/n02/kcore/k_message.h:78-101` (write at 87, check at 91-92)
- `Source/n02/kcore/k_message.h:52-56`

Trigger: The newest queued outgoing instructions add up to exactly or nearly 0x1000 bytes, for example large lobby chat or join-message instructions. The bytes involved come from the local user's own outgoing data.

Evidence:
- `*(k_instruction_head*)buff = out_cache[cache_index].head; buff += sizeof(k_instruction_head);` runs before `if ((size_t)len + sizeof(k_instruction_head) + (size_t)l > sizeof(buf)) break;`.
- An instruction larger than about 4 KiB can never be sent, so the protocol stalls on it.

Impact: A stack overwrite of up to 4 bytes, plus lost or stalled instructions.

Remediation: Move the bounds check (including the header size) before the header write, and cap outgoing instruction length.

Verification status: Reproduced locally with an instrumented copy of the pinned header (README, "Local checks", check 1). With queued bodies of 10, 2087 and 2000 bytes, guard bytes at offsets 0x1000-0x1003 past `buf` were overwritten (`sent_t=2 len=4096`). The uninstrumented build did not trip gcc's stack canary, which only shows that the overwrite lands in frame padding with that compiler. It does not show the code is safe. Source candidate: SEC-12.

Proposed validation: The same harness after the fix must report no guard-byte writes. Add it as a unit test.

---

## Issue Designation: N25

Summary: The global 500-byte `RecordingBuffer` has no capacity checks. Its safety depends on every caller writing a small amount between flushes.

Severity: Low

Confidence: Medium

Source locations:
- `Source/n02/n02_client.cpp:246-285`
- `Source/n02/n02_client.cpp:568-596`
- `Source/n02/n02_client.cpp:1329-1332`
- `Source/n02/n02_client.cpp:1375-1379`

Trigger: A future or less common caller appends more than the remaining capacity, for example chat or drop names collected between flushes, or `recordingWriteInputs` with a larger size (clamped only to 0x7FFF).

Evidence: `char buffer[500];` and `put_bytes` copies `len` bytes with no limit. Current callers pass at most 16 bytes of input per frame, so the risk is latent. Writers on two threads (N05) also race on `position`.

Impact: A global buffer overflow if input sizes or callback paths change, and corrupted recordings.

Remediation: Use a growable buffer, or check capacity in `put_*` and flush or reject.

Verification status: Verified by code reading (latent; no current overflow path confirmed). Source candidate: SEC-13.

Proposed validation: A unit test calling `recordingWriteInputs` with size 1000 in a sanitizer build.

---

## Issue Designation: N26

Summary: Two per-peer structures can grow without limit: GekkoNet's `session_health` map, which is keyed by peer-supplied frame numbers, and n02's P2P `rollback_cache` deque.

Severity: Low

Confidence: Medium

Source locations:
- `GekkoNet-main/GekkoLib/src/player.cpp:35-38`
- `GekkoNet-main/GekkoLib/src/backend.cpp:770-791`
- `Source/n02/core/p2p_message.h:68-76`
- `Source/n02/core/p2p_message.h:89-92`

Trigger: A connected peer sends SessionHealth messages for many distinct future frames, or floods rollback-prefixed datagrams that are not drained.

Evidence:
- `session_health[frame] = checksum;`. Far-future keys are never pruned.
- `rollback_cache.push_back(packet);` has no cap.

Impact: Slow memory exhaustion caused by a malicious participant.

Remediation: Ignore SessionHealth frames more than N ahead of the current frame and cap the map. Cap `rollback_cache` and drop the oldest entries.

Verification status: Verified by code reading. GekkoNet is vendored and was reviewed only at this boundary. Source candidate: SEC-14.

Proposed validation: A unit test that injects 100,000 future-frame SessionHealth messages and asserts the map stays bounded.

---

## Issue Designation: N27

Summary: `k_socket::initialize` returns true when `socket()` fails.

Severity: Low

Confidence: High

Source locations: `Source/n02/common/k_socket.cpp:70-105` (the `return 1;` at 104)

Trigger: Socket creation fails, for example from descriptor exhaustion or Winsock not being initialized.

Evidence: The `else` branch for `sock == SOCKET_ERROR` does `return 1;`, while the bind-failure branch returns false.

Impact: Callers carry on with an invalid socket. Sends fail silently and connections hang instead of reporting an error.

Remediation: Return false.

Verification status: Verified by code reading. Source candidate: SEC-15.

Proposed validation: Fault-inject a `socket()` failure in a unit test and assert that `initialize` returns false.

---

## Issue Designation: N28

Summary: Scripts in `on_input` callbacks and at top level run on the UI thread with no time limit, while holding the engine's JS mutex. A looping script freezes both the UI and emulation.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Scripting/ScriptEngine.cpp:138-147`
- `Source/RMG-Scripting/ScriptEngine.cpp:167-181`
- `Source/RMG-Scripting/ScriptEngine.cpp:183-192`
- `Source/RMG-Scripting/ScriptEngine.cpp:218-222`

Trigger: A script with `while(true){}` at top level or in `on_input`.

Evidence:
- The deadline flag is set only in `CallWithTimeLimit`.
- `LoadScript` (`JS_Eval`) and `FireInputCallback` (`JS_Call`) never set it, so `InterruptHandler` returns 0 for them.
- `FireFrameCallbacks` on the emulation thread then blocks on the same mutex.

Impact: The UI and emulation hang. In netplay, every peer stalls. Only killing the process recovers.

Remediation:
- Apply a (longer) deadline to `LoadScript` and `on_input`.
- Use `try_lock` on the emulation thread so it skips script callbacks instead of blocking.
- The interrupt-based limit cannot stop native blocking calls exposed through the QuickJS `std`/`os` globals, such as `os.sleep` and `std.popen`, or a blocking `fetch`. `Source/RMG-Scripting/API.md:327` documents this. Limiting those calls depends on the capability change in N48.

Verification status: Verified by code reading. Source candidate: CORE-06; the native-call note was added after independent QA.

Proposed validation: Load a script with an infinite loop in `on_input` and confirm the UI hangs before the fix and the script is interrupted after it.

---

## Issue Designation: N29

Summary: Scripting `memory.read32`/`write32` (and float) accesses are neither aligned nor bounds-checked. Unaligned addresses return mixed bytes, and accesses at the top of RDRAM read or write past its 8 MiB end.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Scripting/MemoryModule.cpp:45-51`
- `Source/RMG-Scripting/MemoryModule.cpp:64-76`
- `Source/RMG-Scripting/MemoryModule.cpp:102-105`
- `Source/RMG-Scripting/MemoryModule.cpp:173-196`
- `Source/RMG-Scripting/MemoryModule.cpp:222-244`

Trigger: `memory.read32(0x80000002)`, `memory.write32(0x807FFFFE, v)` or `memory.read16(0x807FFFFF)`.

Evidence:
- `ToRdramOffset` masks to 0x7FFFFF.
- `RdramRead32` does `memcpy(&v, rdram + off, 4)` with no alignment or `off <= 0x7FFFFC` check.
- `RdramRead16` reads `off + 1` without masking.

Impact:
- Scripts get wrong values.
- Writes at the end of RDRAM spill into the memory region that follows inside the core's allocation (the specialist identified RSP memory).
- Memory writes are disabled during netplay.

Remediation: Reject or align unaligned 32-bit accesses, check `off + size <= rdram_size` (4 MiB without the expansion pak), and wrap `off + 1`.

Verification status: Verified by code reading. Source candidate: CORE-07.

Proposed validation: Unit-test the helpers against a known RDRAM pattern at aligned, unaligned and end-of-RDRAM addresses.

---

## Issue Designation: N30

Summary: The KRec parser concatenates input records of varying length, but replay export indexes them with a fixed stride of `numPlayers * 4`.

Severity: Low

Confidence: Medium

Source locations:
- `Source/RMG/Utilities/KailleraExport/KrecParser.cpp:222-273`
- `Source/RMG/Utilities/KailleraExport/PifReplay.cpp:56-87`
- Writer: `Source/n02/n02_client.cpp:1320-1333`, `Source/n02/n02_client.cpp:1368-1378`

Trigger: A recording in which some record's length differs from `numPlayers * 4`, for example after a late joiner changes the player count.

Evidence: Non-empty records append `recordLength` bytes, and `totalInputFrames` increments once per record. Replay reads at `s_InputFrameIndex * numPlayers * 4`.

Impact: The exported video desyncs from the actual match. Offsets are bounds-checked, so memory is not corrupted.

Remediation: Store per-record offsets and lengths and replay per record, padding or truncating each record to the current player count.

Verification status: Suspected. It depends on whether n02 always writes fixed-size records. The parser and replay ranges rest on the specialist's reading; the lead did not re-read them. Source candidate: CORE-11.

Proposed validation: Export a recording that contains a port-change record and compare the result with live playback.

---

## Issue Designation: N31

Summary: `WriteKrecMetadata` truncates the old metadata trailer before appending the new one, so a failed append loses the bookmarks and metadata.

Severity: Low

Confidence: High

Source locations: `Source/RMG/Utilities/KailleraExport/KrecParser.cpp:97-123`

Trigger: A write failure (disk full, antivirus lock) between `resize_file` and the append.

Evidence: `std::filesystem::resize_file(path, trailerStart, ...)` runs first, then `std::ofstream(..., app)`. On failure the function returns an error, but the old trailer is already gone.

Impact: User bookmarks and metadata are silently lost.

Remediation: Append the new trailer first and then remove the old one, or write a temp copy and rename it.

Verification status: Verified by code reading. Source candidate: CORE-12.

Proposed validation: Make the file read-only after truncation in a test, and check that the old trailer survives after the fix.

---

## Issue Designation: N32

Summary: Cheat files and other files written through `CoreWriteFile` (extracted 64DD disks, ROMs) are truncated in place and reported as successful without checking for write errors.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Core/File.cpp:65-88`
- `Source/RMG-Core/Cheats.cpp:500-575`
- Callers: `Source/RMG-Core/MediaLoader.cpp:205`, `Source/RMG-Core/Rom.cpp:98`

Trigger: Disk full, a crash, or the process being killed during the write.

Evidence: `fileStream.write(buffer.data(), buffer.size()); fileStream.close(); return true;` never checks `fail()`. The cheat writer follows the same pattern.

Impact: User cheat files end up truncated or empty, and a partially written disk image is reported as success and then loaded.

Remediation: Write to `path.tmp`, check stream state, flush, then rename atomically (as `Source/RMG-Core/SaveState.cpp:136-176` already does). Return false on failure.

Verification status: Verified by code reading (`File.cpp` re-read by the lead; the cheat writer by the specialist). Source candidate: CORE-13.

Proposed validation: A fault-injection test with a full or read-only temporary volume.

---

## Issue Designation: N33

Summary: When the last line of a cheat file is metadata (`Author=`, `Note=` or `$Name`), the parser leaves `endIndex` at 0. Parsing restarts near the file header and the whole file is rejected.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Core/Cheats.cpp:280-296`
- `Source/RMG-Core/Cheats.cpp:392-397`
- `Source/RMG-Core/Cheats.cpp:457-478`

Trigger: A hand-edited `.cht` file whose final line is `Note=...` or `Author=...`, with no trailing code line or blank line.

Evidence:
- The metadata branches `continue` before the end-of-file check `if (i == (lines.size() - 1)) { endIndex = i; ... }`, so `endIndex` stays at the 0 set on line 460.
- `parse_cheat_file` then sets `index = endIndex` (line 468).
- The next line examined is the header `Name=...`, which falls through to the "unknown line" error.

Impact: Every cheat for that ROM disappears from the UI.

Remediation: After the loop, set `endIndex = lines.size() - 1` if it was not set, or return the consumed index explicitly.

Verification status: Verified by code reading. The lead traced the control flow against a bundled `Data/Cheats/Custom` file layout. Source candidate: CORE-14.

Proposed validation: A unit test of `parse_cheat_file` with a file ending in `Note=x`.

---

## Issue Designation: N34

Summary: The input plugin's thread-control fields are plain non-atomic members shared across threads, and `StopLoop` busy-spins. Hotkey actions run on the hotkey thread.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Input/Thread/SDLThread.hpp:40-41`
- `Source/RMG-Input/Thread/SDLThread.cpp:32-39`
- `Source/RMG-Input/Thread/HotkeysThread.hpp:37-39`
- `Source/RMG-Input/Thread/HotkeysThread.cpp:34-65`
- `Source/RMG-Input/main.cpp:1243-1275`

Trigger: `PluginShutdown`, or the UI changing the SDL thread action or the hotkey thread state.

Evidence:
- `bool keepLoopRunning` and `SDLThreadAction currentAction` are written on one thread and read in another thread's loop.
- `while (this->isRunning()) {}` spins a core.
- Hotkey callbacks (stop emulation, save and load state, quit) call core APIs from the hotkey thread.

Impact: Undefined behaviour (the compiler may hoist the loop condition), CPU spikes and slow shutdown, and cross-thread core calls that contribute to N17.

Remediation: Use `std::atomic` for these fields and `QThread::wait()` instead of spinning. Marshal hotkey actions to the GUI thread.

Verification status: Verified by code reading. Source candidate: CORE-15.

Proposed validation: A TSan run that repeatedly opens and closes ROMs and shuts the plugin down.

---

## Issue Designation: N35

Summary: If switching to a new plugin fails, `apply_plugin_settings` keeps the old path in `l_PluginFiles[i]` even though the old plugin has already been shut down and unhooked. Reverting the setting then never reloads the plugin, and the opened library handle leaks.

Severity: Low

Confidence: High

Source locations: `Source/RMG-Core/Plugins.cpp:217-292`

Trigger: The user selects a plugin library that fails to open, fails `Hook` or has the wrong type, and then selects the previous plugin again.

Evidence:
- The old plugin is shut down and unhooked at lines 223-242.
- The failure returns at 257-263, 266-275 and 278-288 do not clear `l_PluginFiles[i]`; only the missing-file branch at 246-253 does.
- After a revert, `settingValue != l_PluginFiles[i]` is false, so the plugin is not reloaded.
- `handle` is not closed on these paths.

Impact: That plugin slot stays empty ("plugins not ready") until restart, and library handles leak.

Remediation: Clear `l_PluginFiles[i]` immediately after unhooking, and close `handle` on every failure path.

Verification status: Verified by code reading. Source candidate: CORE-16.

Proposed validation: Point a plugin setting at a non-plugin DLL, revert it, and assert that `CoreArePluginsReady()` is true.

---

## Issue Designation: N36

Summary: The audio backend handles failures poorly: `realloc` results are unchecked, a failed speex init leaves a NULL resampler state that is still used, and a single device error latches audio off permanently. The libsamplerate wrapper also leaks its state struct.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Audio/sdl_backend.cpp:141-152`
- `Source/RMG-Audio/sdl_backend.cpp:193-199`
- `Source/RMG-Audio/sdl_backend.cpp:222-227`
- `Source/RMG-Audio/sdl_backend.cpp:254-261`
- `Source/RMG-Audio/Resamplers/speex.cpp:72-81`
- `Source/RMG-Audio/Resamplers/speex.cpp:101`
- `Source/RMG-Audio/Resamplers/src.cpp:118-133`

Trigger: Out of memory, a speex init error, or an SDL device-open failure followed by a frequency change.

Evidence:
- `primary_buffer = realloc(primary_buffer, size)` has no NULL check.
- `speex_resampler_init` returns NULL on error. The code only logs the error and returns NULL state, and callers then use it.
- `if (sdl_backend->error != 0) return;` in `sdl_set_frequency` means audio never recovers.

Impact: A crash under memory pressure or with a bad resampler configuration, permanent audio loss after a transient device error, and a small leak per ROM.

Remediation: Check `realloc` and the resampler state, retry device init when the frequency changes, and free the src struct.

Verification status: Verified by code reading. Source candidate: CORE-17.

Proposed validation: Unit tests with a failing allocator, an invalid resampler ID and a disconnected audio device.

---

## Issue Designation: N37

Summary: The audio-capture plugin opens its output file with narrow `fopen`. On Windows, a path with non-ASCII characters can fail or resolve to the wrong file, which silently drops the audio from the MP4 export. `fwrite` results are ignored.

Severity: Low

Confidence: Medium

Source locations:
- `Source/RMG-Audio-Capture/audio_capture_plugin.cpp:161-165`
- `Source/RMG-Audio-Capture/audio_capture_plugin.cpp:205-230`
- `Source/RMG/Utilities/KailleraExport/KrecMp4Export.cpp:449-453`

Trigger: On Windows, exporting a replay to a folder or file name with characters outside the ANSI code page (for example, from player names).

Evidence:
- `options.outputPath.string() + ".tmp_a.raw"` is passed as a narrow path to `fopen(s_OutputPath, "wb")`.
- The per-sample `fwrite` return values are ignored.

Impact: The MP4 has no audio, or the export fails.

Remediation: Pass a UTF-8 path and use `_wfopen` on Windows, check `fwrite`, and buffer the writes.

Verification status: Suspected. The code path is verified; the outcome depends on the active code page and the CRT's narrow-path handling. Source candidate: CORE-18.

Proposed validation: On Windows, export to a directory containing CJK characters and check the audio track.

---

## Issue Designation: N38

Summary: Reading a ROM from a ZIP has no cap on decompressed size. The function also leaks the zip handle on early errors and keeps re-reading the same entry when an entry's info cannot be read.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Core/Archive.cpp:193-198`
- `Source/RMG-Core/Archive.cpp:200-210`
- `Source/RMG-Core/Archive.cpp:234-262`

Trigger: The ROM browser scans a high-ratio zip, or a zip with a very large entry that has a ROM extension, or a zip whose entry info cannot be read.

Evidence:
- The `outBuffer.insert` loop has no limit.
- `unzClose` is missing after the `unzGetGlobalInfo64` failure (lines 193-198).
- On an `unzGetCurrentFileInfo` failure the loop `continue`s without `unzGoToNextFile`.

Impact: Memory exhaustion on the ROM-scanner thread, handle leaks, and other entries being skipped.

Remediation: Cap the size at the maximum N64 ROM size, close the handle on all paths, and advance to the next entry when skipping.

Verification status: Verified by code reading. Source candidate: CORE-19.

Proposed validation: Scan a directory containing a benign high-ratio test zip and watch memory use.

---

## Issue Designation: N39

Summary: The cleanup for extracted 64DD disks checks the wrong variable, so temporary disk images are left behind.

Severity: Low

Confidence: High

Source locations: `Source/RMG-Core/MediaLoader.cpp:153-157`

Trigger: Launch a 64DD disk from a `.zip` or `.7z` without a DD IPL ROM path configured, then stop.

Evidence: `if (l_HasExtractedDisk && !l_DdRomFile.empty()) std::filesystem::remove(l_DdDiskFile, errorCode);` tests the ROM path, not the disk path.

Impact: Extracted disk images accumulate in the cache directory.

Remediation: Test `!l_DdDiskFile.empty()`.

Verification status: Verified by code reading. Source candidate: CORE-20.

Proposed validation: A unit test of the reset path with only a disk extracted.

---

## Issue Designation: N40

Summary: Neither input plugin clamps its deadzone setting: not RMG-Input (USB and SDL controllers) and not RMG-Input-GCA (GameCube adapter). A negative value makes an idle stick produce constant non-zero output. A value of 100 or more zeroes the axis.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG-Input/main.cpp:414`
- `Source/RMG-Input/main.cpp:1510-1514`
- `Source/RMG-Input/UsbStickRange.hpp:32-42`
- `Source/RMG-Input-GCA/main.cpp:468`
- `Source/RMG-Input-GCA/main.cpp:499-514`
- `Source/RMG-Input-GCA/main.cpp:786-791`

Trigger: An input profile in the ini file, hand-edited or imported, with `Deadzone` (RMG-Input) or `GCAInput_Deadzone` (RMG-Input-GCA) below 0 or at or above 100.

Evidence:
- RMG-Input:
  - `profile->DeadzoneValue = CoreSettingsGetIntValue(...Input_Deadzone...) / 100.0;` has no clamp. The range is clamped (`Source/RMG-Input/UsbStickRange.hpp:21`) but the deadzone is not.
  - The local harness (README check 2) compiled the pinned `UsbStickRange.hpp`. With range 83: deadzone -0.50 gives 27 for idle input and 30 for input 0.05. Deadzone 1.00 or 1.50 gives 0 at full deflection.
- RMG-Input-GCA:
  - `settings.DeadzoneValue = ReadGameCubePlayerInt(SettingsID::GCAInput_Deadzone, player) / 100.0;` has no clamp either. `scale_axis` uses the same `(|input| - deadzone) / (1 - deadzone)` scaling.
  - The local harness (README check 7) included the pinned function verbatim, with an illustrative peak of 80 (the real peak is `GCA_N64_AXIS_PEAK` 85 times sensitivity). Deadzone -0.50 gives 26 for idle input and 29 for input 0.05. Deadzone 1.00 or 1.50 gives 0 at full deflection.

Impact: Phantom stick input, which is also sent to netplay peers, or a dead axis. This affects both input plugins.

Remediation: Clamp the deadzone to [0, 0.99] when each plugin loads its profile, validate it in both settings UIs, and consider sharing one axis-scaling helper between the plugins.

Verification status: Reproduced locally for both plugins (README checks 2 and 7). Source candidates: CORE-21, plus the independent QA finding on RMG-Input-GCA, which QA also reproduced separately.

Proposed validation: Keep both harnesses as unit tests of `ScaleUsbStickAxis` and the GCA `scale_axis`, and add tests that each profile loader clamps the value.

---

## Issue Designation: N41

Summary: The host's "swap requested" flag (`m_reseatRequested`, new in 0e5f629f) is cleared only by a server reply or by leaving the room. If the reply never arrives, port swaps and Add to Game stay disabled for the rest of the room session.

Severity: Low

Confidence: Medium

Source locations:
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10421-10441`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10447`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10467`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:8234`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:11263-11264`

Trigger: The host requests a swap, and then the game closes, the match ends or the connection drops before MATCH_RESEAT_BEGIN or MATCH_RESEAT_FAIL arrives.

Evidence: The flag is assigned at exactly four places: set at 10438, cleared at 10447, 10467 and 8234 (room left). `notifyEmulationFinished` does not clear it. `requestReseat` and `refreshAdmitButtons` treat it as busy.

Impact: The host cannot swap ports or add players in later matches until they leave the room.

Remediation: Clear the flag on emulation finish, on match begin and on lobby disconnect, and add a timeout.

Verification status: Verified by code reading (the lead grepped every assignment). Whether the server always replies is unknown. Source candidate: UI-04.

Proposed validation: A UI test that calls `requestReseat` → `notifyEmulationFinished` → a new match, and asserts that a second `requestReseat` is accepted.

---

## Issue Designation: N42

Summary: Strings from the network are put into rich-text chat lines and labels without HTML escaping. These include peer-supplied abort reasons, server reasons, usernames in the new port-swap messages, save-data kinds, Kaillera nicknames and the MOTD.

Severity: Low

Confidence: Medium

Source locations:
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:7707-7712`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:8612-8631`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10458-10459`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10593-10594`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:11202-11203`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:11233-11252`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:10376`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:5677-5683`
- `Source/RMG/UserInterface/Dialog/Lobby/RollbackLobbyDialog.cpp:6361-6362`
- `Source/RMG/UserInterface/Dialog/Kaillera/KailleraServerBrowserDialog.cpp:1713`
- `Source/RMG/UserInterface/Dialog/Lobby/LagStatsDialog.cpp:419`
- `Source/RMG/UserInterface/Dialog/Netplay/NetplaySessionDialog.cpp:211-213`

Trigger: A match peer sends an admit `abort` whose reason contains markup, or the server or host supplies a reason, save-data kind or nickname containing tags.

Evidence:
- `appendChatSystemLine` wraps its text in HTML.
- Callers pass unescaped values: `why = tr("something went wrong (%1)").arg(reason)` (10593), `why = reason` (10458), and `suffix = reason` in `onMatchPeerLeft` (7707).
- Most other call sites use `toHtmlEscaped()`.
- The client restricts lobby usernames with a regex (`Source/RMG/UserInterface/Dialog/Lobby/LobbyConnectDialog.cpp:52`), but server enforcement is unknown.

Impact: Spoofed system messages or broken layout in other players' chat. Qt rich text does not run scripts, which limits the impact.

Remediation: Escape every interpolated value, map known reason codes to fixed text and show only the code for unknown reasons, and use `Qt::PlainText` on labels that show names.

Verification status: Verified by code reading for the sampled sinks (lead re-read 7707-7712, 10458 and 10593). The remaining locations are from the specialist's grep. How much the server sanitizes is unknown. Source candidate: UI-06.

Proposed validation: A unit test calling `abortLateJoin("<b>x</b>", false)` that asserts the chat HTML contains `&lt;b&gt;`.

---

## Issue Designation: N43

Summary: Kaillera chat `linkify()` escapes text with `toHtmlEscaped()`, which does not escape single quotes, and then puts the URL inside a single-quoted `href`. A URL containing an apostrophe gives a link target that differs from the visible text, and both chat views open external links directly.

Severity: Low

Confidence: High

Source locations:
- `Source/RMG/UserInterface/Dialog/Kaillera/KailleraServerBrowserDialog.cpp:1780-1787`
- `Source/RMG/UserInterface/Dialog/Kaillera/KailleraServerBrowserDialog.cpp:654`
- `Source/RMG/UserInterface/Dialog/Kaillera/KailleraServerBrowserDialog.cpp:962`

Trigger: A Kaillera user or the server MOTD posts a URL containing `'`.

Evidence:
- The function does `html = text.toHtmlEscaped(); html.replace(urlRe, "<a href='\\1'>\\1</a>");`.
- In the local Qt 6.9.1 check (README check 3), `toHtmlEscaped("a'b\"c<d")` returned `a'b&quot;c&lt;d`, so the apostrophe was not escaped.
- For the benign input `see https://a.example/x'title='spoof`, `QTextDocument` rendered an anchor with `href=[https://a.example/x]` and visible text `https://a.example/x'title='spoof`.

Impact: Link text and target can differ, and attributes can be injected into the anchor. Only http and https schemes are matched, so the impact is limited to misdirection.

Remediation: Use a double-quoted `href` with the URL encoded via `QUrl::toEncoded()`, or handle `anchorClicked` and confirm before opening.

Verification status: Reproduced locally (README check 3) by compiling the two function statements copied verbatim from the pinned source against Qt 6.9.1. The dialog itself was not run. Source candidate: UI-07.

Proposed validation: Keep the harness as a unit test that asserts the rendered `href` equals the full visible URL.

---

## Issue Designation: N44

Summary: The CI workflow has supply-chain gaps:
- Third-party actions are pinned to mutable tags.
- There is no top-level least-privilege `permissions` block.
- A MSYS2 package is installed from a URL without a hash check.
- SDL3 is cloned by tag rather than by commit.

Severity: Low

Confidence: High

Source locations:
- `.github/workflows/build.yml:48`
- `.github/workflows/build.yml:147`
- `.github/workflows/build.yml:150`
- `.github/workflows/build.yml:307`
- `.github/workflows/build.yml:186-190`
- `.github/workflows/build.yml:82`

Trigger: Any workflow run.

Evidence:
- `hendrikmuhs/ccache-action@v1.2`, `msys2/setup-msys2@v2` and `softprops/action-gh-release@v3` are referenced by tag, and the release job has `contents: write`.
- No workflow-level `permissions:` block exists.
- `pacman -U --noconfirm "https://repo.msys2.org/..."` runs without the checksum step used for the CRT package just above it.
- `git clone ... -b release-3.2.28` does not pin a commit.

Impact: A retagged action or a swapped package could run code with the workflow token. In the release job, that token can publish releases (see N03).

Remediation: Pin actions to full commit SHAs, add `permissions: contents: read` at the top level, verify the package hash, and check out SDL by commit.

Verification status: Verified by code reading (lead grepped the workflow). `actionlint` and `zizmor` were not available locally. Source candidate: UI-09.

Proposed validation: Run `actionlint` or `zizmor` offline after the changes.

---

## Issue Designation: N45

Summary: `BundleDependencies.sh` does not validate its arguments. With an empty second argument, `find "$bin_dir/" -name '*.a' -delete` runs from the filesystem root, which under MSYS2 is the MSYS2 installation.

Severity: Low

Confidence: High

Source locations:
- `Source/Script/BundleDependencies.sh:6-8`
- `Source/Script/BundleDependencies.sh:80`

Trigger: Running the script by hand without its second argument. The CMake target always passes both arguments.

Evidence: `bin_dir="$2"` has no check and the script has no `set -u`, so line 80 expands to `find "/" -name '*.a' -delete`.

Impact: Every static library in the developer's toolchain is deleted.

Remediation: Add `set -euo pipefail`, require both arguments, and check that `$bin_dir` is an existing directory containing the executable before deleting anything.

Verification status: Verified by code reading. Deliberately not executed because it is destructive. Source candidate: UI-10.

Proposed validation: Run shellcheck, then run the script with no arguments in a disposable container after adding the guard.

---

## Issue Designation: N46

Summary: "Open ROM Directory" builds a URL by string concatenation (`QUrl("file:///" + directory)`), so paths containing `#`, `?` or `%` open the wrong location or nothing at all.

Severity: Low

Confidence: High

Source locations: `Source/RMG/UserInterface/Widget/RomBrowser/RomBrowserWidget.cpp:1609-1618`

Trigger: A ROM directory such as `C:/Games/N64 #1` or `/home/u/roms%20x`.

Evidence: `QDesktopServices::openUrl(QUrl("file:///" + directory));` parses everything after `#` as a fragment and decodes `%` sequences. Elsewhere the code correctly uses `QUrl::fromLocalFile`.

Impact: The wrong folder opens, or nothing opens.

Remediation: Use `QUrl::fromLocalFile(directory)`.

Verification status: Verified by code reading. Source candidate: UI-11.

Proposed validation: A unit test asserting that `toLocalFile()` round-trips paths containing `#` and `%`.

---

## Issue Designation: N47

Summary: The RMGR replay specification tells readers to trust each file's declared event sizes. It does not require rejecting declared sizes smaller than a known fixed layout, or bounding the decompressed size.

Severity: Info

Confidence: Medium

Source locations:
- `docs/RMGR_SPEC.md:177-193`
- `docs/RMGR_SPEC.md:417-426`

Trigger: A future `.rmgr` reader implements the spec literally and is given a crafted file.

Evidence: The spec says "A parser must always read an event's size from that file's own EventPayloads event". It has no MUST rule for minimum sizes of known event codes or for a cap on decompressed size. The specialist found no `.rmgr` reader in `Source/` at this commit.

Impact: A future reader could over-read fixed structures or decompress without limit.

Remediation: Add MUST rules: declared size ≥ the known minimum for each known code, a cap on total decompressed size, and rejection of truncated events.

Verification status: Verified by reading the document only. This rests on the specialist's reading; the lead confirmed only that the cited line ranges exist. Source candidate: SEC-16.

Proposed validation: Spec review now, and fuzz tests once a reader exists.

---

## Issue Designation: N48

Summary: Scripts run with no sandbox. The scripting engine loads the QuickJS `std` and `os` modules and makes them globals, so every loaded script has the user's full file-system and process authority: it can read, write and delete files, run shell commands, change environment variables and exit the emulator. The loading paths show no trust warning.

Severity: Medium

Confidence: High

Source locations:
- `Source/RMG-Scripting/ScriptEngine.cpp:83-105`
- `Source/3rdParty/quickjs/quickjs-libc.c:1640-1658`
- `Source/3rdParty/quickjs/quickjs-libc.c:3891`
- `Source/3rdParty/quickjs/quickjs-libc.c:3910`
- `Source/3rdParty/quickjs/quickjs-libc.c:3958`
- `Source/3rdParty/quickjs/quickjs-libc.c:3960-3966`
- `Source/RMG-Scripting/API.md:295-304`
- `Source/RMG-Scripting/API.md:327`
- `Source/RMG/UserInterface/Dialog/ScriptingConsoleDialog.cpp:265-280`
- `Source/RMG/UserInterface/Dialog/ScriptingConsoleDialog.cpp:346-360`
- `Source/RMG/main.cpp:413-422`

Trigger: The user loads a script from the scripting console (Run, or double-click) or with the `--script` command-line option. This includes scripts shared by others, such as community or tournament integration scripts.

Evidence:
- `ScriptEngine.cpp` calls `js_init_module_std(m_ctx, "std"); js_init_module_os(m_ctx, "os");` and runs a bootstrap module that does `globalThis.std = _std; globalThis.os = _os;`.
- The vendored `js_std_funcs` table registers `exit`, `evalScript`, `loadScript`, `getenv`/`setenv`, `urlGet`, `loadFile`, `open`, `popen`, `fdopen` and `tmpfile` with no platform guard.
- The `os` module adds `open` (3891), `remove` (3910) and `sleep` (3958). Non-Windows builds also get `exec`, `symlink` and `waitpid` (3960-3966).
- `API.md` presents this as a feature ("QuickJS `std` and `os` modules are available as globals", with `std.open` as the example). It says nothing about scripts being fully trusted.
- The console's load paths call `ScriptManager::LoadScript` directly, with no confirmation or provenance check. The `--script` option does the same at startup.
- The 10 ms callback limit is interrupt-based and does not stop native blocking calls (`os.sleep`, `std.popen`), as `Source/RMG-Scripting/API.md:327` notes.

Impact:
- A malicious or careless script can read and send out local files and credentials, modify or delete user data, and run programs with the user's privileges (`std.popen` on all platforms, `os.exec` on Linux).
- It can also stall the emulation thread in native calls during netplay, or terminate the process.
- This is a trust-boundary and documentation gap rather than a memory-safety bug. The network restrictions proposed in N07 do not contain it.

Remediation:
- Decide and document the trust model.
- If scripts should be shareable, do not expose `std` and `os` by default. Replace them with a narrow capability API: for example, file access confined to a per-script data directory, no `popen`/`exec`/`exit`/`setenv`/`evalScript`/`loadScript`, and `urlGet` routed through the restricted fetch in N07.
- Make full `std`/`os` access an explicit opt-in per script.
- Show a clear warning when the user loads a script from outside the bundled `Data/Scripts` folder.
- Update `API.md` to state that scripts run with the user's full permissions.

Verification status: Verified by code reading (the lead re-read `Source/RMG-Scripting/ScriptEngine.cpp:83-105`, the `js_std_funcs` and `os` tables in the pinned vendored `quickjs-libc.c`, `API.md` and the load paths). No script was run. Source candidate: independent QA finding (scripting sandbox), which the specialists missed.

Proposed validation:
- After the change, a test script that calls `std.popen`, `os.remove` and `std.open` on a path outside its data directory should get `undefined` or a permission error.
- A UI test should confirm that loading an unbundled script shows the trust prompt.
