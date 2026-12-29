# RESUME: Ocarina ReTuned stutter fix, st3

Short hand-over. Details: [README.md](README.md), then level 3.

## State

- st1: run once on a Snapdragon 865 handheld with TurnipZ. No improvement, no preparation noticed, possible new audio crackle. No log.
- st2: built and signed, never run.
- st3: local commits on top of the st2 branch (`63acd9a`): `6578354`..`bed39c8`, `52676b8` "Make the test switches conclusive", and "Update the docs for st3". **Not pushed, not built by CI, not run.** Find the branch with `git branch --contains 52676b8`.
- Checked for st3: unit tests, clean double application of the patch scripts to TriAevum `17218b0`, differential syntax check of the edited engine files. No real compile.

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

1. Push the st3 commits to a branch of `andrewjose/Ocarina-ReTuned`. Then push nothing more until the build is done.
2. Full build at that one commit: `android-native-host.yml` (about 2 h) and `remaining-hosts.yml` with `platform=game-patch`, then `android-native-app.yml` with `host_run`, `host_revision`, `guest_run`, then `sign-apk.yml` on `main` with `app_run`. The st2 shortcut (reusing st1's host run) cannot be used. Level 3, section 13.
3. If the host build fails to compile, fix the st3 engine edits first: they have only been syntax-checked against stand-in headers.
4. Download the signed APK (`gh run download <sign run> -R andrewjose/Ocarina-ReTuned -n Ocarina-ReTuned-stutterfix-signed`), install over st1/st2, and do the one-session test in level 3, section 12.0. Bring back the newest `Download/ReTuned/ReTuned-log-*.txt`.
5. Read KEY LINES against the table in section 12.0, then decide: keep async mode on by default or not, and whether the vertex family is worth keeping on this driver.
6. Update the project tracker and the study folder's own `RESUME.md` on Andrew's PC with the st3 build runs and the test result.
