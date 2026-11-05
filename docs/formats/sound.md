# Sound and music — verified (format), partial (which effect plays when)

## SOUND.LST effects

55 type-1 items: `u32 length`, `u8 data[length]`.

- 54 items are headerless 8-bit unsigned mono PCM (silence = 0x80).
- The game plays each effect with its own settings (a table of 71 entries,
  index = effect): a volume (out of 127; 100 is usual, the forest birds
  only 8..13), a variation v and a playback rate in Hz (6000..22000; 0
  means 11000). With v > 0 the volume and the rate are each changed by a
  random amount of up to ± v/2. *In the port* the effects volume of the
  options scales them all.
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

## Which effect plays when

Effect n is `SOUND.LST` item n + 50 (slots 51–114 hold effects 1–64).

**Work and fight sounds** come from the animations (see [anim.md](anim.md)):
- 3: an axe blow;
- 35: a tree falling;
- 51 and 53: blows in fights;
- 55: being hit.

**Drawing sounds**: while drawing, the game also sounds
- 46 for a fire at its frame 0;
- 27 for a mill whose sails are at frame 6, one time in four;
- 34 for a boat carrier at its stroke (frame 1);
- 27 for ships, one time in 30 (not in the port yet).
*In the port* each plays at most once a frame.

**Ambient sounds** depend on what is on screen. While drawing, the game
counts visible trees, ducks (animal species 6), sheep (species 8), water
triangles (terrain groups 7 and 8) and the pigs it draws at pig farms. Then:

| count | threshold | effect |
|---|---|---|
| ducks | 1 | 0x2D |
| pigs | 1 | 0x24, 0x2A, 0x2B, or none |
| trees | 2 | 0x25–0x29 (0x29 twice as likely) |
| water | 3 | 0x30, 0x31, 0x32, or none |
| sheep | 3 | 0x2C |

The first kind that wins plays. A kind wins with chance 1/51, or 1/21,
1/16, 1/11, 1/8 once its count is above 3, 6, 9, 12 times its threshold.

In the port this is checked once per game step.

## Playing the music without a system synthesizer

On macOS the songs (converted to Standard MIDI) play through the system's
synthesizer. Elsewhere (and with `--soft-synth`) the port plays them with a
small synthesizer of its own (`src/platform/music_synth.cpp`) through SDL
audio, 44100 Hz stereo: 32 voices; each General MIDI program family (groups
of eight) is a band-limited wave (sine, triangle, saw or square; two slightly
detuned ones for strings, choir and pads) through a two-pole low-pass whose
cut-off follows the note and the velocity (and the envelope for plucked
sounds), with an attack/decay/sustain/release envelope. Channel 10 is drums:
bass drums and toms as pitch sweeps, snares as noise with a body, hats and
cymbals as quiet band-passed noise, other percussion as a short knock.
Channel volume, expression, pan, pitch bend and the sustain pedal are
followed; a soft limiter keeps the mix in range. A test renders all 14 songs
and checks that none is silent, out of range or harsh (most of its energy in
the highest frequencies). It sounds simpler than a
sampled synthesizer, but it plays the game's songs on every system.
