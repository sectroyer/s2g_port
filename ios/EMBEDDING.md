# Embedding the game in another iOS app

What an app that embeds S2G_Port as a framework needs to know. The standalone
app (docs/ios.md) is unaffected by any of this.

## 1. Build

Needs SDL3 as a shared `SDL3.framework` for iOS, built from the 3.4.20
release (the version this was tested with); docs/ios.md, "As a framework",
shows how to build it and the fix SDL's installed CMake files need.

```sh
cmake -S . -B build-ios-fw -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DS2_BUILD_TESTS=OFF -DS2_BUILD_TOOLS=OFF -DS2_SANITIZE=OFF -DS2_IOS_FRAMEWORK=ON \
  -DSDL3_DIR=<SDL3.framework>/Resources/CMake
cmake --build build-ios-fw --config Release --target s2g -- -sdk iphoneos
```

Result: `build-ios-fw/src/Release-iphoneos/S2G_Port.framework`, unsigned (the
embedding app signs it). It links `@rpath/SDL3.framework/SDL3` and contains
no SDL code.

## 2. Framework

- File: `S2G_Port.framework/S2G_Port`.
- Bundle id: `<S2_IOS_BUNDLE_ID>.framework`, by default `org.s2g.port.framework`.
- `nm -gU build-ios-fw/src/Release-iphoneos/S2G_Port.framework/S2G_Port` shows
  exactly:
  ```
  _SDL_AppEvent
  _SDL_AppInit
  _SDL_AppIterate
  _SDL_AppQuit
  ```

## 3. Files inside the app bundle

none. The framework reads nothing from any bundle; everything is either
built in or comes from the game data (4) and the user folder (5).

## 4. Game data the user supplies

The user's own copy of The Settlers II Gold Edition (the GOG edition works);
it can't be shipped. It is prepared on a Mac with the port's macOS build:

```sh
s2dump --game-dir <game folder> ios-folder <out>
```

`<out>` then holds `Data`, `Gfx`, `Video`, `Worlds`, `S2.exe`, `Readme.txt`
(as in the game folder) and, if the game folder has the CD image, `music`
(the CD's tracks as MP3). About 145 MB: Data 29, Gfx 9, music 38, Video 31,
Worlds 35, S2.exe 2.

Where the game looks: in `<documents>` itself and in every folder up to two
levels below it, the first one holding the game. So `<documents>/Data`, …
works, and so does `<documents>/Settlers II/Data`, …. Names are found in any
letter case (`DATA`, `Data`, `data`). The files checked are:
`DATA/RESOURCE.IDX`, `DATA/RESOURCE.DAT`, `DATA/IO/IO.IDX`, `DATA/IO/IO.DAT`,
`DATA/MAPBOBS.LST`, `DATA/MAP_0_Z.LST`, `DATA/CBOB/ROM_BOBS.LST`,
`DATA/BOBS/CARRIER.BOB`, `DATA/BOBS/JOBS.BOB`, `DATA/TXT/NAMES.ENG`,
`GFX/PALETTE/PAL5.BBM`, `GFX/TEXTURES/TEX5.LBM`.

Missing: a message box explains how to copy the game folder onto the device,
and `SDL_AppInit` returns `SDL_APP_FAILURE`. Without `music` the game plays
its MIDI songs; without `Video` the intro films are skipped.

The standalone app's Documents has the same layout, so its contents can be
copied into `<documents>` as they are (and back).

## 5. Files the game writes

All in `<documents>/S2G_Port/` (created at the first start); nothing is
written anywhere else, the game data included. One exception: a saved game
being shared is written to the system's temporary folder
(`$TMPDIR/s2g-share/`) for the share sheet.

| File | What | |
|---|---|---|
| `config.ini` | settings: game folder, window, sound, controls | user data |
| `save01.s2s` … `save10.s2s`, each with `.map`, `.info`, `.post`, `.view` beside it | the saved games | user data |
| `autosave.s2s` (+ the same four) | the automatic save, also written when the app goes into the background | user data |
| `quicksave.s2s` (+ the same four) | the quick save | user data |
| `campaign.dat` | which campaign missions are open | user data |
| `options.dat` | the game's own options window | user data |
| `worlds/` | maps made in the editor | user data |
| `world.dat` | the last free game's settings | user data |
| `tables.dat` | tables read from the game data | regenerated |
| `music/` | CD tracks imported from a CD image | regenerated (from the CD image) |

Back up the whole `<documents>/S2G_Port/` folder.

## 6. Icon

Not in the repository: drawn from the user's own game files.

```sh
tools/ios_icon.sh <macOS build>/src/s2g <game folder> <icon folder>
```

writes `Icon60@2x.png` (120 px), `Icon60@3x.png` (180), `Icon76.png` (76),
`Icon76@2x.png` (152) and `Icon83.5@2x.png` (167). The largest is
`Icon60@3x.png`, 180 px. Without it: no icon.

## 7. Info.plist keys

From `src/app/Info.ios.plist.in`:

- `UISupportedInterfaceOrientations` and `…~ipad`: landscape left and
  right only. The screens are laid out for landscape.
- `UIRequiresFullScreen` true, `UIStatusBarHidden` true, `UILaunchScreen`
  (empty dict): the whole screen on iPhones, no status bar.
- `UIFileSharingEnabled` and `LSSupportsOpeningDocumentsInPlace` true: the
  user copies the game data into Documents with Finder or the Files app.
- `CFBundleDocumentTypes` and `UTExportedTypeDeclarations`: saved games
  are shared as one `.s2gsave` file. The type is `<bundle id>.save`,
  conforms to `public.data`, extension `s2gsave`. The app owns it, so AirDrop,
  Mail, Messages and Files open such a file with the app. The host declares
  the same type with the same extension. Keeping the standalone app's
  identifier, `org.s2g.port.save`, lets files go both ways between the two.
  See "Saved games shared" below for what the host does with the file.
- No network, camera, microphone or other permission texts.

### Saved games shared

Both ways work with no code in the host beyond the following:

- **Sending**: the save window's share button packs a slot into
  `$TMPDIR/s2g-share/<title>.s2gsave` and shows the system share sheet on
  the game's own SDL window (its root view controller). The host doesn't
  need to do anything, as long as it doesn't cover that window with its own
  view controllers while the game runs.
- **Receiving while the game runs**: SDL's app delegate turns the "open
  this file" request into `SDL_EVENT_DROP_FILE`. The host passes that event
  to the game's `SDL_AppEvent` like any other. The game copies the file into
  the first free slot under `<documents>/S2G_Port/` and opens the load
  window. This needs the host to run on SDL's own app delegate (an SDL app
  itself), so the request reaches SDL at all.
