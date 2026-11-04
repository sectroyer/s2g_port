# The CD's music

The game's CD has, after its data track, the game's music as CD audio
tracks (the GOG edition: tracks 2–9, about 27 minutes). The game plays them
from the drive through its music window (CD player or MIDI player). An
installation on disk has only the data files; the GOG edition keeps an image
of the whole CD.

## The image

A cue sheet describes it: GOG's `SETTLERS2.ins` (a cue sheet under another
name) with `SETTLERS2.gog`, or any `.cue` with its `.bin` files (a rip of
the CD). S2G_Port looks for one in the top folder of the game.

- `FILE "name" BINARY` names the file of the tracks that follow.
- `TRACK nn AUDIO` / `TRACK nn MODE1/2352` starts a track; `INDEX 01 mm:ss:ff`
  is where it begins in its file, in frames (75 a second) of one sector.
- Sectors are 2352 bytes (`MODE1/2048` images: 2048). A track runs to the
  next track in the same file, the last one to the end of its file.
- Audio sectors are 16-bit little-endian stereo samples at 44100 Hz
  (588 frames a sector).

## The import

The first time S2G_Port starts with such a game folder, it converts the
audio tracks on a thread of its own into MP3 (MPEG-1 layer III, 192 kbit/s,
joint stereo, through the shine encoder) in the user's folder: `music/`
next to `tables.dat` (on macOS `~/Library/Application Support/s2g/s2g/music/`),
`trackNN.mp3` for each audio track and `tracks.txt`, the list written last
(an unfinished import is done again). The game's songs play until it is done;
then the tracks play one after another, round and round. `--midi-music`
keeps the songs.

The shine encoder plays 9/8 as loud as its input; the samples are scaled by
8/9 before encoding, so the MP3 is as loud as the CD. Playing uses the
minimp3 decoder (plain C, the same on every platform). The import itself is
for computers (macOS and Linux, x86_64 and arm64); a release build takes
about 6 seconds for the whole CD.

## The CD player and the MIDI player

The game's two music windows (F10, F11; texts 181 and 188):

- **CD player**: 222 pixels wide, a button (40×30, five in a row) for each
  audio track of the CD, numbered as on the CD (up to 50; the GOG CD 2–9),
  and below them, 160×20 each: *single track mode* (320), *normal CD
  player* (322), *random mode* (321) and *stop playback* (314). Without
  audio tracks it says *No audio tracks!* (315).
- **MIDI player**: 222×152, a button for each of the 14 songs and *stop
  playback*.
- A track or song button plays it (the other kind of music stops). When a
  track ends, the mode picks the next: single track mode plays it again
  (the game's default), the normal CD player the next one (after the last
  the first), the random mode one at random; choosing the random mode
  starts a random track at once.
- The game keeps which kind of music plays and the track with its saved
  games. *In the port* neither is saved, and the CD's music (where there is
  one) starts in the normal CD player's order; after a MIDI song the next
  one plays, as before.

`s2cdmusic GAME_DIR OUT_DIR` (in `tools/`) does the same import from the
command line.
