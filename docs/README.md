# Ocarina ReTuned shader-stutter fix: documentation

Current work: **st3** (this branch). Built and signed by CI on 2026-12-29 (build commit `60b513b`; runs and hash in RESUME.md). Not run on a device.

Three levels, same facts, different depth. Pick the one that fits you.

| Level | File | For |
|---|---|---|
| 1 | [1-overview.md](1-overview.md) | Anyone who just plays games: the problem, what the changes do, what you will notice, honest caveats |
| 2 | [2-engineer.md](2-engineer.md) | Software engineers who do not know game dev: shaders, pipeline caches and uber-shaders explained by analogy, how the cause was found, what st3 adds and why |
| 3 | [3-deep-technical.md](3-deep-technical.md) | Graphics developers and reverse engineers: file and line references, file formats, hooks, switches and marker files, every log line, log export internals, verified vs not verified, device test plan, CI recipe, dead ends |

[RESUME.md](RESUME.md) is the short hand-over: state, commands, next steps.

## One-paragraph summary

Ocarina ReTuned (Android, built from the user's own game) freezes about half a second whenever new visuals appear. Cause (proven from source): ReTuned removed a game-derived shader pack that the engine's no-wait fallback needs, so every new shader is compiled while the frame loop waits. A second likely cause: the driver's compile caches are only saved on clean shutdown. st1 carried three patches for this (save the caches during play, rebuild the removed pack on the device, do that before the first play). **st1 was run once and did not help** (below). st3 therefore adds a second, independent way out of the freeze (leave a new object out of the picture until its shader is ready), and above all makes the next test conclusive: numbers in the log, switches in the settings panel, and a log file that keeps the lines that matter.

## Status

| Build | What it is | Run on a device? |
|---|---|---|
| st1 | The three patches | **Yes, once**, on a Snapdragon 865 handheld with the TurnipZ driver. No improvement: the stutter remained, no preparation step was noticed, and audio crackle may be new. That device was new to the tester, so there is no earlier impression to compare the crackle with. **No log exists** of that run |
| st2 | st1 plus log export without adb | No |
| st3 | This branch: background shaders, measurements, test switches, audio fixes, two optional CPU settings, a better log export | No. Built and signed by CI on 2026-12-29 |

- Why st1 did not help is **not known**. Leading explanations, all unproven: the preparation ran but could not be seen (it happened behind the start menu, where st1 drew nothing about it); or it had switched itself off after launches it counted as unfinished; or the rebuilt pack was off or empty on this driver. Without a log none can be told from the others. st3 logs and shows each case.
- Checked for st3 so far: unit tests, clean and repeatable application of the patch scripts to the pinned engine, and a differential syntax check of the edited engine files against stand-in headers. CI then compiled, packaged and signed it. Nothing has run on a device. See level 3, section 11.
- Fork `github.com/andrewjose/Ocarina-ReTuned`. st1 is branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818`; st2 is branch `stutter-patches-st2`, build commit `1cb7eda36c5908d5f5e3edf49cc44f0c5f8fb44b`. st3 is branch `stutter-review-st3`, build commit `60b513b585ed802541e8ccb1de9fc036ffeda07e`, built and signed by CI on 2026-12-29. Patch base: OTPR26/Ocarina-ReTuned `main` `508dc8e9cc57509595b92df9ace8d37ce731489a`; engine: coccofresco/TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce`.
- The st2 APK `Ocarina-ReTuned-stutterfix-signed.apk` (SHA-256 `69577d68286b0e299927ebc218f35b66e52dde53a79d03b36059ff8a0da1afc2`) exists and was never installed. There is no st3 APK yet: st3 changes the engine patch scripts, so it needs the full build (level 3, section 13).
- A test APK cannot be installed over the official app (different signature). The official app has to be uninstalled first, which deletes its data, so back up saves first. The test builds install over each other (same signing certificate).
- Exported logs are raw, can contain file paths, and sit in the public Download folder. Nothing is uploaded. Look through a log before sharing it.
- Nothing has been sent to the upstream maintainers.

## Where the sources are

- This repository: the patch scripts (`tools/native/apply_*.py`, `tools/frontend/`), their headers, and the tests (`tests/`).
- On Andrew's PC, `E:\Projects\Ocarina ReTuned Stutter Study\` (WSL: `/mnt/e/Projects/Ocarina ReTuned Stutter Study/`) holds the original study: `REPORT.md` (findings, options A to E), its own `RESUME.md` (st1 and st2 CI runs), the st1 and st2 patches as files, `e2e-synthetic-test.cpp` and `builds/` for downloaded APKs. The study's `REPORT.md` and patch files describe st1 and st2; the `docs/` folder there is a copy of this one and covers st3.

**Next step:** download the signed APK, install, and do the test in level 3 section 12. One session with the exported log answers what the st1 run could not.
