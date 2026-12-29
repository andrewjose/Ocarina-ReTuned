# RESUME: Ocarina ReTuned stutter fix, st3

Short hand-over. Details: [README.md](README.md), then level 3.

## State

- st1: run once on a Snapdragon 865 handheld with TurnipZ. No improvement, no preparation noticed, possible new audio crackle. No log.
- st2: built and signed, never run.
- st3: branch `stutter-review-st3`, build commit `60b513b585ed802541e8ccb1de9fc036ffeda07e`, built and signed by CI on 2026-12-29. On top of the st2 branch (`63acd9a`). **Not run on a device.** Later commits on the branch are docs only.
- st3 runs: host 52616903981, game-patch 52616907800, app 52619728737, sign 52620203455. Signed APK SHA-256 `dca072a6d5f97f39f474b9899263d23b55b0c9761ca13be89347617248fc98c4`, same certificate as st1 and st2, so it installs over them. The host artifact expires after one day.
- Checked for st3: unit tests, clean double application of the patch scripts to TriAevum `17218b0`, differential syntax check of the edited engine files. The CI host build compiled and linked it with the NDK, and its unit tests passed there.

## Commands

Tests (three known failures on the unmodified base: `test_linux_preparation_abi` x2, `test_open_font` x1):
```
PYTHONPATH=src python -m unittest discover -s tests -p 'test_*.py'
```
Apply the patch scripts to a clean engine checkout (TriAevum `17218b0cfdb944645bb5cde5249f313dca7e53ce` at `$ENGINE`); run it twice to check it is repeatable:
```
git -C "$ENGINE" checkout -q . && git -C "$ENGINE" clean -fdq
bash tools/ci/prepare_android_engine.sh "$ENGINE"
```
One new C++ test by hand:
```
g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined tests/shader_cache_clear.cpp -o /tmp/t && /tmp/t "$(mktemp -d)"
```

## Next steps

1. Done 2026-12-29: branch pushed, st3 built and signed.
2. For any further build that changes engine scripts, a full build at one commit: `android-native-host.yml` (about 15 min) and `remaining-hosts.yml` with `platform=game-patch`, then `android-native-app.yml` with `host_run`, `host_revision`, `guest_run`, then `sign-apk.yml` on `main` with `app_run`. The st2 shortcut (reusing st1's host run) cannot be used. Level 3, section 13.
3. CI runs the tests as a normal user: run them that way locally too (one test failed only there).
4. Download the signed APK (`gh run download 52620203455 -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed`), install over st1/st2, and do the one-session test in level 3, section 12.0. Bring back the newest `Download/ReTuned/ReTuned-log-*.txt`.
5. Read KEY LINES against the table in section 12.0, then decide: keep async mode on by default or not, and whether the vertex family is worth keeping on this driver.
6. Update the project tracker and the study folder's own `RESUME.md` on Andrew's PC with the st3 build runs and the test result.