- **Receiving while the host shows its own menu** (or starts because of
  the file): the host starts this game with `--import-save <file>` added to
  `argv`, next to `--documents <dir>`. The game copies it into a free slot
  and starts at the load window instead of the intro.
- **Started by the file** (standalone app, not running): the game reads
  the file from the launch options itself, because on iOS 12 SDL loses it.
  Inside a host this stays empty (the framework is loaded after launch), so
  the host passes the file with `--import-save`. A host on SDL's app
  delegate has the same iOS 12 problem itself. A file arriving both at
  start and as an event is taken in once.
- AirDrop, Mail and Messages files arrive in the host's own
  `Documents/Inbox`, outside `<documents>`. The game only reads them; the host
  may delete them once the game has started.
- All ten slots taken: the file is not taken in. Received while the game
  runs, the load window still opens. Given as `--import-save`, the game
  starts as usual with the intro.

## 8. Run-time requirements

- iOS 12.0 and newer, arm64. Tested on an iPad mini 2 (iOS 12.5, 1 GB) and
  iPhones with iOS 16 and newer, as the standalone app; the framework itself
  is not yet tested inside a host.
- Memory: fits on a 1 GB device.
- `argv`: `--documents <dir>` (an absolute path is best; a relative one is
  taken from the current folder), and `--import-save <file>` when a shared
  game is to be taken in. With only these two the game starts as the
  standalone app does: intro, then main menu. Any other option of the
  desktop game starts it differently (straight into a map, a test screen,
  …), so pass none.
- The game calls `SDL_Init` itself and sets its own hints, among them
  `SDL_HINT_AUDIO_CATEGORY` = `AVAudioSessionCategorySoloAmbient` (other
  apps' sound pauses, the silent switch mutes it). It turns the audio session
  off when going into the background and on again in front.
- When going into the background it writes the autosave.
- Starting it a second time in the same process (after `SDL_AppQuit`) is not
  tested; one game per process start is the safe use.

## 9. Checking it works

1. With an empty `<documents>`: the message about copying the game shows,
   and the game ends without a crash.
2. Copy `<out>` from 4 into `<documents>`, start again: the intro film plays
   (tap to skip), then the main menu with music.
3. Start a free game, build a road, save into slot 1 from the save window.
4. Quit and start again: slot 1 loads and the road is there; the settings
   changed in the options window are kept.
5. `<documents>/S2G_Port/` holds `config.ini` and `save01.s2s`; nothing new
   outside `<documents>` (apart from `$TMPDIR`).
6. Share slot 1 from the save window (to Files, say), then open that
   `.s2gsave` with the host: the load window opens with the game in a free
   slot.

On a Mac the same is checked without a device (temporary folders; the
user's own folders stay untouched):

```sh
s2g --documents <a> --export-save 1 --screenshot <a.bmp>     # <a> holds the game and a save in slot 1
s2g --documents <b> --import-save $TMPDIR/s2g-share/<title>.s2gsave --menu --screenshot <b.bmp>
cmp <a>/S2G_Port/save01.s2s <b>/S2G_Port/save01.s2s           # same save
```
