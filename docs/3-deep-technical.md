# Ocarina ReTuned stutter fix: deep technical documentation

Level 3 of 3, for graphics developers and reverse engineers. Other levels: [1-overview.md](1-overview.md), [2-engineer.md](2-engineer.md).

Sourcing: for st1 and st2 (sections 1 to 9a), every address, line reference and number is taken from `REPORT.md`, `RESUME.md` or the patches in the study folder on Andrew's PC (`E:\Projects\Ocarina ReTuned Stutter Study\`). Line references there are the report's, against the pinned commits below, and were not re-verified against the upstream trees. Sections 9b (st3) and 9c (st4) are written from this repository's sources and commit messages; their engine line numbers are omitted because the edits are anchored on text, not on lines.

**Status.** st1 was run once on a Snapdragon 865 handheld with the TurnipZ driver: no improvement, stutter remained, no preparation noticed, possibly new audio crackle; **no log exists**. st2 was never run. **st3 (section 9b) was run once, on 2026-12-29, on a Retroid Pocket Flip 2 with TurnipZ v0.5.0: no change.** As Andrew reported it from the exported log, the stalls remained and neither async mode nor the vertex family turned on (`reason=no_owned_draws`, no pipeline libraries; section 9c.0). **st4 (this branch, section 9c) makes async mode work without the part that was missing. CI built and signed it on 2026-12-29 (runs in [RESUME.md](RESUME.md)); it has not been run on a device.** See "Verified / not verified".

## 0. Identity

| Item | Value |
|---|---|
| Patch base | OTPR26/Ocarina-ReTuned `main` `508dc8e9cc57509595b92df9ace8d37ce731489a` (2026-12-21, v1.0.0). A patch-script set (`tools/native/apply_*.py`, `tools/frontend/`), not a source tree |
| Runtime/renderer patched | coccofresco/TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce` (pinned in `resources/source-pins.json`, confirmed by `tools/native/upstream/runtime-safety.json`) |
| Also read | TriAevum `main` `672d13f15cb336bc7651c861d23cf45924a9f936` (2026-11-12): no upstream fix |
| Fork | `github.com/andrewjose/Ocarina-ReTuned`, branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818` = main `508dc8e` + 3 patches + `remaining-hosts.yml` game-patch condition relaxed |
| st2 | branch `stutter-patches-st2`, build commit `1cb7eda36c5908d5f5e3edf49cc44f0c5f8fb44b` = `ed70ac3` + `log-export.patch` (one file, `tools/native/android/StartupDiagnostics.java`, +132 lines). Later commits on the branch are docs only |
| st3 | local commits on top of the st2 branch (`63acd9a`): eleven commits `6578354`..`bed39c8`, then `52676b8` "Make the test switches conclusive", then docs, then `60b513b` (a test fix), which is the build commit. Branch `stutter-review-st3`. Runs: host 52616903981, game-patch 52616907800, app 52619728737, sign 52620203455. Signed APK SHA-256 `dca072a6d5f97f39f474b9899263d23b55b0c9761ca13be89347617248fc98c4`, certificate SHA-256 `1df7dcc083788bfc23d2c6f94663a5d0e404d1faa1f189fc12a57daa9c497292` (same as st1 and st2). Run once on a device (9c.0) |
| st4 | branch `stutter-st4`: `18b08fd` "Skip draws until ready on the plain Vulkan path too" and `bdfa2e5` "Draw at once what a warm cache holds, space late waits, leave quickly" on top of st3's `389412d`. Build commit `bdfa2e54dc861fda1851087b3321b912564d6888`; later commits are docs only. Runs and APK hash: [RESUME.md](RESUME.md) |
| Test artifact | `Ocarina-ReTuned-stutterfix-signed` (`Ocarina-ReTuned-stutterfix-signed.apk`). st1 and st3 were each installed and run once; st2 never. st2 SHA-256 `69577d68286b0e299927ebc218f35b66e52dde53a79d03b36059ff8a0da1afc2`; st1 SHA-256 `71462774c5d5a8542c1a63bb335f0bc2b662c09ca10fc04e94d7eb8c4534b212` |
| Target device | Retroid Pocket Flip 2 (Snapdragon 865 / Adreno 650) with the TurnipZ driver, v0.5.0 at the st3 run; package `io.github.otpr26.ocarinaretuned` |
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

The shaderc/driver split of the ~0.5 s observed freeze is an estimate; no device timing exists. Not proven: whether Turnip lands in `hybrid` or is downgraded to `complete` for lack of graphics pipeline libraries (`gfx_vulkan_lifecycle.cpp:271-276`); outcome is the same either way for the unpatched build. (The st3 field report, section 9c.0, says no pipeline libraries on TurnipZ v0.5.0, so `complete`.)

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
- Hot path: per-draw cost on a hit is hashing and map lookups. Preparation worker priority is lowered on Windows only (`pica_preparation_queue.cpp:108-113`), so no priority inversion on Android. (st3 lowers it on Android too, section 9b.3; a draw that still blocks then waits for a nice-8 thread, which is acceptable only because async mode makes such waits the exception.)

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
- **st3 timing** (`tools/native/pipeline_cache_schedule.h`, `Retuned::CheckpointSchedule`): `kInterval` 120 s between writes, and only once no pipeline was created for `kQuiet` 5 s, but never later than `kLatest` 300 s after unsaved pipelines appeared. A check that finds nothing new does not restart the interval. The forced write on backgrounding is unchanged. The checkpoint thread lowers its priority like the preparation threads, and the log line gains `ms=`.
- Limits: relies on Vulkan pipeline caches being internally synchronised (default; upstream already shares the NRI cache across preparation threads; NRI source at `4b485316` was not read, assumed default flags). A kill mid-write can leave a `*.tmp` in the cache folder. The background write runs on the SDL-event-delivery thread and may take tens of ms for a large cache. Up to 30 s of new pipelines could be lost on a foreground hard kill in st1 and st2; with st3's schedule up to 5 minutes.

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

- Kill switch: empty file `retuned_vertex_family.off` in the cache folder (st3: also the "Prepare shaders on first launch" test option, section 9b.5); or env `RETUNED_VERTEX_FAMILY=0` (the patch reads `RETUNED_VERTEX_FAMILY`; only `0` is documented in the report).
- Attempts file, keyed per compiler and driver (`<hash of compiler contract>-<vendorID>-<deviceID>-<driverVersion>`), content `<count> <key>`.
  - st1 and st2: `retuned_vertex_family.attempts`, `kMaximumAttempts = 3`; a run with a failed part also left its count standing.
  - st3: `retuned_vertex_family_v2.attempts`, `kMaximumAttempts = 5`. The count is incremented when a preparation begins and the file is removed when one reaches its end, whatever its parts' results, so it counts only runs cut short. A failed part is excluded from what draws may link (`state=part_failed`). At the limit: `state=disabled reason=preparation_unfinished attempts=N`, then `state=off reason=attempts`. Setting the test option either way deletes the file; the one-shot cache clear deletes both names.
- No file, bad file, wrong compiler, no pipeline libraries, non-hybrid mode: no change from stock. Part list cannot be built: `state=rejected`, no change.

### 8.3 Log lines (session 1/2 expectations)

`TRIAEVUM_SHADER_PREPARATION mode=hybrid ... libraries=1` (precondition); `RETUNED_VERTEX_FAMILY state=learned programs=N stored=1`; `state=loaded programs=N attempts=K` (st3 adds `attempts`), `state=preparing`, `TRIAEVUM_NATIVE_PROGRAM_PREPARATION_END parts=M failures=0 ns=T`, `state=prepared failures=0`; `TRIAEVUM_HYBRID_PREPARATION ... uber_draws=U completed_draws=C max_complete_ms=X` at clean exit (success: U > 0 and C, X far below an unpatched session); `uber_unavailable=a/b/c/d/e/f` where b (`VertexNotBuiltIn`) should fall to near zero.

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

## 9a. st2: `log-export.patch` (reworked in st3)

The paragraphs below describe the export as of st3 (`a5d1dc6`); where st2 differed it says so. Line numbers are st2's (`1cb7eda`). Only `ReTuned: tools/native/android/StartupDiagnostics.java` changes (nested class `LogExport`, lines 241-370 at `1cb7eda`; called from `onCreate`, line 70). SDK levels from `TriAevum: ports/android/app/build.gradle.kts:10-14`: minSdk 29, targetSdk 35.

**stderr, not logcat (proven by code).** `InitializeAndroidGameHost()` changes directory to the external files dir and runs `freopen("logs/native-stdout.log", "w", stdout)` and `freopen("logs/native-stderr.log", "w", stderr)`, then sets stderr unbuffered and stdout line buffered (`TriAevum: ports/android/runtime/android_host.cpp`). `RETUNED_*` and `TRIAEVUM_*` lines written with `fprintf(stderr, ...)` therefore go to the file and not to logcat. Mode `"w"` truncates at every game start.

**Rotation.** In `Application.onCreate`, main process only (`:setup`, `:preparation`, `:drivers` and similar return earlier), `native-stderr.log` and `native-stdout.log` are renamed to `native-stderr-previous.log` and `native-stdout-previous.log`, replacing older ones (lines 250-254). This runs before any activity, so before the `freopen`. If the last process never started the game there is nothing to rename and the older `-previous` files stay; the "Last written" line in the export tells which session they are from.

| Trigger | Native logs used | Delay | Notes |
|---|---|---|---|
| Main process start | `*-previous.log` | none | Header also records the previous session's driver and Vulkan strings, read before `onCreate` clears them |
| Last visible activity stopped | current `*.log` | 1500 ms | Skipped if that activity is finishing or changing configuration (line 264). A second one in the same process deletes the first |

**File layout (st3).** `Download/ReTuned/ReTuned-log-<yyyyMMdd-HHmmss>.txt`, UTF-8, device local time, written straight to the output stream:

