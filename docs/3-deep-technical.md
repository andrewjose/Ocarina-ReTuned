# Ocarina ReTuned stutter fix: deep technical documentation

Level 3 of 3, for graphics developers and reverse engineers. Other levels: [1-overview.md](1-overview.md), [2-engineer.md](2-engineer.md).

Sourcing: every address, line reference and number below is taken from `REPORT.md`, `RESUME.md` or the patches in the parent folder (`E:\Projects\Ocarina ReTuned Stutter Study\`). Where something is not in those inputs it says so. Line references are the report's, against the pinned commits below; I did not re-verify them against the upstream trees.

**Status: static study plus patches; current test build v1.0.0-st2 (st1 + log export, section 9a). Never run on a device.** See "Verified / not verified".

## 0. Identity

| Item | Value |
|---|---|
| Patch base | OTPR26/Ocarina-ReTuned `main` `508dc8e9cc57509595b92df9ace8d37ce731489a` (2026-12-21, v1.0.0). A patch-script set (`tools/native/apply_*.py`, `tools/frontend/`), not a source tree |
| Runtime/renderer patched | coccofresco/TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce` (pinned in `resources/source-pins.json`, confirmed by `tools/native/upstream/runtime-safety.json`) |
| Also read | TriAevum `main` `672d13f15cb336bc7651c861d23cf45924a9f936` (2026-11-12): no upstream fix |
| Fork | `github.com/andrewjose/Ocarina-ReTuned`, branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818` = main `508dc8e` + 3 patches + `remaining-hosts.yml` game-patch condition relaxed |
| st2 | branch `stutter-patches-st2`, build commit `1cb7eda36c5908d5f5e3edf49cc44f0c5f8fb44b` = `ed70ac3` + `log-export.patch` (one file, `tools/native/android/StartupDiagnostics.java`, +132 lines). Later commits on the branch are docs only |
| Test artifact | `Ocarina-ReTuned-stutterfix-signed` (`Ocarina-ReTuned-stutterfix-signed.apk`), never installed. st2 SHA-256 `69577d68286b0e299927ebc218f35b66e52dde53a79d03b36059ff8a0da1afc2`; st1 SHA-256 `71462774c5d5a8542c1a63bb335f0bc2b662c09ca10fc04e94d7eb8c4534b212` |
| Target device | Retroid Pocket Flip 2, Snapdragon 865 / Adreno 650, Turnip, package `io.github.otpr26.ocarinaretuned` |
| Upstream symptom source | GitHub issue #56 (task brief only; the page could not be fetched, so whether the hitch returns after a restart is unconfirmed) |

`TriAevum:` paths below are in the second repo, `ReTuned:` in the first. `r3ds/` = `runtime/three_ds_recomp/`.

## 1. Root cause (finding 1, proven by code)

`hybrid` is TriAevum's default (`r3ds/include/fast/backends/gfx_vulkan.h:538-548`; chosen at `r3ds/src/fast/backends/gfx_vulkan_lifecycle.cpp:137-147`): "A draw renders with its always-available program until its specialized program is ready; it never waits for compilation". ReTuned sets no `TRIAEVUM_SHADER_PREPARATION`.

The always-available ("uber") program takes only built-in SPIR-V: "Built-in artifacts only: an always-available program never compiles" (`r3ds/src/fast/backends/gfx_vulkan_shaders.cpp:437`). A vertex program not among the title's built-in artifacts is rejected: `else if (vertex.Spirv.empty()) unavailable = NativePicaUberUnavailable::VertexNotBuiltIn;` (`gfx_vulkan_shaders.cpp:443, 489`). The artifacts come from `TitleVertexArtifacts()` (`TriAevum: tools/oot3d/native_game_runtime/oot3d_native_pica_vulkan_bridge.cpp:13-14, 291`), backed upstream by an embedded pack of 8 vertex modules (`tools/oot3d/native_pica_frontend/oot3d_native_vertex_binaries.cpp` and `...provenance.json`).

ReTuned makes `TitleVertexArtifacts() { return {}; }` (`ReTuned: tools/native/apply_neutral_shaders.py:49-55`), deletes the pack (`:66-68`), and skips startup preparation when the family is empty ("Draw-time shader generation remains available; only the optional family prewarm is skipped", `:11-24`).

Draw path (`TriAevum: r3ds/src/fast/backends/gfx_vulkan_pica_draw.cpp`): new shader pair queued for background preparation (`:1745-1782`); specialised program not ready (`:1903-1911`); uber unavailable (`:1913-1968`); falls into "A draw with neither completes its specialized program here" (`:1895, 1970-1975`). `AdoptNativePicaProgram(..., true)` waits for or runs the compile inline (`gfx_vulkan_pica_pipelines.cpp:60-71`, `r3ds/src/fast/renderer3ds/pica_preparation_queue.cpp:58-77`), then `GetOrCreateNativePicaPipeline` creates the pipeline with blocking acquisition. New pipeline state on an already compiled program: background request returns Pending (`gfx_vulkan_pica_pipelines.cpp:249-256`), uber unavailable, then `CompleteOwnedPipeline` (`:157-161`, `nri_pica_pipeline_bridge.cpp:848-861`).

So ReTuned behaves as upstream's `complete` mode: upstream measured "`complete` waited 47 s in 136 draws (maximum 2.0 s), as `sync` did", empty cache, desktop (`TriAevum: docs/TRIAEVUM_STUTTERING_RESOLUTION_STRATEGY.md:1294-1296`).

Per-miss cost components:
1. GLSL to SPIR-V by shaderc at the performance level (`r3ds/src/fast/renderer/shaderc_compiler.cpp:167, 238`). ReTuned launches without `--pica-parametric-tev` (`ReTuned: tools/native/rom_setup.py:824-830`), so fragment programs are specialised per TEV config and miss the built-in fragment artifacts (`gfx_vulkan_shaders.cpp:372-385`, logged `TRIAEVUM_FRAGMENT_ARTIFACT_MISS`). Vertex and fragment compile sequentially in one task (`gfx_vulkan_pica_pipelines.cpp:31-58`).
2. Driver pipeline creation through NRI (`r3ds/src/fast/renderer3ds/nri_pica_pipeline_bridge.cpp:666-675`). Upstream Android numbers (`TriAevum: ports/android/SHADER_PREPARATION.md`, "Device Qualification"): 500 pipelines in 94.6 s empty-cache on Adreno 830 (about 0.19 s each) vs 0.98 s warm.

The shaderc/driver split of the ~0.5 s observed freeze is an estimate; no device timing exists. Not proven: whether Turnip lands in `hybrid` or is downgraded to `complete` for lack of graphics pipeline libraries (`gfx_vulkan_lifecycle.cpp:271-276`); outcome is the same either way for the unpatched build.

## 2. Finding 2: pipeline caches written only at shutdown (mechanism proven, Android consequence unproven)

- Both caches are loaded at start: Vulkan `r3ds/src/fast/backends/gfx_vulkan_device.cpp:471-506`, NRI `gfx_vulkan_lifecycle.cpp:253-261`.
- Only writer is `StorePipelineCache()` (`gfx_vulkan_device.cpp:508-637`); only caller is `Shutdown()` (`gfx_vulkan_lifecycle.cpp:635-648`). No periodic or on-pause store in either repo.
- ReTuned's lifecycle gate idles the GPU on `SDL_APP_WILLENTERBACKGROUND` but stores nothing (`ReTuned: tools/frontend/mobile_lifecycle.h:14`, `tools/frontend/apply_mobile_lifecycle.py:20, 31`). The activity kills the process in `onDestroy` when finishing (`ReTuned: tools/native/prepare_android_app.py:319-329`). Whether SDL's quit handshake lets native `Shutdown()` complete first cannot be shown statically.
- The SPIR-V cache differs: each compiled shader is written immediately (`r3ds/src/fast/renderer/spirv_cache.cpp:127-160`), if enabled (needs a cache directory and compiler fingerprint: `spirv_cache.h:39`, `shaderc_compiler.cpp:72-122`). ReTuned passes `--renderer-cache-directory <root>/cache` (`rom_setup.py:828`; consumed at `TriAevum: tools/oot3d/native_game_runtime/oot3d_native_game.cpp:65`, `gfx_vulkan_internal.h:87-98`).
- Prediction: after restart the hitch is shorter (no shaderc) but present (driver compile). If the hitch is completely unchanged after restart, the SPIR-V cache is also not working; the log would show "SPIR-V disk reuse disabled" (`gfx_vulkan_shaders.cpp:119-120`).
- Invalidation: pipeline cache rejected on driver version or pipeline-cache UUID change (`r3ds/src/fast/renderer3ds/vulkan_pipeline_cache_store.cpp:46-52`), so each Turnip swap starts cold. The SPIR-V cache is keyed by a fingerprint of the native library containing shaderc (`shaderc_compiler.cpp:72-122`), so each app update starts cold.

## 3. Finding 3: audio

PCM is pushed once per guest frame from the frame loop (`TriAevum: tools/oot3d/native_game_runtime/oot3d_native_a32_window_frame.cpp:1124-1130`). The SDL callback drains a ring buffer of about 250 ms (`ReTuned: tools/native/audio/SDLAudioPlayer.cpp:27-34`, `tools/native/audio/pcm_buffer.h:11-17`) and shares only a short device lock with the producer. Inline mode runs render commands on the guest thread; worker mode lets the guest get at most one frame ahead (`oot3d_native_render_command_stream.h:14-25`). A blocked renderer therefore starves the buffer. A consequence, not a separate cause.

## 4. Checked, not the cause

- Textures: native 3DS textures decoded and uploaded synchronously on first use (`r3ds/src/fast/backends/gfx_vulkan_pica_textures.cpp:536-566`), small, content-hashed in memory; custom packs load on a worker (`r3ds/src/fast/oot3d/azahar_texture_pack.cpp:528, 912`). Matches reports that texture packs make no difference.
- Driver loading: `adrenotools_open_libvulkan(..., ADRENOTOOLS_DRIVER_CUSTOM, ...)`, no redirect or env changes (`ReTuned: tools/native/android/driver_custom.cpp:5-11`, `driver_loader.cpp:27-44`).
- Hot path: per-draw cost on a hit is hashing and map lookups. Preparation worker priority is lowered on Windows only (`pica_preparation_queue.cpp:108-113`), so no priority inversion on Android.

## 5. Why the vertex family is title-derived and how B regenerates it

Upstream pipeline (proven by code): three vertex programs in two SHBIN files (`CmbVShader.shbin`, `profile.shbin`) are decompiled with the Citra/Azahar decompiler (`TriAevum: tools/renderer/tev_program/export_vertex_programs.cpp:15, 30`) into the checked-in `tools/oot3d/native_pica_frontend/oot3d_translated_vertex_programs.h`. `tools/renderer/tev_program/build_vertex_artifacts.cpp:27-28, 141-155` wraps each body, adds instrumented variants (typed temporal, surface), compiles with shaderc (Vulkan 1.1, performance level) into 8 SPIR-V modules plus 6 pass modules (counts in `oot3d_native_vertex_binaries.provenance.json`). Both provenance files say "Do not classify as title-neutral" / "Original SHBIN files are not distributed". `LICENSE_SCOPE.md:31` excludes "generated or translated title modules and decompiled title source" from the GPL grant, `:49` calls ROM-derived output "private user data". ReTuned deletes the header and pack and audits release binaries for their bytes (`apply_neutral_shaders.py:66-68`, `tools/native/audit_neutral_shaders.py`). (The report's reading, not legal advice: removal is deliberate; a fix must generate on the device from the user's ROM.)

Fit with the always-available programs (report section "B2. Does the device-generated vertex shader fit"; not to be confused with the later "First-session generation (B2)" section): yes by construction.
- `build_vertex_artifacts.cpp:137-140` asserts `translated.Source == reference.Source` ("offline/native vertex source mismatch"), so run-time generated text equals what upstream compiled.
- Interface is fixed by the wrapper: 16 `vec4` inputs at locations 0-15, outputs at locations 0-6, one uniform block at set 0 binding 0 (`oot3d_native_pica_shader_gen.cpp:1325-1342`); typed hooks decoded from program words, not from the removed table (`:1262-1322`).
- Startup pairs a fragment part with any vertex module whose outputs cover the fragment's inputs (`r3ds/include/fast/renderer3ds/pica_startup_programs.h:78-81, 102-113`). Runtime shaderc settings equal the builder's (`shaderc_compiler.cpp:119, 167`).
- Title-neutral fragment packs still ship (`pica_uber_fragment.spvpack`, `pica_native_fragment.spvpack`); no ReTuned script touches them.

Missing plumbing the patches add: (1) nothing kept the runtime-compiled vertex SPIR-V where `FindPicaVertexArtifact` (`gfx_vulkan_shaders.cpp:443`) can see it; (2) startup preparation never ran (empty-family guard `apply_neutral_shaders.py:11-24`; it would also throw on an empty family, `pica_startup_programs.h:95`); (3) linking an always-available program whose pipeline-library part is missing makes the part on the render thread (`r3ds/cmake/patches/nri_pipeline_libraries/GraphicsPipelineLibrariesVK.h:22-26, 281-284`), measured upstream at 3 to 5 s per large part on desktop. Enabling the path without prepared parts would be worse than today, hence the preparation screen.

## 6. Options A to E (report table)

| # | Fix | Helps | Effort | Risk |
|---|---|---|---|---|
| A | Periodic and on-background pipeline-cache writes | Repeats in later sessions; not first encounter | ~150 lines | Low |
| B | Rebuild vertex family on device (needs A) | Removes wait for covered draws from session 2 | Medium | Medium |
| C | Cheaper misses: shaderc at zero optimisation for runtime compiles, vertex and fragment in parallel | "perhaps a third to a half" per hitch (estimate) | Small | Low to medium |
| D | Journal created pipelines, recreate on background threads at boot | As A, plus no object-creation cost on warm start | Medium | Low to medium |
| E | Request a scene's shaders in its loading transition | Hides hitches behind loads | High | Medium |

Chosen: A (patch 1), B (patch 2), B2 / route (a) (patch 3). C needs the optimisation level folded into the compiler contract string (`shaderc_compiler.cpp:119`) or stale cache entries are reused. Routes for B: (b) learn at run time (chosen first; patch 2), (a) generate before first play (patch 3, same output file), (c) upstream's private capture corpus plus "Forge" device preparation (not usable: needs title-derived packs). Upstream `main` still accepts only built-in vertex artifacts and still stores caches only in `Shutdown()`; it adds `title_shader_preparation.h`, which documents this exact situation ("compiles every program its draws use during the session: no always-available program can be linked for its draws", lines 13-15). No Ocarina-ReTuned branch contains relevant work (the checked branches `android-frame-rate-fix` and `android-preview-0.9.2` are older than `main`).

## 7. Patch 1: `pipeline-cache-checkpoint.patch`

Applies to `508dc8e`. Files: `tools/frontend/apply_mobile_lifecycle.py`, `tools/native/apply_common_port.py` (registration), new `tools/native/apply_pipeline_cache_checkpoint.py`, new `tools/native/pipeline_cache_checkpoint.inc`.

- At each frame start (after the frame fence wait in `StartFrame`), if any pipeline was created since the last checkpoint and 30 s have passed, a short-lived thread reads both caches and replaces `pipeline_cache.bin` and `nri_pipeline_cache.bin` with the existing atomic writer.
- When the mobile lifecycle gate idles the GPU for backgrounding (`WaitForIdle`), it writes inline. The hook is installed from both scripts so run order does not matter.
- `Shutdown()` joins the checkpoint thread before the existing final store.
- Log: `RETUNED_PIPELINE_CACHE_CHECKPOINT nri_bytes=... vulkan_bytes=...` on stderr.
- Limits: relies on Vulkan pipeline caches being internally synchronised (default; upstream already shares the NRI cache across preparation threads; NRI source at `4b485316` was not read, assumed default flags). A kill mid-write can leave a `*.tmp` in the cache folder. The background write runs on the SDL-event-delivery thread and may take tens of ms for a large cache. Up to 30 s of new pipelines can be lost on a foreground hard kill.

## 8. Patch 2: `learned-vertex-family.patch`

Applies on top of patch 1 (both edit the same lines of `apply_common_port.py`); does not apply alone.

Files: `tools/native/vertex_family.h` (format and state; installed as `fast/renderer3ds/retuned_vertex_family.h`), `tools/native/vertex_family.inc` (five renderer methods included into `gfx_vulkan_shaders.cpp`), `tools/native/apply_vertex_family.py` (source edits, registered in `apply_common_port.py` before the neutral-shader step), `tools/native/apply_neutral_shaders.py` (drops the empty-family guard when the renderer has learned-family support; keeps it otherwise, e.g. Switch port), `tests/test_vertex_family.py`, `tests/vertex_family.cpp`, and two stub headers under `tests/vertex_family_stub/`.

Behaviour:
1. **Learn.** When the runtime compiles a vertex program (`PrepareNativePicaProgram`), its source identity and SPIR-V are added to the family file in the renderer cache folder.
2. **Load.** After device creation, if mode is hybrid and pipeline libraries are enabled.
3. **Prepare.** `PrepareNativePicaPrograms` uses the learned family when the title supplies none; the existing "Preparing the renderer / Programs N / M" screen holds the game until parts exist (`oot3d_native_a32_window_frame.cpp:410-428`). Startup preparation entry is `gfx_vulkan.cpp:482-530`. Learned preparation uses at most 2 threads on Android.
4. **Link.** `ResolveUberNativePicaProgram` falls back to the learned family for the vertex module, only if the fragment part was in this launch's finished preparation.

### 8.1 File format `retuned_vertex_family_v1.bin`

Little endian. From the header comment in `vertex_family.h`:

| Field | Size |
|---|---|
| magic `0x46565452` (bytes `RTVF`) | u32 |
| version = 1 | u32 |
| FNV-1a hash of the shaderc compiler contract string | u64 |
| program count | u32 |
| zero | u32 |
| per program: source id | u64 |
| per program: secondary hash | u64 |
| per program: source size | u64 |
| per program: SPIR-V word count | u32 |
| per program: zero | u32 |
| per program: SPIR-V words | u32 each |
| FNV-1a of all preceding bytes | u64 |

Limits in the header: max 32 programs (`kMaximumPrograms`), max `1024*1024` words per program (4 MiB), max file 64 MiB, min file 32 bytes, at least 5 words per program, first word must be the SPIR-V magic `0x07230203`. FNV-1a uses offset basis `1469598103934665603` and prime `1099511628211`. Anything unexpected reads as an empty family. (The report calls the "three-part source identity"; the header comment lists source id, secondary hash and source size, which I take to be those three parts.)

When full, the oldest loaded entry is evicted. Stale entries (different game revision or generator) never match because entries are keyed by source identity. A different shaderc changes the contract hash and the file is discarded. The SPIR-V is driver independent; the driver-specific cost lives in the pipeline caches, hence the dependency on patch 1.

### 8.2 Switches and fallbacks

- Kill switch: empty file `retuned_vertex_family.off` in the cache folder; or env `RETUNED_VERTEX_FAMILY=0` (the patch reads `RETUNED_VERTEX_FAMILY`; only `0` is documented in the report).
- Attempts file `retuned_vertex_family.attempts`, keyed per compiler and driver. `kMaximumAttempts = 3`: after three preparations that did not finish, the family is disabled for that pair (`state=disabled reason=preparation_unfinished`). Delete the file to retry.
- No file, bad file, wrong compiler, no pipeline libraries, non-hybrid mode: no change from stock. Part list cannot be built: `state=rejected`, no change.

### 8.3 Log lines (session 1/2 expectations)

`TRIAEVUM_SHADER_PREPARATION mode=hybrid ... libraries=1` (precondition); `RETUNED_VERTEX_FAMILY state=learned programs=N stored=1`; `state=loaded programs=N`, `state=preparing`, `TRIAEVUM_NATIVE_PROGRAM_PREPARATION_END parts=M failures=0 ns=T`, `state=prepared failures=0`; `TRIAEVUM_HYBRID_PREPARATION ... uber_draws=U completed_draws=C max_complete_ms=X` at clean exit (success: U > 0 and C, X far below an unpatched session); `uber_unavailable=a/b/c/d/e/f` where b (`VertexNotBuiltIn`) should fall to near zero.

## 9. Patch 3: `first-session-vertex-family.patch`

Applies after patches 1 and 2.

Files: `tools/native/vertex_family_seed_parse.h` (bounded RomFS walk for `*.shbin`, DVLB/DVLE decoding), `tools/native/vertex_family_seed.h` (builds base, temporal and surface vertex sources using the same functions draws use, hands them to the renderer), `tools/native/vertex_family.inc` and `apply_vertex_family.py` (two new interface methods `WantsRetunedVertexPrograms` and `SeedRetunedVertexPrograms`; the call in window setup before `PrepareNativePicaPrograms`), `tools/native/pipeline_cache_checkpoint.inc` (adds the stats line), `tests/test_vertex_family.py`, `tests/vertex_family_seed.cpp` (parser test on a synthetic image).

Where generation runs, and why (proven by code): the three programs live in `CmbVShader.shbin` and `profile.shbin` in the RomFS root (`TriAevum: tools/oot3d/decomp_support/metadata/romfs_manifest.json:3, 7`; `docs/TRIAEVUM_OOT3D_UBERSHADER_ANALYSIS.md:85`). Game preparation installs the user's RomFS image and records its path in the process manifest (`ReTuned: tools/native/rom_setup.py:641, 651`; read back at `TriAevum: tools/oot3d/native_game_runtime/oot3d_native_a32_process_image.cpp:112-114`). Android game preparation cannot call the host (Python with a bundled clang; module checked through `ctypes`: `ReTuned: tools/native/android/rom_preparation.py:77-80, 362-383`), whereas desktop preparation does run the host (`rom_setup.py:795`). The host already opens the RomFS at every launch before the renderer startup preparation to detect languages (`oot3d_native_a32_window_setup.cpp:108-112`) and holds the game behind the preparation screen (`oot3d_native_a32_window_frame.cpp:410-428`). Hence: generate in the host on first launch, immediately before startup preparation. Input sizes: 310 and 25 instruction words for the three programs; up to 12 shaderc compiles on first launch (upstream's family is 8 modules). Estimate for first-launch compile on an SD865: "a few seconds"; the line `state=seeded ... ms=` reports the real number.

Mechanism: the host passes only GLSL source text; the renderer compiles each source it has not recorded and stores it through patch 2's recorder in the same `retuned_vertex_family_v1.bin`, then uses the family in the same launch's startup preparation.

Invalidation: different game revision/region gives different SHBIN bytes, hence different source identities, generated and added next launch (old ones evicted when full). Different shaderc discards the file (regenerated next launch). Different driver: family file reused; pipeline parts re-prepared behind the screen; the attempts counter is per compiler and driver.

Pipeline parts cannot be prepared during Android game preparation (they need a Vulkan device on the selected Turnip driver inside the game process; upstream uses a separate desktop helper, "Forge", which ReTuned lacks). They are created on first launch behind the screen. Upstream desktop figures (RTX 3060, 6 cores; `TRIAEVUM_STUTTERING_RESOLUTION_STRATEGY.md:1533-1560`): 33.5 to 46 s empty cache for 39 to 41 parts (about 41 parts: `:1427`), about 5.6 s per large part, about 1 s with a warm cache. Phone guess: 2 to 10 minutes first launch, seconds after, provided patch 1 persisted the caches. Memory is unknown; upstream notes one desktop driver using tens of GB for these parts (`pica_vulkan_device_profile.h:73-78`).

Stats line, written with each cache checkpoint (the shutdown report is rarely reached on a phone):
`RETUNED_PREPARATION_STATS specialized_draws= uber_draws= completed_draws= complete_ms= max_complete_ms= uber_unavailable=a/b/c/d/e/f`.
Meaning of the six `uber_unavailable` slots (from the report): first = no parametric form (some waits are expected), second = `VertexNotBuiltIn`, third = built-in fragment pack out of step with this build's shader text. The report does not name slots 4 to 6 (reasons at `gfx_vulkan.h:559-567`).

Other seed log lines: `RETUNED_VERTEX_FAMILY state=generated binaries= rejected= sources=`, `state=not_generated reason=`, `state=seeded sources= compiled= failed= programs= ms=`, `state=seed_compile_failed reason=`.

## 9a. st2: `log-export.patch`

Applies after the three patches. Only `ReTuned: tools/native/android/StartupDiagnostics.java` changes (nested class `LogExport`, lines 241-370 at `1cb7eda`; called from `onCreate`, line 70). SDK levels from `TriAevum: ports/android/app/build.gradle.kts:10-14`: minSdk 29, targetSdk 35.

**stderr, not logcat (proven by code).** `InitializeAndroidGameHost()` changes directory to the external files dir and runs `freopen("logs/native-stdout.log", "w", stdout)` and `freopen("logs/native-stderr.log", "w", stderr)`, then sets stderr unbuffered and stdout line buffered (`TriAevum: ports/android/runtime/android_host.cpp`). `RETUNED_*` and `TRIAEVUM_*` lines written with `fprintf(stderr, ...)` therefore go to the file and not to logcat. Mode `"w"` truncates at every game start.

**Rotation.** In `Application.onCreate`, main process only (`:setup`, `:preparation`, `:drivers` and similar return earlier), `native-stderr.log` and `native-stdout.log` are renamed to `native-stderr-previous.log` and `native-stdout-previous.log`, replacing older ones (lines 250-254). This runs before any activity, so before the `freopen`. If the last process never started the game there is nothing to rename and the older `-previous` files stay; the "Last written" line in the export tells which session they are from.

| Trigger | Native logs used | Delay | Notes |
|---|---|---|---|
| Main process start | `*-previous.log` | none | Header also records the previous session's driver and Vulkan strings, read before `onCreate` clears them |
| Last visible activity stopped | current `*.log` | 1500 ms | Skipped if that activity is finishing or changing configuration (line 264). A second one in the same process deletes the first |

**File layout.** `Download/ReTuned/ReTuned-log-<yyyyMMdd-HHmmss>.txt`, UTF-8, device local time: header; `report()`; `===== RETUNED_PREPARATION_STATS =====` (lines filtered from the stderr tail); `===== native-stderr<suffix> =====`; `===== native-stdout<suffix> =====`; `===== logcat =====` (`logcat -d -v threadtime`; without `READ_LOGS` this returns only the app's own UID). stderr, stdout and logcat are each limited to the last 1 MiB, so a file is about 3 MiB plus the report at most. Early lines (`TRIAEVUM_NRI_GPL_CAPABILITY`, `TRIAEVUM_SHADER_PREPARATION`, `state=seeded`) drop out if stderr exceeds 1 MiB; use the raw file then.

**Write path.** `MediaStore.Downloads` insert with `IS_PENDING=1`, write, update to `IS_PENDING=0`; the row is deleted if either step throws. No storage permission is needed for an app's own rows on API 29+. If the process dies in between, a hidden pending item remains, which the system expires.

**Pruning.** Query `owner_package_name = <this package> AND relative_path = 'Download/ReTuned/' AND _display_name LIKE 'ReTuned-log-%'`, newest name first, delete from the sixth on. Other apps' and the user's own files cannot match the owner condition. Files left from before an uninstall lose their owner and are never pruned.

**Fallback.** If the MediaStore path throws, the same text is written to `Android/data/io.github.otpr26.ocarinaretuned/files/logs/ReTuned-log-*.txt`, newest five kept, with a warning under logcat tag `ReTunedLog`.

**Threading and failure.** The renames run on the main thread; reading, logcat and writing run on a `retuned-log` thread, one export at a time. `launched()`, `start()` and the thread body catch `Throwable`.

**Privacy.** The existing startup report leaves out raw exception messages; the export includes raw stderr, stdout and logcat, which may contain paths (the host logs its data directory through `SDL_Log`). The file is in shared storage and survives uninstall. No network code is involved. There is no switch to turn the export off.

**Known limits (code review, not observed on a device).**
- `RETUNED_PREPARATION_STATS` is only printed when pipelines were created since the last checkpoint (`pipeline_cache_checkpoint.inc`), so the last line can be older than the moment of export. `TRIAEVUM_HYBRID_PREPARATION` still needs a clean exit.
- Every main-process start exports, including restarts after a driver or randomizer change and launches where the game is never started (which export the same `-previous` logs again). Together with the background file that uses up the five slots in two to three sessions.
- Opening a screen that lives in another process (for example the driver picker) can count as "sent to background" and trigger an export.
- Swiping the app away within the 1.5 s delay loses the background file; the next launch covers that session.

## 10. Remaining hitches after B2 (report section B2.4)

Upstream's own desktop result for this design: `completed_draws=0`, about 51,000 draws on always-available programs, worst frame 4,905 ms down to 136 ms, about 2 s left on first entry to a large area from other causes (`TRIAEVUM_STUTTERING_RESOLUTION_STRATEGY.md:1687-1692`).

| # | Cause | Evidence |
|---|---|---|
| 1 | Draws the always-available programs cannot express fall back to a wait (no parametric pair, effect not covered, fragment not built in) | `oot3d_native_pica_vulkan_plan.cpp:309-343`; `gfx_vulkan.h:559-567` |
| 2 | Built-in fragment packs out of step with ReTuned's shader text silently disable the path for affected draws (happened upstream); shows as non-zero third `uber_unavailable` | `...STRATEGY.md:1662-1685` |
| 3 | First launch only: seed compiles then preparation screen | B2 sections |
| 4 | Linking an always-available pipeline per new state combination on the render thread (reported fast, not zero) | `gfx_vulkan_pica_draw.cpp:1927-1936` (`uber_acquire_ms`) |
| 5 | Background specialised compiles compete for CPU on a phone | `pica_preparation_queue.cpp:108-113` |
| 6 | Non-shader first-use work: texture decode/upload, first-use pass pipelines, game scene loading | `gfx_vulkan_pica_textures.cpp:536-566` |
| 7 | Generic programs cost more GPU and can differ by one colour step on a few pixels | upstream `title_shader_preparation.h:59-61` |

## 11. Verified / not verified

Verified (static, on a dev machine, no GPU, no game files):
- Patch 1: `git apply --check` on a clean `508dc8e` checkout. Modified `apply_common_port.apply()` ran twice on a copy of TriAevum `17218b0` (anchors unique, idempotent); background hook exercised with the lifecycle script's `WaitForIdle` text inserted after the checkpoint patch. New C++ passes `g++ -std=c++20 -fsyntax-only` against stand-in declarations copied from the pinned headers.
- Patch 2: `git apply --check` and `git apply` of patches 1 then 2. Patched `apply()` ran twice on a fresh TriAevum `17218b0` copy; resulting `PrepareNativePicaPrograms`, guard and hook sites read back. `vertex_family.h` compiles against the real pinned headers and passes a round-trip and rejection test (wrong compiler, corrupted, truncated, missing). `vertex_family.inc` passes `-fsyntax-only` with stand-in class declarations and the real header. The new unit test plus the existing `test_neutral_shaders` and `test_vulkan_texture_upload` pass.
- Patch 3: three patches apply in order (`git apply --check`, then `git apply`). Fully patched `apply()` ran twice on a fresh TriAevum copy. The seed header compiles with no errors or warnings against the real engine headers. End-to-end on synthetic data (`e2e-synthetic-test.cpp`): a made-up RomFS image with a made-up three-instruction shader binary through RomFS walk, DVLB/DVLE decode, the real generator, the real Citra-derived decompiler and the real instrumentation code; sources stored in the family file, loaded back, found by `FindPicaVertexArtifact`. Passes. Four unit tests pass in total (two new, plus the existing neutral-shader and texture-upload tests). Both renderer `.inc` files pass the syntax check against stand-ins.
- The reverse apply order of patch 1 (lifecycle script first) was read through, not run.
- st1 and st2 APKs: CI runs succeeded, so the real sources compile and package. The st2 APK's SHA-256 was recomputed on the delivered file, and the signing certificate read from both APKs is the same (`1df7dcc083788bfc23d2c6f94663a5d0e404d1faa1f189fc12a57daa9c497292`), so st2 should update st1 in place.
- `log-export.patch`: independent code review only.

**NOT verified:**
- A desktop build of the real renderer. (The Android build was done by CI after the static checks above.)
- shaderc compile of the generated sources (no shaderc in the test environment).
- Any run with a GPU, any run on a device, including the signed APK. It was built by CI but never installed.
- Use of the real SHBIN files. That generated sources match what draws request rests on upstream's builder doing the same steps (`build_vertex_artifacts.cpp:86-155`), not on a run.
- Whether Turnip exposes `VK_EXT_graphics_pipeline_library` (`pica_vulkan_device_profile.h:57-69`) and lands in `hybrid`; whether the hybrid path has ever run on Android (upstream's Android qualification, 2026-09-10, predates hybrid, 2026-10-02, so no evidence was found).
- First-launch preparation time and memory on a phone (the 2 to 10 minute figure is a guess).
- Whether the 2-thread cap is enough to avoid out-of-memory kills.
- Whether the Android activity's `Shutdown()` is reached on exit (finding 2's consequence).
- The log export on any Android version: that the file appears, that pruning works, that the 1.5 s delay is long enough.
- That `native-stderr.log` is redirected at run time as the pinned source says (`TriAevum: ports/android/runtime/android_host.cpp`; package id from `ReTuned: tools/native/prepare_android_app.py:150-151`).
- NRI source at `4b485316` was not read.
- Newer TriAevum commits beyond `672d13f` were not checked for an upstream fix (e.g. the planned "preparation journal").

## 12. Device test plan (Retroid Pocket Flip 2)

Paths under `Android/data/io.github.otpr26.ocarinaretuned/files/` (inferred from source). `logs/native-stderr.log` is rewritten each time the game starts. In st2 the last session's copy is kept as `logs/native-stderr-previous.log` from the next launch on, and the export makes copying unnecessary: after each run press Home, wait a few seconds, and take the newest `Download/ReTuned/ReTuned-log-*.txt` (or relaunch and take the newest). Do this after every run, since only five files are kept. The stock app (step 0) and st1 have no export: copy the raw file, over USB from a PC if the file manager cannot open `Android/data`.

**Step 0: stock v1.0.0, no build.**
1. Launch, play two minutes through a new area, leave the app as you normally would.
2. Copy `logs/native-stderr.log`; note the Turnip version.
3. Read: `TRIAEVUM_NRI_GPL_CAPABILITY supported=1 ... enabled=1` (pipeline libraries active) and `TRIAEVUM_SHADER_PREPARATION mode=hybrid ... libraries=1`. If `supported=0` or `mode=complete`: stop. B and B2 cannot help on that driver; try another Turnip build and repeat.
4. Check whether `cache/nri_pipeline_cache.bin` exists and its timestamp moved. If not, caches are not saved (finding 2).

**Step 1: install st2** (or build it, section 13). It installs over st1. Over the official app it does not: back up `saves/`, then uninstall that first, or use a separate device profile.

**Step 2: baseline, feature off (same APK).** Close the app. In `cache/` delete `nri_pipeline_cache.bin`, `pipeline_cache.bin`, the `spirv-v2` folder, `retuned_vertex_family_v1.bin`, `retuned_vertex_family.attempts`. Do not touch `saves/`. Create an empty `cache/retuned_vertex_family.off`. Launch, play a fixed route for about 5 minutes (e.g. new file, Kokiri Forest, Deku Tree entrance; or load a save and walk Hyrule Field to Kakariko). Note each freeze and music drop. Expect `RETUNED_VERTEX_FAMILY state=off`. Record the last `RETUNED_PREPARATION_STATS` line (`completed_draws`, `complete_ms`, `max_complete_ms`).

**Step 3: first launch, feature on.** Close the app; delete the off file and the same cache files. Launch; expect a pause then "Preparing the renderer, Programs N / M"; time it with a stopwatch, keep the device awake and the app foregrounded. Play the same route. Expect, in order: `state=loaded programs=0`; `state=generated binaries=2 rejected=0 sources=8` (counts may differ); `state=seeded ... compiled=8 failed=0 ... ms=`; `state=preparing ... attempt=1`; `TRIAEVUM_NATIVE_PROGRAM_PREPARATION_END parts=M failures=0 ... ns=`; `state=prepared failures=0`; `RETUNED_PREPARATION_STATS ... uber_draws=` > 0 with `completed_draws` and `max_complete_ms` far below step 2; `RETUNED_PIPELINE_CACHE_CHECKPOINT nri_bytes=` > 0. Success: step 2's freezes gone or one frame, no music drops, `completed_draws` near zero.

**Step 4: second launch, nothing deleted.** Expect `state=loaded programs=8`, `state=seeded ... compiled=0`, preparation in seconds instead of minutes, and a new area behaving like step 3.

Failure reading:

| Log | Meaning | Action |
|---|---|---|
| `uber_draws=0` and second `uber_unavailable` high | Generated vertex sources are not what draws request | Report the `state=generated` and `state=seeded` lines |
| Third `uber_unavailable` high | Built-in fragment packs do not match this build's shader text | Needs the packs regenerated in the build |
| First `uber_unavailable` high | Those materials have no parametric form | Expected for some; they wait as before |
| `state=disabled reason=preparation_unfinished` | Preparation interrupted three times | Delete `cache/retuned_vertex_family.attempts` to retry; if it recurs, note memory and time |
| App closes during "Preparing the renderer" | Probably memory | Note it; create `retuned_vertex_family.off` to revert |
| Corruption only while new things appear | Always-available programs misrender on this driver | Create `.off`, report Turnip version |

Record: Turnip version; preparation time on first and second launch; `seeded ms`; the last `RETUNED_PREPARATION_STATS` line of steps 2, 3, 4; freezes and music drops per step; any crash or corruption. A 60 fps screen recording of the same route in steps 2 and 3 is the simplest frame-time evidence.

Other `TRIAEVUM_*` lines to read (from the report's table): `TRIAEVUM_FRAGMENT_ARTIFACT_MISS` (one runtime shaderc compile each); `TRIAEVUM_HYBRID_PREPARATION` (written at clean exit); `TRIAEVUM_NRI_PIPELINE_CACHE` / `..._STORE result=stored` (only if shutdown ran). `cache/spirv-v2/*.spvc` growing shows the SPIR-V cache works.

Experiment only, untested with ReTuned: `"--pica-parametric-tev"` in the `arguments` array of `native-launch.json` (back up first). Upstream: cold walk from 73 to 28 runtime compiles and 136 to 107 pipelines, roughly 50 percent more frame time on desktop (`...STRATEGY.md:1224-1238`). Reduces hitches, does not remove them, may misrender or fail to start.

## 13. Build recipe, CI state and exact commands

**Reproduce the patch check** (from RESUME.md):
```
git clone --depth 1 https://github.com/OTPR26/Ocarina-ReTuned.git   # main = 508dc8e
git init triaevum && cd triaevum && git remote add origin https://github.com/coccofresco/TriAevum.git
git fetch --depth 1 origin 17218b0cfdb944645bb5cde5249f313dca7e53ce && git checkout FETCH_HEAD
cd Ocarina-ReTuned && git apply ../pipeline-cache-checkpoint.patch && git apply ../learned-vertex-family.patch && git apply ../first-session-vertex-family.patch
python3 -m unittest tests.test_vertex_family tests.test_neutral_shaders
python3 -c "import sys; sys.path[:0]=['tools/native','tools/reframed']; from apply_common_port import apply; apply('<triaevum copy>')"
```
(As written in RESUME.md; the clone and the TriAevum checkout are separate directories, the apply and test commands are run in the Ocarina-ReTuned clone. Patch order matters.)

**Rebuild the end-to-end synthetic test** (after applying the scripts to a TriAevum `17218b0` copy at `$R`, spdlog v1.14.1 headers cloned to `$S`):
```
cd $R/tools/oot3d/native_game_runtime && g++ -std=c++20 -O1 -w -I. -I../native_pica_frontend -I$R/runtime/three_ds_recomp/include -I$R/tools/oot3d/renderer_integration/include -I$R/tools/oot3d/renderer_integration -I$R/tools/triaevum_release/vendor/include -I$R/tools/oot3d/third_party/azahar_pica -I$S/include e2e-synthetic-test.cpp ../native_pica_frontend/oot3d_native_pica_shader_gen.cpp $R/tools/oot3d/third_party/azahar_pica/video_core/shader/generator/glsl_shader_decompiler.cpp $R/runtime/three_ds_recomp/src/fast/oot3d/pica_rigid_motion.cpp $R/runtime/three_ds_recomp/src/fast/renderer3ds/pica_vertex_surface.cpp -o e2e && ./e2e /tmp/out
```

**CI build of the signed test APK** (RESUME.md, 2026-12-29). Fork `andrewjose/ocarina-retuned`, branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818` (= main `508dc8e` + 3 patches + `remaining-hosts.yml` `game-patch` condition relaxed; the upstream repo guard in that workflow was relaxed in the fork so it runs there). Do not push more commits while runs are in progress: the provenance check needs host, guest and candidate revisions to match.

st1 runs:

| Step | Workflow | Run id | Result |
|---|---|---|---|
| Host | `android-native-host.yml` ("Android native host", up to ~2 h) | 52568256948 | OK |
| Game patch | `remaining-hosts.yml` ("Host components - game-patch", ~15 min) | 52568283281 | OK |
| App | `android-native-app.yml` ("Android native app"), dispatched with `host_run=52568256948 host_revision=ed70ac3f23ea3b6bd3df3da346b1c048e8003818 guest_run=52568283281` | 52572375372 | OK |
| Sign | `sign-apk.yml` (workflow on the fork's `main`) | 52574192593 | OK |

The app workflow produces artifact `Ocarina-ReTuned-Native-Android-APK-<sha>`; signing produced `Ocarina-ReTuned-stutterfix-signed`. Signing key: Andrew's own release key (kept out of git), via fork secrets `KEYSTORE_B64`, `KEYSTORE_PASSWORD`, `KEY_ALIAS`; certificate SHA-256 `1df7dcc083788bfc23d2c6f94663a5d0e404d1faa1f189fc12a57daa9c497292`. (The report refers to hosted-build rules in `documentation/Hosted-builds.md` and to local signing for the original plan; the actual build signed in CI.) `sign-apk.yml` (added to the fork's `main`, commit 9e69a05; GitHub only dispatches workflows present on the default branch) takes input `app_run`, downloads the artifact `Ocarina-ReTuned-Native-Android-APK-*` of that run, runs `zipalign -p 4`, signs with `apksigner` using the three secrets (keystore decoded from `KEYSTORE_B64`, removed afterwards), verifies, prints the certificate and SHA-256, and uploads `Ocarina-ReTuned-stutterfix-signed`. The only change to `remaining-hosts.yml` is the `game-patch` job condition: `if: github.repository == 'OTPR26/Ocarina-ReTuned' && inputs.platform == 'game-patch'` became `if: inputs.platform == 'game-patch'`; the other two guards in that file are untouched. The cloud sandbox cannot download the artifact (storage host blocked), so fetch it with `gh run download <sign run id> -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed` from WSL.

**st2 build (shortcut, no native rebuild).** `android-native-app.yml` accepts a host and game-patch run from an earlier revision if `git diff --name-only <their revision> <candidate>` contains only whitelisted files. `StartupDiagnostics.java` is in that whitelist (`packaging_only`), so only the last two workflows ran:

| Step | Workflow | Run id | Result |
|---|---|---|---|
| Host | reused from st1 (`ed70ac3`) | 52568256948 | reused |
| Game patch | reused from st1 (`ed70ac3`) | 52568283281 | reused |
| App | `android-native-app.yml`, ref `stutter-patches-st2` at `1cb7eda`, `host_run=52568256948 host_revision=ed70ac3f23ea3b6bd3df3da346b1c048e8003818 guest_run=52568283281` | 52578165450 | OK (~3 min) |
| Sign | `sign-apk.yml`, ref `main`, `app_run=52578165450` | 52578702496 | OK |

APK SHA-256 `69577d68286b0e299927ebc218f35b66e52dde53a79d03b36059ff8a0da1afc2`. Version name and code are unchanged (1.0.0 / 32).

**Do not dispatch the shortcut from a commit that contains `docs/`.** `docs/*` is not in the whitelist, so the provenance step would fail. For a next build that only touches whitelisted files, branch from `1cb7eda` and add docs after the build; otherwise run the full host and game-patch builds.

Fetch the signed APK (st1 run id shown; for st2 use 52578702496) (WSL; the cloud session could not download it because the blob host was blocked):
```
cd "/mnt/e/Projects/Ocarina ReTuned Stutter Study/builds" && gh run download 52574192593 -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed
```
Check runs: `gh api "repos/andrewjose/ocarina-retuned/actions/runs?branch=stutter-patches"`.

Install note: the signature differs from the official app, so the official app must be uninstalled first, which loses its app data; back up `saves/` first. st2 over st1 needs no uninstall (same certificate).

## 14. Known issues and risks

- Entirely unproven on hardware; benefit is a hypothesis until the log lines in section 12 are read.
- Hybrid mode may never have run on Android upstream.
- Preparation time and memory on a phone unknown; may be killed (mitigated by the three-attempt auto-disable and `.off` switch).
- Patch 1: up to 30 s of new pipelines lost on a foreground hard kill; stray `*.tmp` possible; backgrounding write on the SDL event thread.
- Patch 2 and 3 do not apply without their predecessors; the reverse apply order of patch 1 vs the lifecycle script was not run.
- Generic-program rendering may differ by one colour step on a few pixels; costs more GPU until specialised programs are ready.
- Draws outside the uber path's coverage still wait (section 10).
- Every Turnip driver swap invalidates the pipeline cache and repeats the preparation screen; every app update (new shaderc fingerprint) discards the SPIR-V cache and the family file.
- The seed headers adapt logic from upstream's `build_vertex_artifacts.cpp` and are marked GPL-3.0-or-later like upstream (a note for the maintainer, not legal advice).
- Log export (st2): untested on a device; raw logs in a shared folder; 1 MiB tail; five-file limit (section 9a).
- Nothing has been sent upstream: no issue, PR or comment; maintainer not contacted.

## 15. Dead ends

- Putting upstream's vertex pack back: undoes ReTuned's deliberate non-redistribution decision.
- Preparing pipeline parts during Android game preparation: impossible, needs a Vulkan device on the selected Turnip driver inside the game process; upstream's "Forge" helper is not available to ReTuned.
- Generating the family inside Android's Python preparation stage: it cannot run the host (Python plus bundled clang only).
- Route (c), upstream's private capture corpus: depends on title-derived packs.
- Fetching issue #56: rate-limited; symptom taken from the brief.
- Texture, driver loader and hot-path explanations: checked, ruled out (section 4).
- Collecting the test evidence with logcat alone: the engine's lines go to the redirected stderr file, not logcat (section 9a).
