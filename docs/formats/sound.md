# Sound and music — verified (format), partial (which effect plays when)

## SOUND.LST effects

55 type-1 items: `u32 length`, `u8 data[length]`.

- 54 items are headerless 8-bit unsigned mono PCM (silence = 0x80) at
  11025 Hz (the game's mixer channels are set to that rate).
- 1 item is an XMIDI file (IFF `FORM XDIR`).

## Music (SNG_*.DAT)

`DATA/SOUNDDAT/SNG/SNG_0001.DAT` … `SNG_0014.DAT`: XMIDI files, IFF
(big-endian chunk lengths, padded to even sizes):

```
FORM XDIR { INFO: u16 sequence count }
CAT  XMID {
    FORM XMID {
        TIMB: u16 n, n × (u8 patch, u8 bank)
        EVNT: the events
    } ...
}
```

`EVNT` differs from Standard MIDI in three ways:
- **Delays:** before an event, bytes below 0x80 are delays and add up (no
  variable-length numbers).
- **Notes:** a note-on (`9n note velocity`) is followed by its duration as
  a variable-length number, and there are no note-off events.
- **Running status:** never used; every event carries its status byte.

Meta events (`FF type length data`) and sysex are as in Standard MIDI;
`FF 2F` ends the sequence. Time runs at 120 ticks per second; tempo events
do not change that. Controllers 0x6E–0x78 are XMIDI's own (loops,
branches, banks).

The port converts each sequence to a format-0 Standard MIDI file:
- 60 ticks per quarter note at 500000 µs per quarter, which gives 120 Hz;
- every note gets a note-off at its end;
- XMIDI's own controllers and tempo events are dropped.

The songs use General MIDI orchestral instruments (strings, horns,
woodwinds). The first song lasts 2:11.

`DATA/SOUNDDAT/SAM/` is empty in this installation.
