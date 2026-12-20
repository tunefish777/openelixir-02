# OpenElixir-02

[![Build](https://github.com/tunefish777/openelixir-02/actions/workflows/build.yml/badge.svg)](https://github.com/tunefish777/openelixir-02/actions/workflows/build.yml)

Custom firmware for the Erica Synths LXR-02 drum machine. It is based on the open-source
[LXR V2 firmware](https://github.com/erica-synths/lxr-desktop-app) by Erica Synths.

> OpenElixir-02 is not official Erica Synths firmware and is not affiliated with or approved by
> Erica Synths. You install it at your own risk.

## Goals

- **Sound and timing come first.** Nothing has a higher priority than uninterrupted audio and a
  steady sequencer: menus, the display, the SD card and MIDI all wait for them.
- **More functionality, fully backwards compatible.** OpenElixir-02 extends what is already there.
  Kits, patterns and projects from the stock firmware load and play as before, the MIDI
  implementation is unchanged, and the update works with the stock bootloader.
- **The stock sound stays available.** Every change to the core sound of the unit comes with a
  switch in the config menu, so the stock sound is always one setting away.

## Features

### Flexible kit and pattern management
- Load full kits, single voices (hold LOAD + step button 1-7) and patterns from any project, and save
  kits and patterns into any project ("Change Project" at the top of the kit and pattern lists).
- The pattern load and save pages list all 64 slots with their names on the encoder. Lit step buttons
  show the slots with steps; the playing pattern blinks slowly, the next one fast.
- Patterns have names, and saving over a used slot asks for confirmation.

### Freely assignable voice engines
Each of the 6 voice slots can run any engine: drum, snare, cymbal or hi-hat (select a voice, then
SHIFT + KIT, or NRPN 98). The engines are saved in the kit; stock kits load with the stock engines.

Details for kits, patterns and engines: [docs/ENGINES.md](docs/ENGINES.md).

### Expanded sequencer
- **Step arp:** the flam substeps of a step can play a chord (Maj, Min, Dim, Aug and their sevenths) up
  or down, set per step with `chd` and `dir` next to flam and shift.
- **Song mode:** the song page shows the pattern names, the cursor and the playing slot, and
  `REP x01` to `REP x32` repeat the previous pattern before the song continues.

### New performance features
- **DJ filter** on the final mix, on the performance page: `dj` left of the center is a low-pass, right
  of it a high-pass, `res` sets the resonance.
- **LFOs on the whole unit:** an LFO can modulate the global sample rate or the DJ filter (target voice
  `Prf`).

### Improved workflow
- **Faster knobs:** hold SHIFT while turning a knob for bigger steps.
- **Note names** follow the MIDI convention (note 0 is C-1, 60 is C4).
- **Uninterrupted playback:** knobs, menus, loading and saving don't interrupt the audio or the
  sequencer.

### Misc.
- **Limiter:** voices and FX are summed in 32 bit and limited per output, so loud kits no longer
  hard-clip. Config menu "lim" switches it off for exactly the stock mix.
- **Bug fixes:** many stock firmware bugs fixed (MIDI, sequencer, SD card, memory corruption; most found
  in the firmware review by jhw in
  [erica-synths/lxr-desktop-app#3](https://github.com/erica-synths/lxr-desktop-app/issues/3)), a project
  save that can't lose the saved project, and about 10 % less CPU load. Stock issues kept on purpose:
  [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md).

The changes of each version are in the [release notes](https://github.com/tunefish777/openelixir-02/releases).

## Staged for next release / under test
In the main branch, not in a release yet; may still change.

- **Modal engine:** a fifth voice engine, a struck resonator with up to 24 tuned modes. The exciter is a
  mallet, a noise burst or a sustained "bow"; structure blends string, bar, drum-skin and bell
  overtones; damping, brightness, strike position, hardness and the number of partials (8-24) set the
  material. Filter, transient, amp envelope, drive, LFO and routing work as with the other engines; a
  long amp attack swells the strike. Select it like any engine (SHIFT + KIT, or NRPN 98 values 24-29).
- **Full value names:** clicking the encoder on a parameter shows the full name of its value (Sine,
  Lowpass, Acoustic kick, Ping-pong, ...) instead of the 3-character short name.
- **Wavetable Fix (test setting):** config menu "wtf" (2nd page), off by default. The
  saw, square, triangle and PWM waveforms pick a band-limited table per octave, but the stock firmware
  plays every note below 440 Hz from the same table. On, notes below 440 Hz get the table of their
  own octave: brighter, fuller low notes. Off keeps the stock choice of tables.
- **Wavetable interpolation (sound change):** the saw, square, triangle and PWM oscillators no longer
  read one sample into the next table at the end of each cycle, which added small clicks and spikes
  (mostly at high notes and on square waves). Same fix as the official firmware 1.8; kits using these
  waveforms sound slightly cleaner than before.
- **Fixes from the official firmware 1.8:** loading or morphing a kit no longer sends the MIDI NRPN
  and bank state stored in the kit as commands (could change an unrelated setting); pitch EG slope 0
  with pitch decay 127 no longer silences drums 1-3 and the snare; tracks stored as length 0 (16 steps)
  are handled in all places (longest track, flams, recording); a new project starts at its default
  tempo and settings instead of the previous project's.
- **Euclid fix:** the Euclidean pattern generator filled the first steps instead of spreading them
  evenly (stock bug, depended on how the compiler handled an undefined case).
- **Euclid up to 64 steps:** the pattern generator (SHIFT + PERF) starts at the track length of the
  voice, up to 64 steps, and `len` can go up to that length (stock: 16). As before, `len` sets the track
  length; the limit stays at the length the track had when the generator was opened. `stp` goes up to
  `len`, `rot` up to `len` - 1. 16-step tracks give the same patterns as before.

## Building and installing

```sh
cmake --preset release      # add -DARM_TOOLCHAIN_DIR=<toolchain>/bin if arm-none-eabi-gcc isn't on PATH
cmake --build --preset release
```

This creates `build/release/LXR_OpenElixir-02_V<version>.img`. Copy it to the SD card and install it
with the LXR-02's built-in updater (hold the encoder while switching on). The `LXR` prefix in the file
name is required by the updater.

Every push is also built on GitHub Actions: the firmware files are attached to each run in the
[Actions tab](https://github.com/tunefish777/openelixir-02/actions/workflows/build.yml), and the run
summary shows the memory usage compared with the stock firmware.

Requirements, build options, the memory map, troubleshooting and development details are in the
original firmware's README: **[README_LXR.md](README_LXR.md)**.

## Licence

GPL-3.0-only, with the additional terms in [NOTICE.md](NOTICE.md); see [LICENSE](LICENSE). "Erica
Synths", "LXR" and "LXR-02" are trademarks of Erica Synths, and the LXR hardware is their property.
