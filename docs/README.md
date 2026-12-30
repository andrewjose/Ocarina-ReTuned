# Ocarina ReTuned shader-stutter fix: documentation

Current work: **st4** (branch `stutter-st4`, build commit `bdfa2e5`). Not run on a device.

BUILD-STATUS-ST4: built and signed by CI on 2026-12-29 (Pacific time): host run 52639911546, game-patch run 52639914589, app run 52642289910, sign run 52642736543. Signed APK SHA-256 `0ddf2873672a639799e396bbd009ce6cc4c2f31b4f9e0a96cb7a9301ef4d7bc0`, same certificate as st1 to st3.

Three levels, same facts, different depth. Pick the one that fits you.

| Level | File | For |
|---|---|---|
| 1 | [1-overview.md](1-overview.md) | Anyone who just plays games: the problem, what the changes do, what you will notice, honest caveats |
| 2 | [2-engineer.md](2-engineer.md) | Software engineers who do not know game dev: shaders, pipeline caches and uber-shaders explained by analogy, how the cause was found, what st3 and st4 add and why |
| 3 | [3-deep-technical.md](3-deep-technical.md) | Graphics developers and reverse engineers: file and line references, file formats, hooks, switches and marker files, every log line, log export internals, verified vs not verified, device test plan, CI recipe, dead ends |

[RESUME.md](RESUME.md) is the short hand-over: state, commands, next steps.

## One-paragraph summary

Ocarina ReTuned (Android, built from the user's own game) freezes about half a second whenever new visuals appear. Cause (proven from source): ReTuned removed a game-derived shader pack that the engine's no-wait fallback needs, so every new shader is compiled while the frame loop waits. A second likely cause: the driver's compile caches are only saved on clean shutdown. st1 carried three patches for this (save the caches during play, rebuild the removed pack on the device, do that before the first play). **st1 was run once and did not help** (below). st3 therefore added a second, independent way out of the freeze (leave a new object out of the picture until its shader is ready) and made the test conclusive: numbers in the log, switches in the settings panel, and a log file that keeps the lines that matter. **st3 was run once and changed nothing**, and its log said why: on the test device neither mechanism turned on. The driver reports no pipeline libraries, and the engine's NRI layer was not in use, so every shader was compiled with plain Vulkan calls while the frame loop waited. st4 makes the leave-it-out mechanism work on that plain Vulkan path, with no pipeline libraries and no NRI needed, and logs why NRI is missing.

## Status

| Build | What it is | Run on a device? |
|---|---|---|
| st1 | The three patches | **Yes, once**, on a Snapdragon 865 handheld with the TurnipZ driver. No improvement: the stutter remained, no preparation step was noticed, and audio crackle may be new. That device was new to the tester, so there is no earlier impression to compare the crackle with. **No log exists** of that run |
| st2 | st1 plus log export without adb | No |
| st3 | Background shaders, measurements, test switches, audio fixes, two optional CPU settings, a better log export | **Yes, once**, on 2026-12-29, on a Retroid Pocket Flip 2 (Snapdragon 865, Adreno 650) with TurnipZ v0.5.0. No change, async never turned on: as Andrew reported it from the log, the stalls remained, async shaders and the vertex family stayed off, `reason=no_owned_draws`, no pipeline libraries |
| st4 | This branch: st3 plus skip-until-ready on the plain Vulkan path, a short wait so cached shaders draw at once, a log line that says why NRI is missing | No. Built and signed by CI on 2026-12-29 |

- Why st1 did not help was never established (no log). The st3 result makes one explanation likely for that device: the rebuilt pack cannot be used on a driver without pipeline libraries.
- The st3 log and Andrew's `FIELD-RESULT.md` are on his PC (`E:\Projects\Ocarina ReTuned Stutter Study\logs\st3-flip2-2026-12-29\`). The session that wrote st4 did not read them, nor his hand-over note `DUET-HANDOFF-st4.md`; it worked from his report of the result and from source.
- The st3 result corrects two st3 assumptions: that this driver offers pipeline libraries (upstream Turnip 25.2.8 source does, TurnipZ v0.5.0 on this device does not report them), and that async mode would turn on there.
- `no_owned_draws` is not caused by the missing libraries. It means the NRI layer, or its owned-draws part, did not come up. One driver gap (no Vulkan 1.2, or `VK_KHR_synchronization2` and `VK_KHR_dynamic_rendering` not offered as named extensions) would explain both symptoms; otherwise there are two causes. Unknown until an st4 log, which prints it in `RETUNED_RENDER_PATH`.
- Still synchronous in st4 on this device: draws that may never be left out (UI, shadows, stencil, depth-only, off-screen, guest-memory replays), so short freezes there remain possible. The vertex family stays off there, so objects pop in with no generic stand-in.
- Checked for st4: unit tests including job tests on real threads under address, undefined-behaviour and thread sanitizers, clean and repeatable application of the patch scripts to the pinned engine, a differential syntax check, the 295-test suite with its 3 known environment failures, and two separate reviews with no blocker. Not verified: anything on a device, concurrent pipeline creation on TurnipZ, pop-in, frame times. See level 3, sections 9c.7 and 11.
- Fork `github.com/andrewjose/Ocarina-ReTuned`. st1 is branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818`; st2 is branch `stutter-patches-st2`, build commit `1cb7eda36c5908d5f5e3edf49cc44f0c5f8fb44b`. st3 is branch `stutter-review-st3`, build commit `60b513b585ed802541e8ccb1de9fc036ffeda07e`, built and signed by CI on 2026-12-29. st4 is branch `stutter-st4`, commits `18b08fd` and `bdfa2e5` on top of st3's `389412d`, build commit `bdfa2e54dc861fda1851087b3321b912564d6888`. Patch base: OTPR26/Ocarina-ReTuned `main` `508dc8e9cc57509595b92df9ace8d37ce731489a`; engine: coccofresco/TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce`.
- The st2 APK `Ocarina-ReTuned-stutterfix-signed.apk` (SHA-256 `69577d68286b0e299927ebc218f35b66e52dde53a79d03b36059ff8a0da1afc2`) exists and was never installed. The st3 APK (SHA-256 `dca072a6d5f97f39f474b9899263d23b55b0c9761ca13be89347617248fc98c4`) is the one that was run. st4 needs the full build, like st3 (level 3, section 13).
- A test APK cannot be installed over the official app (different signature). The official app has to be uninstalled first, which deletes its data, so back up saves first. The test builds install over each other (same signing certificate).
- Exported logs are raw, can contain file paths, and sit in the public Download folder. Nothing is uploaded. Look through a log before sharing it.
- Nothing has been sent to the upstream maintainers.

## Where the sources are

- This repository: the patch scripts (`tools/native/apply_*.py`, `tools/frontend/`), their headers, and the tests (`tests/`).
- On Andrew's PC, `E:\Projects\Ocarina ReTuned Stutter Study\` (WSL: `/mnt/e/Projects/Ocarina ReTuned Stutter Study/`) holds the original study: `REPORT.md` (findings, options A to E), its own `RESUME.md` (st1 and st2 CI runs), the st1 and st2 patches as files, `e2e-synthetic-test.cpp` and `builds/` for downloaded APKs. The study's `REPORT.md` and patch files describe st1 and st2; the `docs/` folder there is a copy of this one. `logs/st3-flip2-2026-12-29/` holds the st3 field log.

**Next step:** download the signed st4 APK, install it over st3, and do the test in level 3, section 12.0 (plain version in level 1). Bring back the logs: the `RETUNED_RENDER_PATH` line decides what comes after.
