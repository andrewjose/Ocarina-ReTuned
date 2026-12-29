# Ocarina ReTuned shader-stutter fix: documentation

Current test build: **v1.0.0-st2** (st1 plus log export without adb). Never run on a device.

Three levels, same facts, different depth. Pick the one that fits you.

| Level | File | For |
|---|---|---|
| 1 | [1-overview.md](1-overview.md) | Anyone who just plays games: the problem, what the patches do, what you will notice, honest caveats |
| 2 | [2-engineer.md](2-engineer.md) | Software engineers who do not know game dev: shaders, pipeline caches and uber-shaders explained by analogy, how the cause was found, options A to E and what was chosen |
| 3 | [3-deep-technical.md](3-deep-technical.md) | Graphics developers and reverse engineers: file and line references, the `retuned_vertex_family_v1.bin` format, hooks, kill switches, log lines, log export internals, verified vs not verified, device test plan, CI recipe, dead ends |

## One-paragraph summary

Ocarina ReTuned (Android, built from the user's own game) freezes about half a second whenever new visuals appear. Cause (proven from source): ReTuned removed a game-derived shader pack that the engine's no-wait fallback needs, so every new shader is compiled while the frame loop waits. A second likely cause: the driver's compile caches are only saved on clean shutdown. Three patches (checkpoint the caches, rebuild the removed pack on the device from the user's own game files, do that before the first play) aim to fix both. Test build st2 adds a fourth, unrelated change: the app copies its own logs to `Download/ReTuned/`, so a tester can send them without adb.

## Status

- Static source study plus patches. **Never run on a device.** The signed test APK `Ocarina-ReTuned-stutterfix-signed.apk` (st2, SHA-256 `69577d68286b0e299927ebc218f35b66e52dde53a79d03b36059ff8a0da1afc2`) was built by CI but has not been installed.
- Fork `github.com/andrewjose/Ocarina-ReTuned`. st2 is built from commit `1cb7eda36c5908d5f5e3edf49cc44f0c5f8fb44b` on branch `stutter-patches-st2`; later commits there only add these docs. st1 is branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818` (patch base: OTPR26/Ocarina-ReTuned `main` `508dc8e9cc57509595b92df9ace8d37ce731489a`; engine: coccofresco/TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce`).
- The test APK cannot be installed over the official app (different signature). The official app has to be uninstalled first, which deletes its data, so back up saves first. st2 installs over st1 (same signing certificate).
- Exported logs are raw, can contain file paths, and sit in the public Download folder. Nothing is uploaded. Look through a log before sharing it.
- Nothing has been sent to the upstream maintainers.

## Where the sources are

All in the parent folder, `E:\Projects\Ocarina ReTuned Stutter Study\` (WSL: `/mnt/e/Projects/Ocarina ReTuned Stutter Study/`):

- `REPORT.md`: findings, options A to E, option B deep dive, B2, device test plan (the source for all three docs)
- `RESUME.md`: build state, CI runs, commands
- `pipeline-cache-checkpoint.patch`, `learned-vertex-family.patch`, `first-session-vertex-family.patch`, `log-export.patch` (apply in this order; the last one is the st2 change)
- `e2e-synthetic-test.cpp`: end-to-end check on synthetic data
- `builds/`: signed APK download location

**Next step:** device test, starting with Step 0 in level 3 section 12 (needs no build; says whether this approach can help on the Turnip driver in use).
