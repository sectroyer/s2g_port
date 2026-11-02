# Sound and music — partial

## SOUND.LST effects

55 type-1 items: `u32 length`, `u8 data[length]`.

- 54 items are headerless 8-bit unsigned mono PCM (silence = 0x80). Sample rate
  to be confirmed (expected 11025 Hz).
- 1 item is an XMIDI file (IFF `FORM XDIR`).

## Music (SNG_*.DAT)

`DATA/SOUNDDAT/SNG/SNG_0001.DAT` … : Miles XMIDI files
(`FORM XDIR` / `CAT XMID` / `FORM XMID` with `TIMB`, `EVNT` chunks).
To be converted to Standard MIDI on load and played through a software synth.
Details to be documented with the converter (M7).

`DATA/SOUNDDAT/SAM/` is empty in this installation.
