# Open investigation: voice load from another project sometimes silent

Status: parked (2026-12-20). Nothing changed in the firmware for this yet.

## Report

Loading a voice from another project (LOAD + step 1-7, "Change Project") into a slot, e.g. Drum 1,
with the same engine as before, sequencer running: sometimes the loaded voice stays completely
silent. Loading the same voice slot from an adjacent kit of that project and then the desired kit
again can fix it. Full kit loads from other projects also give varying results.

## What was ruled out

- **The load itself is deterministic in the engine.** Host test (engine harness, 300 random kit
  combinations, engine unchanged): the slot after "current -> X" is byte-identical to the slot after
  "current -> Y -> X". The only differences are the `originalValue` fields of the slot's LFO target
  and its velocity modulator, which the sound engine does not use (`paramArray_setParameter()`
  re-sends `activeParameters`).
- **Nothing interrupts the load.** The SD read runs in a short background-audio window (TIM2
  renders audio and runs the sequencer); it ends before the voice is changed. The voice change and
  audio rendering then both run in the main loop. Encoder/button/LCD interrupts don't touch voices
  or parameters.
- **SD read errors are reported.** Polling reads with hardware flow control; CRC, timeout and
  overrun errors return `FR_DISK_ERR` and are shown (`menu_showSdError`).

## Remaining suspects (state a voice load deliberately does not reset)

1. **LFO phase of the slot keeps running.** A load changes the LFO settings but not its phase. A
   voice with a slow, non-retriggered LFO on volume, cutoff or `srt` can stay silent for a long
   time (LFO `frq` 10 = period of about 8 s, `frq` 0 = hours). Reloading only "fixes" it because the
   phase moved on.
2. **Velocity modulation keeps the last velocity** until the next hit.
3. **`srt` sample-and-hold counter** (`mixer_decimateBlock`) is not reset. At a low combined rate
   (voice `srt` x global `srt`) short hits can fall between two samples.

Not about the same voice, but found on the way:

- Other voices' LFOs that target the loaded slot keep modulating it (only targets of
  engine-specific parameters are cleared, and only when the engine changes). Host test: voice 2's
  LFO on voice 1's volume/cutoff keeps voice 1 silent after loading voice 1.
- A full kit load is applied over about 250 main-loop passes (`preset_morph_tick`), so hits during
  that time use a mix of old and new values; with `mrp` != 0 the kit is also mixed with the morph kit.
- Taken over from the official firmware 1.8 on 2026-12-20 (upstream 39928e1): kit loads and morphing
  sent the NRPN/bank transport slots stored in the kit as MIDI commands, which could change an
  unrelated setting (upstream saw voice 1's filter drive; here also NRPN commands such as track
  mutes 200-206 or the engine switch 98 would be possible). A candidate for varying full kit loads;
  voice loads never sent these slots.
- Silent SD cases: a short kit file pads missing parameters with 0 (volume 0 = silent), a failed
  read of the engine block falls back to stock engines without a message, and
  `SD_read()` waits for the card without a timeout (hang).

## Next steps when picked up again

- Get the `.snd` file of an affected kit (check the voice's LFO, velocity and `srt` settings).
- Ask: does an immediate reload of the same kit fix it, or only the detour? Silent also with the
  sequencer stopped and the voice triggered by hand?
- Candidate fixes: reset the slot's LFO phase (and the `srt` counter) on a voice load; send a full
  kit load at once instead of over many main-loop passes; report short kit files / engine block
  read errors; timeout for the card wait in `SD_read()`.
- Host tests used: scratch programs on top of `test/engine/main.c` (voice load via
  `kitEngines_loadVoice()`, slot state compare, cross-voice LFO case).