1. header and `report()`;
2. `===== KEY LINES (first 150 and last 250 per log) =====`: lines of the native logs that start with `RETUNED_`, `TRIAEVUM_VULKAN_DEVICE`, `TRIAEVUM_NRI_GPL_CAPABILITY`, `TRIAEVUM_NRI_GPL_ABI`, `TRIAEVUM_NRI_PIPELINE_LIBRARIES`, `TRIAEVUM_NRI_PIPELINE_CREATE_FAILED`, `TRIAEVUM_PIPELINE_PREPARE_THREADS`, `TRIAEVUM_SHADER_PREPARATION`, `TRIAEVUM_NATIVE_PROGRAM_PREPARATION`, `TRIAEVUM_INITIAL_PREPARATION`, `TRIAEVUM_HYBRID_PREPARATION`, `TRIAEVUM_PASS_ARTIFACT_MISS` (and the rest of the `KEYS` array in `LogExport`); `KEY_FIRST = 150` and `KEY_LAST = 250` per log with the number left out in between, each line cut at `KEY_WIDTH = 2048`;
3. `===== native-stderr<suffix> =====` and `===== native-stdout<suffix> =====`: each log is read once, as bytes. Up to `HEAD + TAIL` (256 KiB + 1 MiB) it is copied whole; a larger one keeps both ends, cut on line ends, with the omitted byte count marked;
4. `===== logcat =====` last (`logcat -d -v threadtime`; without `READ_LOGS` only the app's own UID), limited to 4000 lines and 1 MiB, and the process is stopped after 5 s.

Every new `RETUNED_*` line of st3 is therefore in KEY LINES without further changes. st2 instead kept only the last 1 MiB of each log and summarised only `RETUNED_PREPARATION_STATS`, so early lines (`TRIAEVUM_NRI_GPL_CAPABILITY`, `TRIAEVUM_SHADER_PREPARATION`, `state=seeded`) dropped out of long sessions.

The launch export waits 0.5 s (so the report includes how the previous session ended) and is skipped when the previous session's logs and failure text are the same as at the last launch export (`STAMP = "log_export_stamp"`).

**Write path.** `MediaStore.Downloads` insert with `IS_PENDING=1`, write, update to `IS_PENDING=0`; the row is deleted if either step throws. No storage permission is needed for an app's own rows on API 29+. If the process dies in between, a hidden pending item remains, which the system expires.

**Pruning.** Query `owner_package_name = <this package> AND relative_path = 'Download/ReTuned/' AND _display_name LIKE 'ReTuned-log-%'`, newest name first, delete from the thirteenth on (`KEEP = 12`; st2: sixth). Other apps' and the user's own files cannot match the owner condition. Files left from before an uninstall lose their owner and are never pruned.

**Fallback.** If the MediaStore path throws, the same text is written to `Android/data/io.github.otpr26.ocarinaretuned/files/logs/ReTuned-log-*.txt`, newest `KEEP` kept, with a warning under logcat tag `ReTunedLog`.

**Threading and failure.** The renames run on the main thread; reading, logcat and writing run on a `retuned-log` thread, one export at a time. `launched()`, `start()` and the thread body catch `Throwable`.

**Privacy.** The existing startup report leaves out raw exception messages; the export includes raw stderr, stdout and logcat, which may contain paths (the host logs its data directory through `SDL_Log`). The file is in shared storage and survives uninstall. No network code is involved. There is no switch to turn the export off.

**Known limits (code review, not observed on a device).**
- `RETUNED_PREPARATION_STATS` is only printed when pipelines were created since the last checkpoint (`pipeline_cache_checkpoint.inc`), so the last line can be older than the moment of export. `TRIAEVUM_HYBRID_PREPARATION` still needs a clean exit.
- st2: every main-process start exported, including launches where the game is never started, which used up its five slots in two to three sessions. st3 skips an unchanged launch export and keeps 12.
- Opening a screen that lives in another process (for example the driver picker) can count as "sent to background" and trigger an export.
- Swiping the app away within the 1.5 s delay loses the background file; the next launch covers that session.

## 9b. st3

Thirteen commits on top of st2. All renderer state added is in members of `GfxRenderingAPIVulkan` prefixed `mRetuned`; all policy that can live without renderer types is in a header with a unit test.

| Commit | Subject | Main files (`ReTuned: tools/native/` unless noted) |
|---|---|---|
| `6578354` | Show and explain shader preparation | `vertex_family.h/.inc`, `vertex_family_note.inc`, `apply_vertex_family.py` |
| `d2c8a48` | Compile shaders in the background and skip the draw until ready | `async_shaders.h/.inc`, `apply_async_shaders.py` |
| `d986c31` | Measure frames, shader waits and audio underruns | `frame_stats.h/.inc`, `apply_frame_stats.py` |
| `8c0799a` | Keep background shader and cache work away from game and audio threads | `pipeline_cache_schedule.h`, `apply_pipeline_cache_checkpoint.py` |
| `c852ac9` | Add test switches to the settings panel | `tools/frontend/test_switches.h`, `panel_draw.cpp.inc` |
| `a5d1dc6` | Keep startup lines and key results in the exported log | `android/StartupDiagnostics.java` (section 9a) |
| `158a498` | Optional: build the game code on the device at -O2 | `android/rom_preparation.py` |
| `ddd71a8` | Tune the engine build for Cortex-A76 class cores | `.github/workflows/android-native-host.yml` |
| `c072633` | Optional: keep game and render threads on the fast cores | `android/big_cores.h`, `apply_big_cores.py` |
| `ebdc1c3` | Skip once and cross-fade when the audio ring overflows | `audio/pcm_buffer.h` |
| `bed39c8` | Log overflows, late device callbacks, clipping and audio rates | `audio/SDLAudioPlayer.cpp`, `frame_stats.h` |
| `52676b8` | Make the test switches conclusive | `shader_cache_clear.h`, `apply_shader_cache_clear.py`, `test_switches.h`, `frame_stats.*`, `async_shaders.*` |
| (next) | Update the docs for st3 | `docs/` |

### 9b.0 Why: the st1 run

One run, Snapdragon 865, TurnipZ: no improvement, stutter as before, no preparation noticed, possibly new audio crackle, no log. Leading explanations, **none proven**:

1. *Preparation unseen.* While `RetunedFrontend::StartupVisible`, `RunFrame` returns before `preparationScreen` is consulted (`oot3d_native_a32_window_frame.cpp`, the `NativeFrontendEnabled && StartupVisible` branch precedes `HoldsGuest`). The learned family's parts are prepared by threads started in window setup, so the work would run behind the start menu, and st1 drew nothing about it. Whether it had finished when play began is unknown; `RetunedUberPartsPrepared` refuses to link a learned-family program until `mStartupPreparedParts >= mStartupParts`, so draws before that point wait exactly as without a family.
2. *Disabled by its own counter.* st1's limit was 3 and its count also stood after a run with a failed part.
3. *Off or empty.* `LoadRetunedVertexFamily` returns early for mode other than hybrid/uber, no pipeline libraries, no cache directory, no compiler identity; the seed can produce nothing; the part list can be rejected. st1 logged only some of these.

Independent of all three, the first `uber_unavailable` slot (no parametric program) keeps a share of draws on the waiting path.

### 9b.1 Async mode (`async_shaders.h`, `async_shaders.inc`)

**Hook.** In `SubmitPicaDraw`, at `if (selectedPipeline == nullptr) {` immediately before `AdoptNativePicaProgram(shaderIt->second, true)`, i.e. where a draw with neither a ready specialised pipeline nor an always-available one would complete on the render thread: `if (RetunedSkipPendingDraw(draw, shaderIt->second, retunedPendingPipeline, nativeMemoryOnly, renderTarget)) return true;`. Everything `SubmitPicaDraw` did before that point (composition order, textures, the render target and its anchors, temporal history) stays as for a drawn draw; nothing after it (geometry upload, uniforms, descriptors, render pass, scene record) has begun. For a skipped opaque-world draw the function still records what later passes of the frame read from a drawn one: the grass-target flag (`mGrassWorldTargetsThisFrame`) and the camera samples (`SampleView`, `SampleProjection`).

**What "pending" is.** Either the specialised attempt returned `specializedPending` (its pipeline id is remembered in `retunedPendingPipeline`), or the program itself still has a `Preparation` and the mode is not `Uber`. The outline coverage pipeline, which upstream acquires blocking after the draw's uploads, is requested in the background at selection time and counts as pending too.

**Preconditions** (`ConfigureRetunedAsyncShaders`, at the end of device initialisation): `mPreparationQueue` exists, `mNriPicaPipelineBridge.OwnedDrawsEnabled()`, mode `Complete` or `Hybrid`. Otherwise `state=off reason=no_queue|no_owned_draws|mode`. (st4 drops the owned-draws condition and the `no_owned_draws` reason: section 9c.1. On the one device tested, this condition is what kept st3's async mode off.) Switch resolution (`ResolveSwitch`): marker file `retuned_async_shaders.off` wins (`reason=switch`), then `RETUNED_ASYNC_SHADERS=0|1` (`reason=env`), then the platform default: on for `__ANDROID__` (`reason=default`), off elsewhere (`reason=platform`).

**Eligibility** (`Classify(DrawFacts)`; the enum order is the order of the `ineligible_by_reason` slots):

| Slot | `Reason` | Not skipped because |
|---|---|---|
| 0 | `Eligible` | (skipped) |
| 1 | `NotPending` | nothing in the background would ever make it ready |
| 2 | `NativeMemory` | replayed into guest memory, which the guest reads back |
| 3 | `FragmentOperation` | `FragmentOperationMode != 0`: writes shadow or gas data |
| 4 | `NotScene` | `CompositionDomain` is not `Scene` |
| 5 | `Layer` | layer unknown (0) or UI (4 and above); eligible: 1 opaque world, 2 transparent world, 3 atmosphere |
| 6 | `NoColorWrite` | `(ColorWriteMask & 7) == 0`: depth or alpha only, later draws read what it leaves |
| 7 | `StencilWrite` | stencil test enabled with a write mask |
| 8 | `ProjectedShadow` | `Composition.NativeProjectedShadow` |
| 9 | `OffscreenTarget` | not `Oot3d::IsNativeTopScreenTarget(...)`: may be sampled by later frames |

**Deadline** (`PendingTracker`, render thread only). `kDeadline = 8000 ms` of wall-clock time per key. Keys: the pending pipeline id, or the program's address with bit 63 set while its pipeline cannot be requested yet; a pipeline inherits its program's first-seen time, so the two phases share one deadline. The clock restarts if the key was not observed for more than 2 s, unless at most 8 frames passed and the gap is under 20 s (a slow frame is not a pause; time off screen or in the background is not waiting). Past the deadline `Observe` returns `Block` and the draw completes as before. st3: at most one `Block` per frame. st4 (`bdfa2e5`, both paths): at most one `Block` per `kBlockSpacing = 1000 ms` of wall-clock time; the others keep skipping until then. With many keys past the deadline at once, st3's rule gave a wait in every frame. At most 512 entries, pruned by age.

**Cost.** Pop-in. A skipped draw contributes nothing to colour, depth or motion data for that frame. Two cases this leaves, known from reading and first exercised by st4: a left-out object can still cast its directional shadow (only when NRI is there, so not on the plain Vulkan path), so a shadow can show before its object; and anything that captures the frame while a draw is left out (the pause background, for one) keeps the picture without it. Not assessed on a device: how visible it is, and whether any draw class that should have been excluded is missing from the table.

**First frames.** `Runtime::SkippedTotal` (atomic, incremented on the render thread per skipped draw) is exposed as `PicaPreparationStatus::RetunedSkippedDraws` through `PreparationStatus()`. The host compares it across frames and passes `drawsSkipped` to `NativePreparationScreen::ObserveFrame`, which then resets `mSteadyFrames`; `kSteadyFrames = 10`, `kSteadyFrameMilliseconds = 100`, and the `kFirstFramesLimitSeconds = 30` cap are upstream's and unchanged. With a render worker the host can see a frame's skips one frame late.

### 9b.2 Vertex family changes

Start-menu line through a new virtual `PicaProgramPreparationBackend::RetunedShaderPreparationNote()` (thread-safe; `RetunedShaderNote{Phase, Prepared, Parts, Failed, Reason}`), drawn by `NativePreparationScreen::DrawRetunedShaderNote` in the start-menu branch of `RunFrame`: "Preparing shaders: n / m (keep the app open)", "Shaders ready" or "Shaders ready (k could not be prepared)" for 4 s, "Shader preparation is off: <words>". `state=off reason=` takes `env`, `mode`, `no_pipeline_libraries`, `no_owned_draws`, `no_cache_dir`, `no_compiler_identity`, `switch`, `attempts`, `no_queue`, `no_programs`, `rejected`, `error`; the first reason stands. A skipped seed logs `state=seed_skipped reason=not_wanted|programs_resolved`. Attempts: section 8.2.

### 9b.3 Priorities and checkpoint timing

`LowerPicaPreparationThreadPriority` gains an `__ANDROID__` branch: `setpriority(PRIO_PROCESS, gettid(), 8)` (a nice value is per thread on Linux), logging `RETUNED_PREPARATION_PRIORITY state=unchanged errno=N` once if it fails. It covers the preparation queue's workers, the startup preparation threads and the checkpoint thread. `Retuned::kBackgroundWorkerNice` in `pipeline_cache_schedule.h` carries the same number for the build line; a test keeps the two equal. Checkpoint timing: section 7.

### 9b.4 Log lines added by st3

`RETUNED_BUILD st3 worker_nice=8 checkpoint_s=120 async=on|off family=on:<programs>|off:<reason> threads=on|off`: once, at the end of device initialisation (`RetunedLogBuild`). `family` is the state after `LoadRetunedVertexFamily` and before first-launch seeding, so a first launch reads `on:0`. `threads` is what was requested (marker or `RETUNED_THREADS=1`, Android only); the `RETUNED_THREADS` lines say what happened. st4 prints `st4` and a path after `async=on` (9c.4).

`RETUNED_FRAME_STATS`, every 30 s at a frame boundary on the render thread (`RetunedFrameStatsTick`, before the per-frame counters are cleared), all values for that interval:

| Field | Meaning |
|---|---|
| `seconds`, `frames`, `avg_ms`, `worst_ms`, `over50`, `over100`, `over250` | Wall time from one frame start to the next, counted only when the frame that ended drew the game or skipped draws (not the start menu, a preparation screen, or the pause in the background) |
| `blocked_draws`, `blocked_ms`, `max_blocked_ms` | Draws that completed their program on the render thread, plus coverage and raw-Vulkan blocks below |
| `skipped_draws` | Left out by async mode |
| `deadline_blocks` | Waited after the 8 s deadline (st4: at most one a second) |
| `ineligible_blocks`, `ineligible_by_reason=a/b/..` | Pending draws that had to wait, by the slots of section 9b.1 |
| `pending_max_ms` | Longest time any key had been pending |
| `uber_draws`, `specialized_draws` | Draws on always-available and on specialised programs |
| `coverage_blocks` | Outline coverage pipeline acquisitions that took 1 ms or more |
| `raw_vulkan_pipelines` | Pipelines created through the compiling Vulkan fallback |
| `raw_vulkan_blocks` | Of those, the ones created inside the first, background-mode `GetOrCreateNativePicaPipeline` call of a draw (detected by `mNativePicaVulkanPipelineCreations` changing across the call); their time is in `blocked_ms` |
| `uber_link_ms`, `max_uber_link_ms` | Sum (delta of upstream's `UberAcquireMilliseconds`) and interval maximum of the time spent linking an always-available program's pipeline (`NativePicaPipelineAcquisition::Libraries`) on the render thread: remaining-hitch cause 4 of section 10 |
| `uber_unavailable=a/b/c/d/e/f` | As in `RETUNED_PREPARATION_STATS`, for the interval |

`RETUNED_AUDIO underruns= new= buffered_frames= overflows= new_overflows= dropped_frames= late_callbacks= new_late= max_gap_ms= clipped_samples= new_clipped= seconds= produced_hz= consumed_hz=`: every 10 s while underruns, overflows, late callbacks or clipped samples moved, otherwise once a minute. `RETUNED_AUDIO_DEVICE driver= hz= channels= callback_frames= prebuffer_frames=`: once when the device opens. Meanings in 9b.6.

`RETUNED_CLEAR_CACHES files=N failed=N`: when the one-shot clear ran (9b.5). `RETUNED_THREADS state=on role=render|game big=N mask=0x.. nice=N result=ok|partial [affinity_errno=N] [nice_errno=N]` or `state=off .. result=not_requested|no_faster_cpus`. `RETUNED_PIPELINE_CACHE_CHECKPOINT nri_bytes= vulkan_bytes= ms=`. `RETUNED_PREPARATION_STATS` is kept (cumulative, with each checkpoint).

### 9b.5 Test options and marker files

`tools/frontend/test_switches.h`: a table of `{Label, Marker, MarkerMeansOn, ResetOnChange}`, drawn under Settings > Graphics > "Test options" on Android when `TRIAEVUM_RENDERER_CACHE_DIR` is set (ReTuned passes `<files>/cache`). All are read at start, so they apply after a restart.

| Label | Marker in `files/cache/` | Read by |
|---|---|---|
| Show objects as soon as their shaders are ready (no freezes) | `retuned_async_shaders.off` (present = off) | `ConfigureRetunedAsyncShaders` |
| Prepare shaders on first launch | `retuned_vertex_family.off` (present = off); setting it either way removes `retuned_vertex_family_v2.attempts` | `LoadRetunedVertexFamily` |
| Keep the game on the fast CPU cores | `retuned_threads.on` (present = on) | `RetunedBigCores::Detail::Requested` |
| Clear shader caches at next start | `retuned_clear_shader_caches.once` (one shot) | `Retuned::ShaderCacheClear::ClearIfRequested` |

Not in the panel: `files/retuned_title_o2.on` (9b.7), and the environment variables `RETUNED_ASYNC_SHADERS`, `RETUNED_VERTEX_FAMILY`, `RETUNED_THREADS`, `RETUNED_TITLE_O2`.

**Cache clear** (`shader_cache_clear.h`, called in `GfxRenderingAPIVulkan::Init` before `ConfigureNativePicaAotShaders()`, hence before the SPIR-V caches are configured and before `CreatePipelineCache`, the NRI cache load and `LoadRetunedVertexFamily`). If the marker exists it is removed first; if that fails nothing else is touched (`failed=1`). Then, regular files only (`symlink_status`, never through a link), non-recursive:
- directly in the cache folder: `pipeline_cache.bin`, `nri_pipeline_cache.bin` (`Renderer3ds::kNriPipelineCacheFilename`), `retuned_vertex_family_v1.bin`, `retuned_vertex_family_v2.attempts`, `retuned_vertex_family.attempts`, and `<one of those>.<digits>.<digits>.tmp` (what `WriteCacheFileAtomically` leaves when interrupted);
- directly in `spirv-v2/` (if it is a real directory): names matching `<1-16 lower-case hex>_<1-16 lower-case hex>.spvc`, the pattern of `SpirvCache::EntryPath`, and their `.tmp` leftovers. The pass-variant caches (`CachedPassShaderCompiler`) configure `SpirvCache` instances on the same folder, so they are covered; there are no deeper subdirectories.

No `remove_all`. Not touched: every marker, `grass_placements_v1/`, `grass_texture_signatures.bin`, `dlss_feature.txt`, and any unknown file. Non-throwing.

### 9b.6 Audio

st1 changed no audio code. If the crackle is new, candidates are CPU contention from preparation and checkpoint threads at normal priority (addressed by 9b.3) or frame-loop stalls of a different length; if it is not new, it is the device or the ring. **Undetermined.**

- **Rates (computed, not measured).** Produced: 268111856 ticks/s / 1310720 ticks per DSP frame x 160 samples = 32728.498 Hz. Device: opened at 32728 Hz. Drift +0.498 frames/s. The ring (`pcm_buffer.h`: capacity `max(rate/4, 3 x target)` frames, target = the prebuffer level) therefore gains about one frame every two seconds, which takes on the order of hours to reach an overflow from the target level. `produced_hz` and `consumed_hz` in `RETUNED_AUDIO` are measured over the line's interval and would expose a real device clock that is further off.
- **Overflow click (fixed, `ebdc1c3`).** Before: a push into a full ring dropped only the excess, set priming and faded in from silence, and the ring stayed full so following pushes repeated it. Offline run (440 Hz sine, a device that stops reading for 0.4 s): four steps of up to full amplitude and 280 ms of delay left. Now: one skip back to the target level and a 5 ms cross-fade (`rate / 200` frames) from the last output sample; a fade-out that new audio overlaps is finished under it.
- **Counters.** `underruns`: the callback found the ring empty (frame loop stalled). `overflows`/`dropped_frames`: pushes that found the ring full and the frames skipped. `late_callbacks`: callbacks more than two nominal periods (`callback_frames / hz`) after the previous one, with `max_gap_ms` the longest gap of the interval; the device may have run dry internally while the ring was fine. One is also counted after returning from the background. `clipped_samples`: produced samples equal to `INT16_MAX` or `INT16_MIN`: the guest mixer saturated, unrelated to timing. The callback's added cost is one clock read and relaxed atomic stores.

### 9b.7 Optional CPU settings (off by default; effect on frame time, heat and battery unmeasured)

- **Fast cores** (`android/big_cores.h`). `SelectFastCpus`: every CPU whose `cpuinfo_max_freq` is above the slowest cluster's; nothing if uniform, unknown, fewer than two, or equal to what the process may use anyway. `PinCurrentThread("render", -4)` at the top of the render worker loop and `("game", 0)` on the game thread's first frame. A nice-10 keeper thread sweeps `/proc/self/task` every 2 s: registered threads are put back on the fast mask (Android rewrites masks on foreground/background changes), and any other thread carrying exactly the fast mask (it inherited it from its creator) is returned to the original mask and nice value.
- **-O2 title code** (`android/rom_preparation.py`). Marker `retuned_title_o2.on` in the app's files folder (beside `native-launch.json`), or `RETUNED_TITLE_O2=1`: the on-device compile of the 65 translated units uses `-O2 -mtune=cortex-a76` in place of `-O1`, with a 1.5 GiB per-compiler memory budget (fewer in parallel). The flags are part of the object-cache identity, so the change takes effect only when game setup is run again, which recompiles everything; a failed rebuild leaves the game unable to start until setup succeeds. Default flags and identity are unchanged, so existing objects are reused.
- **Engine build**: `-mtune=cortex-a76` in the Android host's C and C++ flags (scheduling only, no `-march`/`-mcpu`). This is a workflow change, so it exists only in a fresh host build.

## 9c. st4: async mode without owned draws (the plain Vulkan path)

**Built and signed by CI (runs in [RESUME.md](RESUME.md)); not run on a device.** Written from this repository's sources; what was checked is listed at the end of the section. 9c.1 to 9c.3 describe the first commit (`18b08fd`) with the second (`bdfa2e5`) worked in; 9c.1a is the second commit's short wait.

### 9c.0 Why

**The st3 field result (2026-12-29).** One run on a Retroid Pocket Flip 2 (Snapdragon 865, Adreno 650) with TurnipZ v0.5.0. As Andrew reported it from the exported log: the stalls remained; async mode and the vertex family never turned on; `RETUNED_ASYNC_SHADERS state=off reason=no_owned_draws`; no pipeline libraries. The log and his `FIELD-RESULT.md` are on his PC (`E:\Projects\Ocarina ReTuned Stutter Study\logs\st3-flip2-2026-12-29\`). Neither they nor his hand-over note `DUET-HANDOFF-st4.md` were read by the session that wrote st4; everything below about that run rests on the report, everything about the code on source.

**Two st3 assumptions this corrects.** (1) That this driver offers pipeline libraries. Upstream Turnip 25.2.8 source does for the Adreno 650 (API 1.3, `VK_EXT_graphics_pipeline_library`, `VK_KHR_pipeline_library`, `VK_EXT_extended_dynamic_state`: `tu_device.cc`); TurnipZ v0.5.0 on this device does not report them. (2) That async mode would turn on there. It did not, for a different reason.

**What `no_owned_draws` means.** `mNriPicaPipelineBridge.OwnedDrawsEnabled()` was false (`nri_pica_pipeline_bridge.cpp:1449-1451`: owned draws on and a descriptor pool for every frame slot). No draw is bound through the NRI bridge, so every pipeline is created by `vkCreateGraphicsPipelines` at the end of `GetOrCreateNativePicaPipeline` (`gfx_vulkan_pica_pipelines.cpp`), on the render thread, and `gfx_vulkan_lifecycle.cpp` downgrades the mode to `complete`. Per new material that path did three things on the render thread: wait for the vertex SPIR-V task it had just queued to a nice-8 thread (`AdoptNativePicaProgram(.., true)`), compile the combined-sampler fragment program (`EnsureNativePicaVulkanShaderModules`), and create the pipeline. st3's async mode covered none of it.

**It is not caused by the missing libraries.** The two flags are computed separately. Without libraries but with NRI, st3's async mode would have been on, in `complete` mode. From source, owned draws are off when one of these holds:

| Cause | Where |
|---|---|
| NRI interop did not initialise: `mSynchronization2Enabled` false (API below 1.2, or `VK_KHR_synchronization2` not offered by that name, or its feature 0) | `gfx_vulkan_device.cpp:308-336`, `nri_interop_context.cpp:533-536` |
| NRI interop did not initialise: `nriCreateDeviceFromVKDevice` failed, or `nriGetInterface` for Core or WrapperVK failed | `nri_interop_context.cpp:600-612` |
| Switched off by `OOT3D_GRAPHICS_NRI_PICA_PIPELINES=0` or `OOT3D_GRAPHICS_NRI_PICA_DRAWS=0` (the app sets neither) | `gfx_vulkan_lifecycle.cpp:248-259` |
| `CreatePipelineLayout` failed in the bridge | `nri_pica_pipeline_bridge.cpp:379-387` |
| `AddDescriptorPool` failed for a frame slot (512 sets a pool); the bridge stays available, owned draws go off | `nri_pica_pipeline_bridge.cpp:394-407` |

The libraries flag (`gfx_vulkan_device.cpp:337-359`) needs the three extension names, their features, `fragmentStoresAndAtomics` and `mDynamicRenderingEnabled`. Its only input shared with the NRI flag is the API version test. So **one single cause would explain both symptoms**: the driver not offering Vulkan 1.2, or not offering `VK_KHR_synchronization2` and `VK_KHR_dynamic_rendering` as the extensions the engine asks for by name. Otherwise there are two separate causes. Which it is on that device is **unknown until an st4 log**: 9c.5 adds the line that prints it. (The engine's own reasons are `SPDLOG_INFO` lines, which release logs do not keep.)

**A latent bug found on the way, not fixed.** NRI's adapter lookup (`UpdateAdaptersVK`, NRI `Creation.cpp:318` at commit `4b485316`) always opens the stock `libvulkan.so`, not the loader the app selected, and matches adapters by device UUID. With a custom Turnip package no adapter matches and the adapter description stays zeroed (`Creation.cpp:1031-1033`). As far as traced this is not fatal. Not verified: how the Android loader filters what it reports (its source could not be fetched).

### 9c.1 What changes

`ConfigureRetunedAsyncShaders` no longer turns the mode off for want of owned draws. It sets `Runtime::RawVulkan = !OwnedDrawsEnabled()`; `reason=no_owned_draws` no longer exists. With `RawVulkan` set and the mode on:

1. **Eligibility is decided before the program is looked up.** `SubmitPicaDraw` calls `RetunedRawDrawReason(draw, nativeMemoryOnly)`: `Classify` of the same `DrawFacts` as in 9b.1 (now built by `RetunedDrawFacts`) with `Pending` set. `retunedRawBackground` is true for `Reason::Eligible` only.
2. **A draw that may not be left out never goes through a preparation thread.** On a program-cache miss its `PrepareNativePicaProgram` runs on the render thread (no task), so `AdoptNativePicaProgram(.., false)` adopts at once and the first `GetOrCreateNativePicaPipeline` call creates the pipeline in place. This is the st3 work without the hand-over to a nice-8 thread. Nothing is postponed for these draws, so a new material on one of them is still a wait of the full compile.
3. **A draw that may be left out prepares everything in the background.** Its program task also resolves the combined-sampler fragment SPIR-V (`NativePicaProgramPreparation::RetunedRawFragment`, an owned copy of the source; `RetunedPrepareRawFragment` calls `RetunedCompileRawFragment`, which makes the call `EnsureNativePicaVulkanShaderModules` made, `ResolveNativePicaShaderSpirv(source, Fragment, false, "native_pica_fallback.frag")`, and counts it and its time). `AdoptNativePicaProgram` moves the result into `NativePicaShaderProgram::RetunedRawFragmentSpirv`; `EnsureNativePicaVulkanShaderModules` consumes it through `RetunedTakeRawFragment` (moved out, so it is freed once the modules exist). The pipeline is then requested with the new trailing argument `retunedRawBackground` of `GetOrCreateNativePicaPipeline`: `RetunedRequestRawPipeline` creates the two shader modules (two `vkCreateShaderModule` calls, no compile), copies everything the create info reads into a `RetunedRawPipelineDescription` and submits a job; the call returns with `*pending = true` and the draw is left out through the unchanged `RetunedSkipPendingDraw` (same deadline, same spacing of deadline blocks, same preparation-screen rule), unless the short wait of 9c.1a finds the work done.
4. **A program whose fragment program nobody compiled** (made for a draw that could not be left out and that did not get as far as its modules, or one that needed no preparation task) gets a second, fragment-only job when a draw that may be left out first needs its pipeline (`mRetunedRawFragments`, keyed by the program's node address).
5. **The outline coverage pipeline** is requested in the background together with the main pipeline (both while the main one is pending and once it is ready), only for a draw that may be left out. For any other draw on this path it is created where upstream creates it (after the uploads), so its time stays in `coverage_blocks`.

`retunedRawBackground` has an effect only together with `Background` acquisition, a `pending` pointer and `requireVulkan == false` (`retunedMayWait`); every other caller (the blocking completion, the coverage acquisition after the uploads, the bind with `requireVulkan`, prewarm) gets a finished pipeline as before.

**One creation function.** `RetunedCreateRawPipeline(VkDevice, const RetunedRawPipelineDescription&, VkPipeline&)` is static and is the only `vkCreateGraphicsPipelines(native PICA)` call left: the render thread's synchronous path builds the same description and calls it. The upstream block it replaces (from `const VkPipelineShaderStageCreateInfo stages[]` to the end of the function) is removed by `replace_block`, which checks the removed text by SHA-256 (`RAW_CREATION_SHA256`), so an upstream change there stops the script instead of being dropped. The description owns: vectors of bindings and attributes, a copy of the resolved state (its four span members cleared), topology, both module handles, the pipeline layout, the render pass (canonical or instrumented, chosen on the render thread; null with dynamic rendering), the dynamic-rendering flag, the depth format and `mPipelineCache`. Stage infos, the dynamic-state array and the `VkPipelineRenderingCreateInfoKHR` are locals of the function; the blend attachments and colour formats point into the description, which the job holds through a `shared_ptr` for its whole run.

**Interaction with the ReFramed renderer port.** `tools/reframed/apply_renderer_port.py` runs after the common port in every workflow and anchors on the line `    EnsureNativePicaVulkanShaderModules(draw, shader);` to put its vertex-format check in front of it. That line is therefore left standing alone: the request is inserted above it (anchored on the `Libraries` return) and the creation block is replaced below it. Because that check now comes after the request, `RetunedRequestRawPipeline` checks the attribute formats itself and declines (the caller then throws as before).

### 9c.1a The short wait after a request (`GraceBudget`, `bdfa2e5`)

With `18b08fd` alone every new material was left out for at least one frame, also on a later start where its SPIR-V comes from the shader cache and its pipeline from the pipeline cache within a millisecond or two. `Retuned::AsyncShaders::GraceBudget` (`async_raw_jobs.h`; member `mRetunedGrace`, render thread only) removes most of that:

- `Wait(frame, done)`: if `done()` is not yet true, poll it every 50 µs for at most `kPerJob = 2 ms`, and for at most `kPerFrame = 4 ms` summed over one frame (`mFrameCounter`). Returns whether the work was done.
- Called in three places, each right after the request and never again for the same work: after a program task is queued for a draw that may be left out (`RetunedGraceForProgram`), after a fragment-only job is requested, and after a pipeline job is requested. A pipeline that finished in time is adopted through `RetunedPollRawPipeline` in the same call and the draw is drawn in that frame. `RawJobs::Done(key)` is the new non-consuming test.
- A draw that is already being left out is not waited for again, so a real compile costs the render thread at most 4 ms in the frame of its request and nothing after.
- The wait is not counted as a block: it has its own fields (9c.4).

**What to expect, not measured.** One draw needs up to three pieces of work in sequence (program, perhaps a fragment program, pipeline), and a frame has 4 ms for all new materials together. With a warm cache a single new material mostly draws at once. After a scene change with dozens of new materials the budget runs out, and some of them still arrive 1 to 3 frames late. With a cold cache nearly everything is left out as before.

### 9c.2 Jobs (`async_raw_jobs.h`, installed as `fast/renderer3ds/retuned_async_raw_jobs.h`)

`Retuned::AsyncShaders::RawJobs<Result, Queue>`: one job per 64-bit key, render thread only. `Request` (no second job for a key; refused for a key that failed), `Done` (a job exists and is over), `Poll` (never waits; `None`, `Pending`, `Ready` or `Failed`, both with the result moved out, so a failure can say why), `Complete` (uses the queue's `Complete`: runs a task no worker started on the calling thread, otherwise waits), `MarkFailed`, `Reset`. The work is `bool(Result&)`, owns what it reads, and its run time is measured where it runs. A failed job is remembered and never requested again.

Two instances: `mRetunedRawPipelines` (key: pipeline record id; result: `VkPipeline` and `VkResult`) and `mRetunedRawFragments` (key: program node address; result: SPIR-V words). No thread is added: the jobs are tasks of the existing `PicaPreparationQueue` (two threads at nice 8 on an eight-core device).

In `GetOrCreateNativePicaPipeline`, after the record is found not ready, `RetunedPollRawPipeline`: job pending and the caller may wait: `*pending`; job pending and the caller may not (a draw that cannot be left out, blocking acquisition, `requireVulkan`, the deadline block): `Complete`, then adopt; ready: `record.Vulkan` is set and `mNativePicaVulkanPipelineCreations` counted; failed: one `RETUNED_RAW_ASYNC state=pipeline_failed pipeline= result=` line (`result` is the job's real `VkResult` since `bdfa2e5`; before, the value was dropped with the failed job and the line printed the default), and the call goes on to the synchronous creation, which throws through `CheckNativeVk` as it always did. So a draw that cannot be left out never creates a second pipeline for a record a job is creating, and none uses a half-made one.

**Failures.** Pipeline: above; later calls for that record go straight to the synchronous path. Fragment compile (in the program task or in a fragment job): `RETUNED_RAW_ASYNC state=fragment_failed error="..."`, the program is marked failed in `mRetunedRawFragments`, and from then on `RetunedRequestRawPipeline` declines for it, so the draw compiles on the render thread and reports the error exactly as before (every frame it is submitted, as upstream does). A program whose vertex SPIR-V is empty (its compile failed) is declined the same way. No background work is repeated for a failed key and no draw stays skipped: a declined request is a synchronous attempt in the same call.

### 9c.3 Lifetimes

`RetunedResetRawAsync(programs)`: `Reset` of the pipeline jobs (and of the fragment jobs when `programs`), then `PendingTracker::Clear()`. `Reset` sets every job's cancel flag, then `Complete`s each task: a cancelled task still queued returns at once without running its work, a running one is waited for; every finished pipeline nobody adopted is destroyed with `vkDestroyPipeline`. After it returns no preparation thread holds a module, layout, render pass or cache handle through a job. The failed sets are cleared with the keys.

| Destroy site | What goes | How it is safe |
|---|---|---|
| `DestroyNativePicaPipelines` (`gfx_vulkan_resources.cpp`) | every `record.Vulkan`, the pipeline map | first statement is `RetunedResetRawAsync(false)`: no job left for any record, unadopted pipelines destroyed, pending keys cleared |
| `ClearShaderCache` (`gfx_vulkan.cpp`) | native PICA pipelines via `DestroyGraphicsPipelines`; the Fast3D shader modules (`mShaders`, not PICA programs) | the row above; no job reads `mShaders` |
| MSAA change (`ApplyNativePicaSampleCount`, `gfx_vulkan_pica.cpp`) | pipelines, then both native PICA render passes, which are recreated | `DestroyNativePicaPipelines` runs before the render passes are destroyed, so the reset has drained every job that holds one. PICA programs and their modules survive; fragment jobs (no device object) continue |
| `DestroyNativePicaShaderResources` (`gfx_vulkan_pica.cpp`; called only from `Shutdown`) | every PICA program's modules, the three program maps, `mNativePicaPipelineLayout`, both render passes | `RetunedResetRawAsync(true)` right after `EndNativePicaRenderPass()`: pipeline and fragment jobs gone before the first module is destroyed; program-address keys end here |
| `Shutdown` (`gfx_vulkan_lifecycle.cpp`) | the above, then `mPipelineCache`, then the device | first `RetunedStopRawAsync()` (below), then upstream drains the preparation queue twice, then the two rows above; `vkDestroyPipelineCache` comes after both |
| `ConfigureNativePicaAotShaders` (`gfx_vulkan_shaders.cpp`) | clears the AOT pack and inventories a resolve reads | called from `Init` before the device is created; it drains the queue itself, and after a `Shutdown` no job exists |
| `EnsureNativePicaVulkanShaderModules` / prewarm error paths | a module created in that call and not yet stored in a program | never visible to a job |
| swapchain recreation, backgrounding (`WaitForIdle`) | presentation pipelines and framebuffers only | nothing a job reads; `vkGetPipelineCacheData` on the checkpoint thread and pipeline creation with the same cache need no external synchronisation (the cache is created without `EXTERNALLY_SYNCHRONIZED`) |

There is no device-loss path in the renderer and no place that destroys a single program or a single pipeline record. Program nodes live in `std::map`s, so their addresses are stable until `DestroyNativePicaShaderResources`.

A reset at a settings change can wait for at most the jobs under way on the queue's threads (queued ones are dropped).

**Shutdown (`bdfa2e5`).** `RetunedStopRawAsync()` is the first step of `Shutdown`, before upstream's drain: it sets `Runtime::Stopping` and calls `RetunedResetRawAsync(true)`. Queued pipeline and fragment jobs are dropped, those under way are waited for. The drain that follows still runs queued program tasks, so queued vertex work finishes (and reaches the SPIR-V cache), but `RetunedCompileRawFragment` returns empty while `Stopping` is set. With `18b08fd` alone the drain ran every queued compile before the app could leave. Cost: what was queued at that moment is compiled in the next session instead. `ConfigureRetunedAsyncShaders` clears the flag at the next initialisation.

**`ResolveNativePicaShaderSpirv` on a preparation thread for the `Fragment` stage.** Read, not run: the header declares it thread-safe and upstream already calls it there for `Vertex` and `NriFragment`. For `Fragment` the code path is the same as for `NriFragment` except the `separateSamplers` argument of `FindPicaBuiltInFragmentSpirv` (a search of three tables built once behind function-local statics). It touches `mNativeFragmentArtifactHits`, `mPicaAotShaderHits`, `mPicaAotShaderMisses` (atomics), the two logged-identity sets (under `mPicaAotShaderLogMutex`), `mPicaAotShaderPack` (read only after `Init`), `mPicaAotShaderStrict` and the inventory's `Enabled()` (read only), and `mCompiledShaderCache.Resolve` (documented for preparation threads in `spirv_cache.h`). The render thread never compiles a source a job is compiling: it completes the job instead.

### 9c.4 Statistics and log lines

- `RETUNED_ASYNC_SHADERS state= reason= deadline_ms= path=raw_vulkan|nri_owned` (one field appended).
- `RETUNED_BUILD st4 ... async=off|on:raw_vulkan|on:nri_owned ...`. `StartupDiagnostics.java` keeps lines by prefix and does not parse the field.
- `RETUNED_FRAME_STATS`: all fields and their order as in 9b.4, then `raw_async_requested= raw_async_ready= raw_async_failed= raw_async_ms= raw_async_max_ms=`: pipeline jobs requested, adopted and failed in the interval, and the sum and maximum of their creation time measured on the thread that ran them (fragment jobs are not in these numbers). Then, from `bdfa2e5`, `raw_async_fragments= raw_async_fragment_ms= raw_async_same_frame= raw_async_grace_ms=`: fragment programs resolved on a preparation thread (compiled or read from the shader cache; in a program task or a fragment job) and the sum of their time; short waits of 9c.1a that ended with the work done; and the render-thread time all short waits took. A warm start should show `raw_async_same_frame` close to `raw_async_requested` and `skipped_draws` low; a large `raw_async_grace_ms` with a low `raw_async_same_frame` is waiting that bought nothing.
- `raw_vulkan_blocks` and its share of `blocked_draws`/`blocked_ms` now come from `Runtime::RawBlocks`, a counter the render thread increments when it prepares a program in place, compiles a fragment program, creates a plain Vulkan pipeline or waits for a job. It is compared across the draw's first pipeline request; the block's time is that call plus the in-place program preparation before it. Adopting a job's pipeline does not move it (st3 inferred a block from `mNativePicaVulkanPipelineCreations`, which an adoption also moves). `raw_vulkan_pipelines` still counts every plain Vulkan pipeline, adopted ones included.
- `ineligible_blocks` / `ineligible_by_reason`: on this path also counted when such a block happened for a draw that may not be left out (`RetunedCountRawBlock`), with the reason of the early classification, so the slots keep saying which kind of draw still waits.
- `RETUNED_RAW_ASYNC state=fragment_failed|pipeline_failed ...`: only on failure. `pipeline_failed` carries `pipeline=<record id> result=<VkResult as a number>`.
- `deadline_blocks`: at most one a second since `bdfa2e5` (9b.1), on both paths.

### 9c.5 `RETUNED_RENDER_PATH`

Once, to stderr, right after `RETUNED_ASYNC_SHADERS`, on every platform:

`RETUNED_RENDER_PATH path=raw_vulkan|nri_owned api=1.x.y driver_id=N driver="..." info="..." sync2=e/f/n dynamic_rendering=e/f/n gpl=s/r/n nri=available|unavailable bridge=available|unavailable nri_reason="..." bridge_reason="..."`

`e/f/n`: extension offered, feature offered, enabled on the device (0 or 1). `gpl`: pipeline libraries supported, requested, enabled. `driver_id`, `driver`, `info` are `VkPhysicalDeviceDriverProperties` (empty if the driver does not fill them). `nri_reason` is `NriInteropContext::UnavailableReason()`; `bridge_reason` is the bridge's, or `disabled by environment`, or, when the bridge is available but owned draws are not, `owned draws disabled by environment` (`OOT3D_GRAPHICS_NRI_PICA_DRAWS=0`) or `owned draws unavailable` (in the bridge: a descriptor pool could not be added). `bridge=` is an addition to the agreed field list. Texts are cut (48, 64, 160, 160 characters) and cannot end the quotes or the line (`QuotedLogText`); the values are captured in `CreateLogicalDevice` (`Runtime::RenderPath`) and formatted by `FormatRenderPath` in `async_shaders.h`.

### 9c.6 What still compiles or creates on the render thread on this path

| Where | When | Why it stays |
|---|---|---|
| Program preparation in place (vertex SPIR-V; the NRI fragment variant too when the bridge is `Available()` without owned draws) | program-cache miss of a draw that may not be left out | such a draw must be drawn this frame; before, it waited for a nice-8 thread doing the same work |
| `ResolveNativePicaShaderSpirv(.., Fragment, ..)` in `RetunedTakeRawFragment` | first pipeline of a program for a draw that may not be left out, when no job compiled or is compiling it | same |
| `vkCreateShaderModule` x2 | once per program | no compile; kept on the render thread so module ownership stays single-threaded |
| `RetunedCreateRawPipeline` synchronously | a pipeline for a draw that may not be left out; blocking acquisition; `requireVulkan`; after a job failure; vertex format unsupported | must be drawn now, or reports the error as before |
| `Complete` of a job | a draw that may not be left out needs what a job is making; the 8 s deadline (at most one a second) | never a second object for the same key |
| The short wait of 9c.1a | right after a request, for a draw that may be left out | at most 2 ms a job and 4 ms a frame; lets a warm start draw at once |
| Outline coverage pipeline at its upstream site | draws that may not be left out | as before; counted in `coverage_blocks` |
| Everything else of section 10 (textures, pass pipelines) | | untouched |

The vertex family stays off on this path, and on this device in any case (it needs pipeline libraries and owned draws); its reason is logged as before. So there is no generic stand-in picture: a new object is absent until its own pipeline exists, it does not appear in a heavier generic form first.

### 9c.7 Checked / not checked (st4)

Checked on a development machine, for both commits: `tests/async_raw_jobs.cpp` (real threads: one job per key; a draw that may be left out followed by one that may not on the same key, with the job running and with it queued; failure once, by return value and by a thrown error, with the result handed over; reset with jobs running, queued and finished-unadopted; cancel while queued; the deadline block completing a job; 400 jobs over two workers; the short wait's per-job and per-frame limits; the `RETUNED_RENDER_PATH` formatting), with `-Wall -Wextra -Werror`, under ASan+UBSan and under TSan; `tests/async_shaders.cpp` (now with the one-a-second rule) and `tests/frame_stats.cpp`; the Python suite (295 tests; the 3 known environment failures of section 11 and no other); double application of the scripts to TriAevum `17218b0` (no file changes on the second run that st3's scripts do not already change); the differential syntax check of 9b's file list plus `gfx_vulkan_pica_pipelines.cpp`, `gfx_vulkan_resources.cpp` and `gfx_vulkan_pica.cpp` against the st3 tree, with and without `-D__ANDROID__`. Two separate reviews of the change found no blocker.

Not checked: anything on a GPU or device; that `vkCreateGraphicsPipelines` from two threads with one cache behaves on TurnipZ (the specification allows it); the picture (pop-in) and the frame times; whether 2 ms and 4 ms are the right limits; the time `vkCreateShaderModule` takes on that driver; `Reset` under a real settings change. CI compiled and linked the engine with these edits (Android NDK, host run 52639911546); desktop, Apple and Switch were not built.

## 9d. st5: canonical replay is not a guest read-back

> Review note: a flush redraws only its own pending draws. If the guest copies a target drawn by an earlier NativeFrame, an object skipped there is missing from the copy (pause background, savestate). Device checklist: clear caches, pause immediately in a new area, trigger a flashback or Sheik copy scene, save and load during pop-in; expect `skipped_draws>0` and lower `blocked_ms`.

**Cause.** `PicaCompositionPurpose::NativeMemory` is set per published sequence by `oot3d_native_pica_presentation_scheduler.cpp` (`presentation = kind != DependencyFlush && kind != NativeFrame`). `NativeFrame` is the per-frame canonical replay into namespace 1 (`present=false`) and writes no guest memory; `DependencyFlush` precedes a guest raw `TextureCopy` and does. The renderer's `nativeMemoryOnly` (`Purpose() == NativeMemory`) also selects the canonical shader variant, so it is left alone. `Classify` tests `NativeMemoryOnly` before every other reason, so on this path every replay draw was `NativeMemory` and st4's skip never ran.

**Edits** (all in `apply_async_shaders.py`, each anchor once, safe to apply twice; the full-tree hash is unchanged by a second application):
- `include/fast/renderer3ds/pica_composition.h`: `bool RetunedCanonicalReplay = false;` after `Purpose` in `PicaCompositionSequenceView`.
- `oot3d_native_pica_presentation_scheduler.cpp`: `.RetunedCanonicalReplay = kind == Oot3dPicaPresentationExecutionKind::NativeFrame,` after `.Purpose` in the initializer (member order).
- `gfx_vulkan_pica_draw.cpp`, `PublishPicaCompositionSequence`: `mRetunedAsync.CanonicalReplay = sequence.RetunedCanonicalReplay;` right after `mNativePicaCompositionSchedule = std::move(compiled);`.
- `async_shaders.h`: `Runtime::CanonicalReplay`, and `WaitsForGuestMemory(nativeMemoryOnly, canonicalReplay) = nativeMemoryOnly && !canonicalReplay`. `RetunedDrawFacts` (used by both `RetunedSkipPendingDraw` and `RetunedRawDrawReason`) sets `facts.NativeMemoryOnly` through it.
- `kBuildLabel` is `st5`; `RETUNED_RENDER_PATH` is unchanged.

**Staleness.** The flag is written on every successful publish together with the schedule (the sequence default is false, so a presented or flush sequence clears it), and nothing throws between the schedule assignment and the flag. A failed publish throws before the assignment and leaves both unchanged. `mNativePicaCompositionSchedule.Reset()` (`gfx_vulkan_pica_state.cpp`) sets the purpose back to `Presentation`, so a flag left true would be masked by `nativeMemoryOnly == false`; it is not reset there.

**Expected log change.** `skipped_draws > 0`; `ineligible_by_reason` slot `NativeMemory` only from flushes; lower `blocked_ms`. Unknown: how many of the 170 are world draws on the top-screen target.

**Checked** (development machine): `tests/async_shaders.cpp` (canonical + world = Eligible, canonical + UI = Layer, canonical + off-screen = OffscreenTarget, flush = NativeMemory, presentation unchanged), `-Wall -Wextra -Werror` with g++ and clang++, ASan+UBSan with g++; `async_raw_jobs.cpp` under ASan+UBSan and TSan (g++); `frame_stats.cpp`; the Python suite (5 failures/errors, identical without the change); double application of `apply_common_port` to TriAevum `17218b0`; `-fsyntax-only` of the patched scheduler translation unit; the new header member with the scheduler's designated-initializer style. **Not checked:** the Vulkan renderer files (no Vulkan headers on that machine; CI compiles them), any device behaviour, the picture, savestate and raw-copy captures.

## 10. Remaining hitches after B2 (report section B2.4)

Upstream's own desktop result for this design: `completed_draws=0`, about 51,000 draws on always-available programs, worst frame 4,905 ms down to 136 ms, about 2 s left on first entry to a large area from other causes (`TRIAEVUM_STUTTERING_RESOLUTION_STRATEGY.md:1687-1692`).

| # | Cause | Evidence |
|---|---|---|
| 1 | Draws the always-available programs cannot express fall back to a wait (no parametric pair, effect not covered, fragment not built in) | `oot3d_native_pica_vulkan_plan.cpp:309-343`; `gfx_vulkan.h:559-567` |
| 2 | Built-in fragment packs out of step with ReTuned's shader text silently disable the path for affected draws (happened upstream); shows as non-zero third `uber_unavailable` | `...STRATEGY.md:1662-1685` |
| 3 | First launch only: seed compiles then preparation screen | B2 sections |
| 4 | Linking an always-available pipeline per new state combination on the render thread (reported fast, not zero) | `gfx_vulkan_pica_draw.cpp:1927-1936` (`uber_acquire_ms`) |
| 5 | Background specialised compiles compete for CPU on a phone (st3: nice 8, section 9b.3) | `pica_preparation_queue.cpp:108-113` |
| 6 | Non-shader first-use work: texture decode/upload, first-use pass pipelines, game scene loading | `gfx_vulkan_pica_textures.cpp:536-566` |
| 7 | Generic programs cost more GPU and can differ by one colour step on a few pixels | upstream `title_shader_preparation.h:59-61` |

## 11. Verified / not verified

**Observed on a device:** two runs, both negative.
- st1, Snapdragon 865 handheld, TurnipZ, no log: no improvement.
- st3, 2026-12-29, Retroid Pocket Flip 2, TurnipZ v0.5.0, with a log (on Andrew's PC, not read here; as he reported it): stalls remained, async mode off with `reason=no_owned_draws`, vertex family off, no pipeline libraries. So nothing st3 added to remove the waits was active in that run; the run tested its instruments, not its mechanisms.

**st4 verified** (dev machine, no GPU, no game files; details in 9c.7): unit tests including the job tests on real threads under address, undefined-behaviour and thread sanitizers; clean and repeatable application of the scripts to the pinned engine; the differential syntax check; the 295-test Python suite with only the 3 known environment failures; two separate reviews without a blocker; CI build and signing.

**st4 NOT verified:** anything on a device; concurrent pipeline creation on TurnipZ; how much pop-in there is; frame times; why NRI is missing on that device.

**st3 verified** (dev machine and CI, no GPU, no game files):
- CI host run 52616903981 compiled and linked the engine with NDK r29 and passed the unit tests; app run 52619728737 packaged it; sign run 52620203455 signed it.
- Unit tests, `-Wall -Wextra -Werror`: `tests/async_shaders.cpp`, `frame_stats.cpp`, `pipeline_cache_schedule.cpp`, `test_switches.cpp`, `shader_cache_clear.cpp`, `big_cores.cpp`, `native_audio_buffer.cpp`, `vertex_family.cpp`, driven by the `tests/test_*.py` wrappers. The first five were also run under ASan and UBSan. The Python suite's only failures are three that fail on the unmodified base as well (`test_linux_preparation_abi` x2, `test_open_font` x1).
- `tools/ci/prepare_android_engine.sh` applies the whole chain to a clean TriAevum `17218b0`; a second application succeeds and changes no file that st2's scripts do not already change on a second run.
- Differential syntax check: `clang++ -std=c++20 -fsyntax-only` against stand-in headers for `gfx_vulkan.cpp`, `gfx_vulkan_shaders.cpp`, `gfx_vulkan_pica_draw.cpp`, `gfx_vulkan_frame.cpp`, `gfx_vulkan_device.cpp`, `gfx_vulkan_lifecycle.cpp`, `pica_preparation_queue.cpp`, `oot3d_native_preparation_screen.cpp`, `oot3d_native_a32_window_frame.cpp`, `oot3d_native_a32_window_setup.cpp`, `graphics_settings_window.cpp`, with and without `-D__ANDROID__`: st3 adds no error kind over the st2 tree. The stand-ins hide most engine types, so this finds missing names and syntax, not type errors.
- The patched `NativePreparationScreen` passes upstream's own test and an added check of the skipped-draws rule and the 30 s cap.
- `StartupDiagnostics.java` (st3 version) compiled against hand-written Android stubs; its stream handling ran in a desktop Java harness.

**st3 NOT verified:** async mode and the vertex family on a GPU (in the one device run both were off); async mode's picture; the audio change on a device; priorities, fast cores, `-mtune`, -O2; the settings panel on a screen; the log export on any Android version.

Verified for st1 and st2 (static, on a dev machine, no GPU, no game files):
- Patch 1: `git apply --check` on a clean `508dc8e` checkout. Modified `apply_common_port.apply()` ran twice on a copy of TriAevum `17218b0` (anchors unique, idempotent); background hook exercised with the lifecycle script's `WaitForIdle` text inserted after the checkpoint patch. New C++ passes `g++ -std=c++20 -fsyntax-only` against stand-in declarations copied from the pinned headers.
- Patch 2: `git apply --check` and `git apply` of patches 1 then 2. Patched `apply()` ran twice on a fresh TriAevum `17218b0` copy; resulting `PrepareNativePicaPrograms`, guard and hook sites read back. `vertex_family.h` compiles against the real pinned headers and passes a round-trip and rejection test (wrong compiler, corrupted, truncated, missing). `vertex_family.inc` passes `-fsyntax-only` with stand-in class declarations and the real header. The new unit test plus the existing `test_neutral_shaders` and `test_vulkan_texture_upload` pass.
- Patch 3: three patches apply in order (`git apply --check`, then `git apply`). Fully patched `apply()` ran twice on a fresh TriAevum copy. The seed header compiles with no errors or warnings against the real engine headers. End-to-end on synthetic data (`e2e-synthetic-test.cpp`): a made-up RomFS image with a made-up three-instruction shader binary through RomFS walk, DVLB/DVLE decode, the real generator, the real Citra-derived decompiler and the real instrumentation code; sources stored in the family file, loaded back, found by `FindPicaVertexArtifact`. Passes. Four unit tests pass in total (two new, plus the existing neutral-shader and texture-upload tests). Both renderer `.inc` files pass the syntax check against stand-ins.
- The reverse apply order of patch 1 (lifecycle script first) was read through, not run.
- st1 and st2 APKs: CI runs succeeded, so the real sources compile and package. The st2 APK's SHA-256 was recomputed on the delivered file, and the signing certificate read from both APKs is the same (`1df7dcc083788bfc23d2c6f94663a5d0e404d1faa1f189fc12a57daa9c497292`), so st2 should update st1 in place.
- `log-export.patch`: independent code review only.

**NOT verified:**
- A desktop build of the real renderer. (The Android build was done by CI after the static checks above.)
- shaderc compile of the generated sources (no shaderc in the test environment).
- Any run with a GPU. On a device: only the st1 and st3 runs above; st2 was never installed.
- Use of the real SHBIN files. That generated sources match what draws request rests on upstream's builder doing the same steps (`build_vertex_artifacts.cpp:86-155`), not on a run.
- Whether the hybrid path has ever run on Android (upstream's Android qualification, 2026-09-10, predates hybrid, 2026-10-02, so no evidence was found). On the tested device it cannot: TurnipZ v0.5.0 was reported without pipeline libraries (`pica_vulkan_device_profile.h:57-69` is the test), so the mode is `complete`. Other Turnip builds are untested.
- First-launch preparation time and memory on a phone (the 2 to 10 minute figure is a guess).
- Whether the 2-thread cap is enough to avoid out-of-memory kills.
- Whether the Android activity's `Shutdown()` is reached on exit (finding 2's consequence).
- The log export on any Android version: that the file appears, that pruning works, that the 1.5 s delay is long enough.
- That `native-stderr.log` is redirected at run time as the pinned source says (`TriAevum: ports/android/runtime/android_host.cpp`; package id from `ReTuned: tools/native/prepare_android_app.py:150-151`).
- NRI source at `4b485316` was not read for st1 to st3. For st4 its device creation and adapter lookup were read (9c.0); the rest was not.
- Newer TriAevum commits beyond `672d13f` were not checked for an upstream fix (e.g. the planned "preparation journal").

## 12. Device test plan

### 12.0 st4: the next session (do this one)

Needs the st4 APK ([RESUME.md](RESUME.md)). Switches are under Settings > Graphics > Test options and apply after a restart.

1. Install the st4 APK over st3 (same certificate; no uninstall).
2. Turn on "Clear shader caches at next start". Close the app and start it again.
3. Play 5 minutes through areas and fights. Note freezes, objects appearing late or missing, and the sound.
4. Press Home, wait a few seconds. Take the newest file in `Download/ReTuned`.
5. Comparison: turn off "Show objects as soon as their shaders are ready", turn "Clear shader caches at next start" on again, restart, play the same route, Home, take the file.
6. Turn the first switch back on, do not clear, start once more: areas already seen should not show late objects.

| In KEY LINES | Expected with st4 on this device | If not |
|---|---|---|
| `RETUNED_BUILD st4 ... async=on:raw_vulkan` | present | no `st4`: wrong build. `async=on:nri_owned`: NRI came up this time, st3's path is in use |
| `RETUNED_ASYNC_SHADERS state=on ... path=raw_vulkan` | present | `state=off`: read `reason` (`switch` in run 5 is intended) |
| `RETUNED_RENDER_PATH` | says why NRI is missing: `api`, `sync2=e/f/n`, `dynamic_rendering=e/f/n`, `gpl=s/r/n`, `nri_reason`, `bridge_reason` (9c.5) | This line decides the next step (section 14, first item) |
| `RETUNED_FRAME_STATS` `over100`, `over250` | low in runs 2 to 4, clearly lower than in run 5 | same as run 5: async mode changes nothing here |
| `blocked_ms`, `raw_vulkan_blocks` | low with async on | high: read `ineligible_by_reason`, it says which kind of draw still waits (slots in 9b.1) |
| `skipped_draws`, `raw_async_ready` | above 0 | 0 with async on: nothing was eligible, or nothing was new |
| `deadline_blocks` | 0 | above 0: compiles took longer than 8 s; read `raw_async_max_ms`, `raw_async_fragment_ms` |
| `raw_async_failed`, `RETUNED_RAW_ASYNC` lines | 0, none | report the `result=` or `error=` text |
| Run 6: `raw_async_same_frame` | close to `raw_async_requested`, `skipped_draws` low | caches are not being kept, or the short wait is too short (9c.1a) |

Record: the TurnipZ version, the `RETUNED_BUILD` and `RETUNED_RENDER_PATH` lines, the worst `RETUNED_FRAME_STATS` line of each run, the `RETUNED_AUDIO` lines, and what was seen.

### 12.1 st3: one conclusive session (done once, kept for reference)

This is the plan the 2026-12-29 run followed; its result is in 9c.0. On that device the rows about the family and about async being on did not apply. Paths under `Android/data/io.github.otpr26.ocarinaretuned/files/`.

1. Install over st1/st2 (same certificate). Start. Read the start-menu line: "Preparing shaders: n / m", "Shaders ready", or "Shader preparation is off: <reason>". Time it.
2. Play a fixed route for about 5 minutes through areas new to this install. Note freezes, pop-in, crackle.
3. Home, wait a few seconds, take the newest `Download/ReTuned/ReTuned-log-*.txt`. Read KEY LINES.
4. Comparison runs, one change each, via Settings > Graphics > Test options then restart: async off; family off; optionally "Clear shader caches at next start" before each so every run starts cold (`RETUNED_CLEAR_CACHES files=N failed=0` confirms it).

| KEY LINES show | Meaning |
|---|---|
| no `RETUNED_BUILD st3` | Not an st3 log |
| `TRIAEVUM_NRI_GPL_CAPABILITY supported=0`, or `TRIAEVUM_SHADER_PREPARATION mode=complete ... libraries=0`, `RETUNED_VERTEX_FAMILY state=off reason=no_pipeline_libraries\|mode` | TurnipZ gives the family nothing to link (explanation 3 for st1). Only async mode can help on this driver, and st3's needs owned draws as well (st4's does not). This is what the st3 run showed |
| `RETUNED_ASYNC_SHADERS state=off reason=no_owned_draws` | st3 only: the NRI layer or its owned draws did not come up, every pipeline is plain Vulkan on the render thread (9c.0). Also seen in the st3 run. Needs st4 |
| `state=off reason=attempts` | Explanation 2. Flip the switch to reset, watch the next preparation |
| `state=preparing` without `state=prepared` before play, `uber_draws=0` early then rising | Explanation 1: preparation was still running when play began |
| `state=prepared failures=0`, `uber_draws` > 0, `blocked_draws` near 0 | The family works |
| `uber_draws=0` and second `uber_unavailable` slot high after `state=prepared` | Generated vertex sources are not what draws request: report `state=generated` and `state=seeded` |
| `RETUNED_ASYNC_SHADERS state=on`, `skipped_draws` > 0, `blocked_ms` small, `over250=0` | Async mode is absorbing the waits |
| `over250` > 0 with matching `blocked_ms`; `ineligible_by_reason` or `deadline_blocks` non-zero | Waits async mode may not skip; the slot says which rule (9b.1) |
| `over250` > 0 with `blocked_ms` near 0 and small `max_uber_link_ms` | Not a shader wait: loading, textures, CPU |
| `max_uber_link_ms` large | Linking always-available programs is itself slow on this driver |
| `RETUNED_AUDIO` `new` underruns in step with long frames | Crackle follows frame stalls |
| `new_late` > 0 with no underruns | The audio device thread is being starved or the output path is slow: check `RETUNED_AUDIO_DEVICE`, try fast cores |
| `new_overflows` > 0 | Ring overfilled; should now be a soft skip |
| `new_clipped` high | The game's own mix is saturating |
| `produced_hz` well off 32728.5 or `consumed_hz` off 32728 | Speed or clock mismatch |

Record: TurnipZ version, preparation time, the `RETUNED_BUILD` line, the worst `RETUNED_FRAME_STATS` line of each run, the `RETUNED_AUDIO` lines, and what was seen.

### 12.2 The original st1/st2 plan (kept for reference)

In st3, use the test options in place of deleting files by hand; the attempts file is `retuned_vertex_family_v2.attempts` and the limit 5, not 3.

Paths under `Android/data/io.github.otpr26.ocarinaretuned/files/` (inferred from source). `logs/native-stderr.log` is rewritten each time the game starts. In st2 the last session's copy is kept as `logs/native-stderr-previous.log` from the next launch on, and the export makes copying unnecessary: after each run press Home, wait a few seconds, and take the newest `Download/ReTuned/ReTuned-log-*.txt` (or relaunch and take the newest). Do this after every run (st2 kept only five files; st3 keeps 12). The stock app (step 0) and st1 have no export: copy the raw file, over USB from a PC if the file manager cannot open `Android/data`.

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

**st3 build (full; done 2026-12-29, runs in section 0).** st3 changes engine patch scripts (`tools/native/apply_*.py`, the headers they install, `tools/frontend/`), the host workflow's compiler flags and `rom_preparation.py`, none of which is on the whitelist, so the shortcut cannot be used and every stage must be fresh **at one and the same commit**:

1. Push the commits to a branch of the fork. Do not push again until all four runs are done (the provenance check compares the host, guest and candidate revisions).
2. `android-native-host.yml` on that branch (about 15 min for st3).
3. `remaining-hosts.yml` with `platform=game-patch` on that branch (about 15 min). 2 and 3 can run in parallel.
4. `android-native-app.yml` on that branch with `host_run=<2's id> host_revision=<the commit> guest_run=<3's id>`.
5. `sign-apk.yml` on `main` with `app_run=<4's id>`; then `gh run download <5's id> -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed`.

For st3 this was also the first real compile of its engine edits. Docs may be in the commit, since nothing is reused.

**st4 build (full, same four stages).** Branch `stutter-st4`, build commit `bdfa2e54dc861fda1851087b3321b912564d6888`. It changes `tools/native/apply_*.py` and the headers they install, so the shortcut cannot be used either. Done on 2026-12-29; run ids and the APK hash are recorded in [RESUME.md](RESUME.md). With `gh` on the PC clone (after `git fetch origin`):
```
gh workflow run android-native-host.yml -R andrewjose/Ocarina-ReTuned --ref stutter-st4
gh workflow run remaining-hosts.yml -R andrewjose/Ocarina-ReTuned --ref stutter-st4 -f platform=game-patch
gh workflow run android-native-app.yml -R andrewjose/Ocarina-ReTuned --ref stutter-st4 -f host_run=<host id> -f host_revision=bdfa2e54dc861fda1851087b3321b912564d6888 -f guest_run=<game-patch id>
gh workflow run sign-apk.yml -R andrewjose/Ocarina-ReTuned --ref main -f app_run=<app id>
gh run download <sign id> -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed
```

**Do not dispatch the shortcut from a commit that contains `docs/`.** `docs/*` is not in the whitelist, so the provenance step would fail. For a next build that only touches whitelisted files, branch from `1cb7eda` and add docs after the build; otherwise run the full host and game-patch builds.

Fetch the signed APK (st1 run id shown; for st2 use 52578702496) (WSL; the cloud session could not download it because the blob host was blocked):
```
cd "/mnt/e/Projects/Ocarina ReTuned Stutter Study/builds" && gh run download 52574192593 -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed
```
Check runs: `gh api "repos/andrewjose/ocarina-retuned/actions/runs?branch=stutter-patches"`.

Install note: the signature differs from the official app, so the official app must be uninstalled first, which loses its app data; back up `saves/` first. The test builds install over each other without an uninstall (same certificate), st4 over st3 included.

## 14. Known issues and risks

- Both hardware results so far are negative: st1 did not help in its one run, cause unknown (9b.0); st3 changed nothing in its one run because neither of its mechanisms turned on (9c.0). st4's benefit is a hypothesis until the lines of section 12.0 are read.
- After the st4 log: if `RETUNED_RENDER_PATH` shows `sync2` missing as a KHR extension while `api` is 1.3, look at accepting core 1.3 in place of the extension names, which could bring NRI, and with it st3's path, back. If the remaining freezes are `ineligible_by_reason` blocks, prewarm those draw classes (the engine has a prewarm, off unless `OOT3D_PICA_PIPELINE_PREWARM=1`). If pop-in is too visible, raise the short wait or order the jobs.
- Why NRI and the pipeline libraries are missing on TurnipZ v0.5.0 is unknown: one cause or two (9c.0).
- st4, plain Vulkan path: draws that may never be left out (UI, shadows, stencil writes, depth-only, off-screen targets, guest-memory replays) still compile on the render thread, so short freezes there remain possible. The vertex family is off on this device, so there is no generic stand-in: objects pop in.
- st4: pipelines are now created on two preparation threads while the render thread may create others, all with one `VkPipelineCache`. The specification allows it; TurnipZ has not been seen doing it.
- st4: the short wait can cost up to 4 ms in a frame with new materials. After a scene change with dozens of them some still arrive 1 to 3 frames late even with warm caches.
- st4: leaving the app drops queued compiles; they are redone in the next session.
- Inherited from st3 and first exercised by st4: a left-out object can still cast its directional shadow (only when NRI is there), and is missing from a same-frame capture such as the pause background (9b.1).
- NRI's adapter lookup opens the stock `libvulkan.so` regardless of the selected driver (9c.0). Latent, not fixed.
- st3 compiles and links with the NDK in CI. Whether st4 does is what its build will show. Neither says anything about how it behaves on a device.
- Async mode: pop-in by design; a draw class wrongly treated as skippable would show as a missing or flickering object, and the switch turns it off. After the 8 s deadline a draw waits for a nice-8 thread (st4: at most one such wait a second).
- st3 checkpoint timing can lose up to 5 minutes of new pipelines on a hard kill (was 30 s).
- Fast cores and -O2 are opt-in and unmeasured; a failed -O2 rebuild leaves the game unable to start until setup succeeds.
- Hybrid mode may never have run on Android upstream, and does not on the tested device (no pipeline libraries).
- Preparation time and memory on a phone unknown; may be killed (mitigated by the auto-disable after 5 runs cut short, 3 in st1, and the `.off` switch).
- Patch 1: up to 30 s of new pipelines lost on a foreground hard kill; stray `*.tmp` possible; backgrounding write on the SDL event thread.
- Patch 2 and 3 do not apply without their predecessors; the reverse apply order of patch 1 vs the lifecycle script was not run.
- Generic-program rendering may differ by one colour step on a few pixels; costs more GPU until specialised programs are ready.
- Draws outside the uber path's coverage still wait (section 10).
- Every Turnip driver swap invalidates the pipeline cache and repeats the preparation screen; every app update (new shaderc fingerprint) discards the SPIR-V cache and the family file.
- The seed headers adapt logic from upstream's `build_vertex_artifacts.cpp` and are marked GPL-3.0-or-later like upstream (a note for the maintainer, not legal advice).
- Log export: untested on a device; raw logs in a shared folder; 12-file limit (section 9a).
- Nothing has been sent upstream: no issue, PR or comment; maintainer not contacted.

## 15. Dead ends

- Putting upstream's vertex pack back: undoes ReTuned's deliberate non-redistribution decision.
- Preparing pipeline parts during Android game preparation: impossible, needs a Vulkan device on the selected Turnip driver inside the game process; upstream's "Forge" helper is not available to ReTuned.
- Generating the family inside Android's Python preparation stage: it cannot run the host (Python plus bundled clang only).
- Route (c), upstream's private capture corpus: depends on title-derived packs.
- Fetching issue #56: rate-limited; symptom taken from the brief.
- Texture, driver loader and hot-path explanations: checked, ruled out (section 4).
- Collecting the test evidence with logcat alone: the engine's lines go to the redirected stderr file, not logcat (section 9a).

## 9e. st5 first field report (Flip 2, TurnipZ, 2026-12-29)

- Stutter: Andrew saw none after rebuilding the cache (first impression; the longer-session frame stats were not collected, the log copied was the launch log and holds no `RETUNED_FRAME_STATS`).
- New observation: brief black flashes on already-loaded objects (cuttable bushes), triggered by panning the camera, repeatable at the same angles. They stay with async OFF, so they are not caused by st5's skipping. Unknown whether older builds show it (not tested on st4).
- Upstream: coccofresco/TriAevum issue #96 "Flickering objects" (open) may be the same bug; its text was not read. Check it first when this is resumed.
- Open: HUD preset bug (Remake then ReFramed keeps manual jump = X) is unfixed.
