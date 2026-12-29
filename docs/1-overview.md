# Ocarina ReTuned stutter fix: plain-language overview

Level 1 of 3. This one is for anyone who just plays games. No technical background needed.
(Level 2 is for software engineers: [2-engineer.md](2-engineer.md). Level 3 is for graphics and reverse-engineering people: [3-deep-technical.md](3-deep-technical.md).)

## What this is about

Ocarina ReTuned is an Android version of *Ocarina of Time 3D* that is built from your own copy of the game. People have reported that it freezes for about half a second the first time something new shows up on screen: a new room, a new enemy, a new effect. Music cuts out during those freezes too. Once you have seen that thing, it usually does not freeze for it again (in the same session).

This project is a set of changes (patches) to ReTuned that aim to reduce those freezes. It is **a test build, not a finished fix.** The current one is **st2**: the same freeze fixes as the first test build (st1), plus an easy way to get the log files.

## Why the freezes happen

Every kind of surface in the game (grass, water, a glowing sword) is drawn by a tiny program that runs on your phone's graphics chip. Before the phone can use a new one, it has to be built ("compiled") for your exact chip. That building takes a moment.

The engine ReTuned is based on has a clever trick to hide that moment: it draws the new thing with a generic, all-purpose version right away, and builds the exact version quietly in the background. Nobody notices.

ReTuned removed a data pack that this trick depends on, because that pack is derived from the game and the project does not want to hand out game-derived data. With the pack gone, the trick cannot work, so the game simply stops and waits for each new program to be built. That is the freeze. Music stops because the sound is made by the same part of the game that is waiting.

There is a second, smaller problem. The phone's graphics driver can save what it has already built so it does not have to repeat the work next time. The engine only saves it when the app shuts down in an orderly way. Android apps are often just swiped away or closed in the background, so that save may never happen, and some of the work gets repeated every session. (This second one is likely but not proven without a log from a real device.)

## What the patches do

There are three patches for the freezes, applied in order:

1. **Save progress as you go.** Every so often (at most every 30 seconds, and when you switch away from the app), the game saves what the graphics driver has built, instead of waiting for a clean shutdown. This helps later sessions. It does nothing for the very first time you see something.
2. **Rebuild the missing pack on your own phone.** Instead of shipping the removed pack, the game now builds the equivalent from the game files you installed yourself and keeps it on your phone. That lets the "draw with a generic version first" trick work again.
3. **Do that rebuilding before you first play.** So the first session is covered too, not just later ones.

Nothing game-derived is added to the app or to the code. The material is created on your phone from your own game.

## New in st2: log files you can find

To tell whether the fix works, someone has to read the log the app writes. That log used to sit in a folder most file managers cannot open. st2 puts a copy where you can reach it, with no PC or special tools:

- **Where:** the `Download` folder, inside `ReTuned`. The files are called `ReTuned-log-` plus the date and time, ending in `.txt`.
- **When:** each time the app starts (that file is about your *previous* session), and about a second and a half after you leave the app with the Home button (that file is about the *current* session). Quitting from inside the game does not write one; start the app again and the new file covers the session you just finished.
- **How many:** the newest five are kept. Just opening the app also makes one, so send the log after each session instead of saving them up.
- **If the folder is not there:** the app falls back to its own private folder, `Android/data/io.github.otpr26.ocarinaretuned/files/logs/`.

**Privacy:** the log is the app's raw log. It names your device and may contain file paths from it. It sits in your public Download folder, where file managers and other apps with file access can read it, and it stays there if you uninstall the app. The app does not upload it anywhere; it only leaves your phone if you send it. Look through it first if that matters to you.

## What you will notice

- **The first launch will be slower to start.** You will see a "Preparing the renderer" screen with a counter ("Programs N / M"). This is the game building things up front so it does not have to stop later. How long it takes on a phone is **not known**. The author's guess is somewhere between 2 and 10 minutes, based on desktop numbers, but that is a guess.
- **After that, fewer freezes** for most things. Not zero. Some freezes have other causes (for example loading a big new area), and some visuals cannot use the generic shortcut and will still pause as before.
- **Later launches should prepare in seconds**, provided the first patch managed to save the driver's work.
- The generic version of a visual is slightly heavier on the graphics chip and can differ from the exact version by one colour step on a few pixels.

## Honest caveats

- **It has never been run on a phone.** It was written by reading the source code and checked on a computer without a graphics chip or a game. Whether it actually removes the freezes on a real device is a hypothesis until someone tests it.
- **It may not work on your phone at all.** The whole approach needs the graphics driver to support a certain feature. A quick log check (described in the other levels, "Step 0") tells you before you spend any time.
- **It replaces the official app.** The test build is signed with Andrew's own signing key, which differs from the official one, so Android will not install it over the official app. You have to uninstall the official app first, and that **deletes its data** (back up your saves first). If you already have st1, st2 installs over it and keeps your data, because both are signed with the same key.
- **The preparation could be too heavy for some phones.** If the app gets closed during "Preparing the renderer" three times, the feature switches itself off and the game behaves as it does today. There is also a manual off switch (an empty file named `retuned_vertex_family.off` in the cache folder).
- The log export is just as untested on a phone as the rest. If no file appears, that is worth reporting.
- It has not been sent to the ReTuned maintainers, and no release has been made. The source is in the fork named below.

## Where things are

- The st2 test APK is `Ocarina-ReTuned-stutterfix-signed.apk`, built from the fork `github.com/andrewjose/Ocarina-ReTuned`, branch `stutter-patches-st2`, commit `1cb7eda36c5908d5f5e3edf49cc44f0c5f8fb44b`. (st1 was branch `stutter-patches`, commit `ed70ac3f23ea3b6bd3df3da346b1c048e8003818`.)
- Everything is in `E:\Projects\Ocarina ReTuned Stutter Study\`. Start with [README.md](README.md).
