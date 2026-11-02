# Text — verified

## ENG text archives

Files: `DATA/TXT/*.ENG`, `DATA/TXT3/*.ENG` and others starting with `E7 FD`.
(The extension is `.ENG` even in this Polish edition; the content is Polish.)

```
u16  magic = 0xFDE7
u16  count
u16  unknown = 1
u32  size                    = file size - 10
u32  offset[count]           relative to byte 10; 0 = no string
...  NUL-terminated strings
```

## Plain text files

`DATA/ONLINE/HELP*.ENG` (in-game help pages) and `DATA/TXT2/CREDIT*.ENG` are
plain text with CRLF line endings (no header). `DATA/MISSIONS/*.RTX` are plain
text mission scripts (`[SECTION]` headers, `!COMMAND args` lines).

## Character encoding

Bytes index font glyphs directly (see [font.md](font.md)). This edition mixes:

- Polish letters at Windows-1250 positions (e.g. `0x8C` Ś, `0x9C` ś, `0xB9` ą,
  `0xBF` ż, `0xB3` ł, `0xE6` ć, `0xEA` ę, `0xF3` ó, `0x9F` ź),
- German umlauts at code page 437 positions in a few credits (`0x81` ü,
  `0x8E` Ä, `0x94` ö).

Conversion to UTF-8 (for tools/logging) uses a table built from both; the game
renderer never converts — it draws byte → glyph.
