# RESUME: Ocarina ReTuned stutter fix, st4

Short hand-over. Details: [README.md](README.md), then level 3 (sections 9c, 12.0, 13, 14).

## State

- st1: run once on a Snapdragon 865 handheld with TurnipZ. No improvement. No log.
- st2: built and signed, never run.
- st3: branch `stutter-review-st3`, build commit `60b513b585ed802541e8ccb1de9fc036ffeda07e`, signed APK SHA-256 `dca072a6d5f97f39f474b9899263d23b55b0c9761ca13be89347617248fc98c4` (runs: host 52616903981, game-patch 52616907800, app 52619728737, sign 52620203455). **Run once, 2026-12-29**, Retroid Pocket Flip 2 (Snapdragon 865, Adreno 650), TurnipZ v0.5.0. As Andrew reported it from the log: stalls remained, async shaders and the vertex family never turned on, `reason=no_owned_draws`, no pipeline libraries.
- The st3 log and `FIELD-RESULT.md` are on the PC in `E:\Projects\Ocarina ReTuned Stutter Study\logs\st3-flip2-2026-12-29\`. The session that wrote st4 could not reach the PC and read neither them nor `DUET-HANDOFF-st4.md`. A session that can should read them and check the statements in level 3, section 9c.0 against the log.
- st4: branch `stutter-st4`, commits `18b08fd` (skip until ready on the plain Vulkan path) and `bdfa2e5` (short wait, spaced late waits, quick shutdown) on top of st3's `389412d`. Build commit `bdfa2e54dc861fda1851087b3321b912564d6888`. Later commits on the branch are docs only. **Not run on a device.**
- BUILD-STATUS-ST4: built and signed by CI on 2026-12-29 (Pacific time): host run 52639911546, game-patch run 52639914589, app run 52642289910, sign run 52642736543. Signed APK SHA-256 `0ddf2873672a639799e396bbd009ce6cc4c2f31b4f9e0a96cb7a9301ef4d7bc0`, certificate `1df7dcc083788bfc23d2c6f94663a5d0e404d1faa1f189fc12a57daa9c497292`.
- Checked for st4: unit tests including job tests on real threads under address, undefined-behaviour and thread sanitizers; clean double application of the patch scripts to TriAevum `17218b0`; differential syntax check; the 295-test suite with its 3 known failures; two separate reviews, no blocker.
- Not verified: anything on a device, concurrent pipeline creation on TurnipZ, pop-in, frame times.
- Open question: why NRI (and with it owned draws) is missing on that device, and whether that and the missing pipeline libraries have one cause. The st4 log line `RETUNED_RENDER_PATH` answers it.

## Commands

On the PC clone, first get the branch:
```
git fetch origin && git checkout stutter-st4 && git pull --ff-only
```
Tests (three known failures on the unmodified base: `test_linux_preparation_abi` x2, `test_open_font` x1; run as a normal user, as CI does):
```
PYTHONPATH=src python -m unittest discover -s tests -p 'test_*.py'
```
Apply the patch scripts to a clean engine checkout (TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce` at `$ENGINE`); run it twice to check it is repeatable:
```
git -C "$ENGINE" checkout -q . && git -C "$ENGINE" clean -fdq
bash tools/ci/prepare_android_engine.sh "$ENGINE"
```
The st4 job tests by hand, with sanitizers:
```
g++ -std=c++20 -Wall -Wextra -Werror -pthread -fsanitize=address,undefined -Itools/native tests/async_raw_jobs.cpp -o /tmp/t && /tmp/t
g++ -std=c++20 -Wall -Wextra -Werror -pthread -fsanitize=thread -Itools/native tests/async_raw_jobs.cpp -o /tmp/t && /tmp/t
```
Full build, all four stages at the one build commit (do not push to the branch while they run):
```
gh workflow run android-native-host.yml -R andrewjose/Ocarina-ReTuned --ref stutter-st4
gh workflow run remaining-hosts.yml -R andrewjose/Ocarina-ReTuned --ref stutter-st4 -f platform=game-patch
gh workflow run android-native-app.yml -R andrewjose/Ocarina-ReTuned --ref stutter-st4 -f host_run=<host id> -f host_revision=bdfa2e54dc861fda1851087b3321b912564d6888 -f guest_run=<game-patch id>
gh workflow run sign-apk.yml -R andrewjose/Ocarina-ReTuned --ref main -f app_run=<app id>
```
Fetch the signed APK (WSL):
```
cd "/mnt/e/Projects/Ocarina ReTuned Stutter Study/builds" && gh run download 52642736543 -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed
```

## Next steps

1. Done: the build. A new build needs all four stages again.
2. Download the signed APK, check its SHA-256 and that the certificate is `1df7dcc0...7292` (same as st1 to st3), put it in the builds folder.
3. Device test, level 3 section 12.0: install over st3; "Clear shader caches at next start", restart; play 5 minutes; Home; take the newest `Download/ReTuned` file. Then the comparison run with "Show objects as soon as their shaders are ready" off and the caches cleared again. Then one more start with the switch on and no clear.
4. Read the log against the table in 12.0: `RETUNED_BUILD st4 ... async=on:raw_vulkan`, `RETUNED_ASYNC_SHADERS state=on ... path=raw_vulkan`, `RETUNED_RENDER_PATH`, `RETUNED_FRAME_STATS`.
5. Decide from the log:
   - `nri_reason` or the `sync2` field shows synchronization2 missing as an extension: look at accepting core Vulkan 1.3 in place of the extension names, which could bring NRI and st3's path back.
   - The remaining freezes are `ineligible_by_reason` blocks: prewarm those draw classes.
   - Pop-in is too visible: raise the short wait (2 ms a job, 4 ms a frame) or order the jobs.
   - `raw_async_failed` above 0 or `RETUNED_RAW_ASYNC` lines: read the result code first.
6. Update the project tracker and the study folder's own `RESUME.md` on the PC with the st4 build runs and the test result.

## Known and not fixed

- Draws that may never be left out still compile on the render thread on this path.
- A left-out object can still cast its directional shadow (only when NRI is there) and is missing from a same-frame capture such as the pause background.
- NRI's adapter lookup always opens the stock `libvulkan.so` (NRI `Creation.cpp:318`). Non-fatal as far as traced.
