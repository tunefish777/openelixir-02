# Known issues

Issues of the stock LXR-02 firmware that OpenElixir-02 knowingly keeps, or that are still open. The
IDs refer to the firmware review by jhw in
[erica-synths/lxr-desktop-app#3](https://github.com/erica-synths/lxr-desktop-app/issues/3).

## Kept on purpose (stock sound)

- **S-B6: internal shuffle also shuffles the MIDI and analog clock outputs.** The clock outputs come
  from the same shuffled 96 ppq ticks as the steps, so a device synced to the clock outputs follows
  the shuffle. Kept as in the stock firmware (decision 2026-10-26).

## Known limitations

- **P7: pulling the SD card during an access hangs the unit.** The SD driver waits without a timeout.
  Not planned to be fixed: don't remove the card while it is being read or written.
