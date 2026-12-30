# Ocarina ReTuned stutter fix: plain-language overview

Level 1 of 3. This one is for anyone who just plays games. No technical background needed.
(Level 2 is for software engineers: [2-engineer.md](2-engineer.md). Level 3 is for graphics and reverse-engineering people: [3-deep-technical.md](3-deep-technical.md).)

## What this is about

Ocarina ReTuned is an Android version of *Ocarina of Time 3D* that is built from your own copy of the game. It freezes for about half a second the first time something new shows up on screen: a new room, a new enemy, a new effect. Music cuts out during those freezes too.

This project is a set of changes to ReTuned that aim to remove those freezes. It is **a test build, not a finished fix.**

## Where things stand

- **st1**, the first test build, **was tried once** on a Snapdragon 865 handheld with the TurnipZ graphics driver. **It did not help.** The stutter was still there, no "preparing" step was noticed, and the sound may have crackled more than before (the device was new, so that is not certain). No log file was saved, so nobody knows why it did not help.
- **st2** only added an easy way to get log files. It was never tried.
- **st3** added a second way to avoid the freezes, plus measurements and an easy log file. **It was tried once**, on 29 December 2026, on a Retroid Pocket Flip 2 with the TurnipZ v0.5.0 driver. **Nothing changed**: the freezes were still there. This time there was a log, and Andrew reported what it says: neither of the two freeze-avoiding features ever switched on. Each needs something from the graphics driver setup that this device did not provide.
- **st4** is the current work. It makes the "show it a moment later" feature work without the missing part. It has been built into an installable app, and **has not been tried on a device.**

## Why the freezes happen

Every kind of surface in the game (grass, water, a glowing sword) is drawn by a tiny program that runs on your phone's graphics chip. Before the phone can use a new one, it has to be built for your exact chip. That takes a moment.

The engine ReTuned is based on hides that moment: it draws the new thing with a generic, all-purpose version right away and builds the exact version in the background. ReTuned removed a data pack that this trick needs, because the pack is derived from the game and the project does not hand out game-derived data. Without it, the game stops and waits for each new program. That is the freeze. Music stops because the sound is made by the same part of the game that is waiting.

## What the changes do

**From st1 (still in st3):**

1. **Save progress as you go.** The game saves what the graphics driver has built during play (when things are quiet, about every two minutes, and when you leave the app), not only on a clean shutdown.
2. **Rebuild the missing pack on your own phone**, from the game files you installed, so the generic-version trick can work again. Nothing game-derived is added to the app.
3. **Do that before you first play.**

**New in st3:**

4. **Don't wait, show it a moment later.** If a new object's program is not ready, the game now leaves that one object out of the picture and keeps running. The object appears when its program is ready, usually a fraction of a second later. So in place of a freeze you may see something **pop in**. If it takes more than 8 seconds, the game waits for it the old way. A few kinds of drawing are never left out (shadows, menus, some effects), because leaving them out would look wrong for longer; those can still cause a short freeze.
5. **Background work stays in the background.** Building programs and saving caches now run at lower priority, so they should not take time away from the game and the sound.
6. **Sound.** One cause of clicks was found and fixed in the sound code (when the sound buffer overfilled, it cut to silence several times in a row; it now skips once and blends). Whether that was the crackle heard with st1 is **not known**. The log now counts every kind of sound fault, so the next test can tell.
7. **Numbers, not impressions.** Every 30 seconds the log records how long frames took and what the game waited for.
8. **Switches you can reach.** Settings > Graphics ends with a "Test options" group. Changes apply after you restart the app (save first):

| Switch | Normally | What it does |
|---|---|---|
| Show objects as soon as their shaders are ready (no freezes) | On | Item 4 above. Off = freeze as before |
| Prepare shaders on first launch | On | Items 2 and 3. Off = no rebuilt pack. On the Flip 2 with TurnipZ v0.5.0 this feature is off either way |
| Keep the game on the fast CPU cores | Off | Keeps the game on the phone's faster cores. Untested; may cost battery |
| Clear shader caches at next start | Off | One time: the next start throws away everything built so far, to test a "first time" run again. Switches itself off. Saves and settings are not touched |

**New in st4:**

9. **The same trick, the plain way.** On the Flip 2 the game draws through the basic route to the graphics chip, and st3's "show it a moment later" only knew the other route. st4 teaches it the basic one, so the building of new programs moves to the background there too.
10. **Things you have seen before show up at once.** On later starts the built programs are read back from storage, which takes a blink. The game now waits that blink (a few thousandths of a second) so the object is drawn right away. Right after entering a busy new place, a few objects may still show up one to three frames late.
11. **A line that says what the device is missing.** The log now records why the other route is not available on this device. That is the open question from the st3 run.

Two things stay as they were on this device. Menus, shadows and a few effects are never left out, so they can still cause a short freeze. And the "generic version" trick from item 2 stays off, because this driver lacks what it needs, so a new object is simply absent for a moment: it pops in.

There is one more optional setting with no switch: building the game code with stronger optimisation. It needs a file placed by hand and the game setup run again, and it is untested (level 2 explains).

## Log files you can find

- **Where:** the `Download` folder, inside `ReTuned`. Files are called `ReTuned-log-` plus the date and time, ending in `.txt`.
- **When:** each time the app starts (about your *previous* session), and a moment after you leave the app with the Home button (about the *current* session).
- **How many:** the newest 12 are kept.
- **What is in it:** a "KEY LINES" section at the top with the important results, then the full logs.
- **If the folder is not there:** the app falls back to `Android/data/io.github.otpr26.ocarinaretuned/files/logs/`.

**Privacy:** the log is raw. It names your device and may contain file paths. It sits in your public Download folder and stays there if you uninstall the app. The app does not upload it; it only leaves your phone if you send it.

## How to test st4

1. Install the st4 app over st3. No uninstall is needed, and your saves stay.
2. Go to Settings > Graphics > Test options and turn on "Clear shader caches at next start". Close the app and start it again.
3. Play for 5 minutes through different areas and a few fights. Watch for freezes, for objects that appear late or not at all, and listen to the sound.
4. Press Home and wait a few seconds. The newest file in `Download/ReTuned` is the log of that session.
5. For comparison: turn off "Show objects as soon as their shaders are ready", turn "Clear shader caches at next start" on again, restart, play the same route, press Home. That is a second log.
6. Turn the first switch back on, leave the clear off, and start once more. In areas you already visited, objects should not show up late.

Send both logs and what you saw. Level 3 says which lines to read.

## What you will notice

- On the start menu, a line at the bottom. On the Flip 2 with TurnipZ v0.5.0 expect "Shader preparation is off:" with a reason. On a driver that supports it: "Preparing shaders: 12 / 39 (keep the app open)", then "Shaders ready".
- If st4 does what it is meant to: new objects pop in a moment late in place of a freeze, mostly the first time you see them after clearing the caches.
- Probably still some freezes: big new areas load other things too, and some drawing cannot be postponed.
- If you pause in the very moment an object is not shown yet, it is also missing from the still picture behind the pause menu.

## Honest caveats

- **st4 has never been run on a device**, and both builds that were run (st1 and st3) did not help. Whether st4 does is a hypothesis.
- **Why the device lacks what st3 needed is not known.** It may be one missing driver feature or two unrelated ones. The st4 log has a line for it.
- What has been checked for st4: automated tests of the new logic on a computer, including tests that run the background work on real threads under tools that catch memory and threading mistakes; that the changes apply cleanly to the engine; that the edited engine files still parse; and two separate reviews, which found nothing that blocks a test. The installable app has been built and signed. Not checked: anything on a real device, including how much pop-in there is and how long frames take.
- With the generic-version trick off, a new object shows nothing at all until its program is ready. An object that is not shown yet may, on some setups, already cast its shadow.
- Pop-in is a trade: no freeze, but an object missing for a moment. On a slow start of a big area, several things may appear one after another.
- If the shader preparation is cut short five times in a row (app closed or killed), it switches itself off. Flipping the "Prepare shaders" switch resets that count.
- **It replaces the official app.** The test build is signed with Andrew's own key, so Android will not install it over the official app. Uninstalling the official app **deletes its data**; back up your saves first. Test builds install over each other.
- Nothing has been sent to the ReTuned maintainers, and no release has been made.

## Where things are

- The code is in the fork `github.com/andrewjose/Ocarina-ReTuned`: st1 on branch `stutter-patches`, st2 on `stutter-patches-st2`. st3 on `stutter-review-st3`, st4 on `stutter-st4`. Signed test APKs come from that repository's build runs.
- Start with [README.md](README.md).
