# Installing on an iPad or iPhone (free Apple ID)

Step by step, as done for an iPad mini 2 with iOS 12.5 and Xcode 16.4 on an
Apple silicon Mac; iPhones (iOS 16 and newer) take the same steps plus
Developer Mode (step 6). No paid developer account is needed. With a free Apple ID
the app runs for 7 days; then it is installed again the same way (step 9).

## 1. What you need

- A Mac with Xcode (from the App Store) and CMake (`sudo port install cmake`).
- The port's sources, the SDL3 source (3.4 or newer) and your own copy of
  The Settlers II Gold (the GOG edition works).
- An Apple ID and a USB cable for the iPad or iPhone.

## 2. Build SDL3 for iOS

In a folder of your own (here `ios/`, next to the SDL3 source):

```sh
cmake -S SDL3-3.4.20 -B sdl-build -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSDL_SHARED=OFF -DSDL_STATIC=ON -DCMAKE_INSTALL_PREFIX=$PWD/sdl-install
cmake --build sdl-build --config Release -- -sdk iphoneos
cmake --install sdl-build --config Release
```

## 3. The home screen icon

The icon is drawn from your own game files, so it is not in the repository.
Build the macOS version first (see the README), then:

```sh
tools/ios_icon.sh <macOS build>/src/s2g <your game folder> ios/icon
```

This writes `Icon76.png`, `Icon76@2x.png` and `Icon83.5@2x.png` into `ios/icon`.
Without it the app gets a plain white icon; everything else works.

## 4. The Xcode project

```sh
cmake -S <port sources> -B ios/build -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSDL3_DIR=$PWD/ios/sdl-install/lib/cmake/SDL3 \
  -DS2_IOS_ICON_DIR=$PWD/ios/icon \
  -DS2_BUILD_TESTS=OFF -DS2_BUILD_TOOLS=OFF -DS2_SANITIZE=OFF
open ios/build/s2g_port.xcodeproj
```

Options:
- `-DS2_IOS_TEAM=<team id>` signs with this team without choosing it in Xcode
  (step 7). The id is shown in Xcode's Signing & Capabilities after step 7.
- `-DS2_IOS_BUNDLE_ID=<id>` if Xcode says the identifier `org.s2g.port` is
  not available (every Apple ID needs its own, e.g. `org.s2g.port.yourname`).

## 5. Older iPads: Xcode's support files (iOS 12 to 14)

Xcode 16 only carries support files for iOS 15 and newer. For an older iPad,
Devices and Simulators shows it as *Offline* and the build says "Could not
locate device support files". The files for iOS 12 can be found on GitHub
(search for "iOS DeviceSupport 12.4"); the folder `12.4 (16G73)` holds
`DeveloperDiskImage.dmg` and `DeveloperDiskImage.dmg.signature`. They are
copied onto the iPad, so the Mac's processor does not matter.

With Finder:

1. Applications, right-click Xcode, **Show Package Contents**.
2. Open `Contents/Developer/Platforms/iPhoneOS.platform/DeviceSupport`
   (folders 15.0 to 16.x are there).
3. Drag the `12.4 (16G73)` folder in while holding Option (copies it),
   confirm with your password, and rename it to `12.4`.
4. Copy it once more and rename that copy to your iPad's version without the
   last number, e.g. `12.5` for iOS 12.5.8.
5. Quit Xcode (Cmd+Q) and open it again.

## 6. Connect the iPad

1. Connect it with the cable, unlock it and tap **Trust** on the iPad.
2. Xcode, Window, **Devices and Simulators**: the iPad is shown; wait while it
   is "preparing" until it is ready.
   On iOS 16 and newer the device also needs **Developer Mode**: Settings,
   Privacy & Security, **Developer Mode** (at the bottom), on; the device
   restarts; unlock it and confirm **Turn On**. The switch appears only after
   Xcode has connected to the device: if it is missing, press **Run** once
   (step 8; it may fail) and look again. Until then Xcode says "Developer Mode
   disabled" or "Waiting to reconnect".
3. Xcode, Settings, **Accounts**, **+**, Apple ID: sign in. It is shown as
   "Your Name (Personal Team)".

## 7. Choose the team (first time only)

In the project window: the project navigator on the left, the **s2g**
target, the **Signing & Capabilities** tab, **Team**: your Personal Team.
Xcode makes the certificate and the profile by itself.

(Running cmake again resets this choice; pass `-DS2_IOS_TEAM=<team id>` then.)

## 8. Install and run

1. At the top of the window choose the scheme **s2g** and your iPad.
2. Press **Run** (the triangle, or Cmd+R).
3. The first time the iPad refuses to open it ("Untrusted Developer"). On the
   iPad: Settings, General, **Device Management** (Profiles & Device
   Management; on newer iOS **VPN & Device Management**), your Apple ID
   under Developer App, **Trust**. Then start it from its icon.

## 9. The game's files

The app has no game files of its own; it shows a message until they are there.
First make a folder with only what the port needs, and the CD's music already
converted to MP3 (the iPad cannot read the CD image itself):

```sh
s2dump --game-dir <your game folder> ios-folder ios/game
```

(`s2dump` is built with the macOS version, in `<build>/tools/`.) Without a CD
image in the game folder there is no `music` folder, and the game plays its
MIDI songs.

1. Finder, the iPad in the sidebar, the **Files** tab.
2. Drag the contents of `ios/game` (`Data`, `Gfx`, `music`, `S2.exe`, `Video`,
   `Worlds`, ...) onto **S2G_Port**.
3. Close the app on the iPad (app switcher) and start it again.

Or from the command line, together with the app: see the next section.

## 10. Installing from the command line (any iOS version)

Instead of Xcode's Run (steps 6 to 9), `tools/ios_install.sh` installs the app
and copies the game folder in one go. It needs no download of Xcode's iOS
platform and works with old iPads as well (Xcode 16 runs apps only on iOS 17
and newer by itself). It uses libimobiledevice's tools, once:

```sh
sudo port install ideviceinstaller
```

Build the signed app (the team id as in step 4; `-allowProvisioningUpdates`
lets Xcode make or renew the profile):

```sh
cmake -DS2_IOS_TEAM=<team id> ios/build
cmake --build ios/build --config Release --target s2g -- -sdk iphoneos -allowProvisioningUpdates
```

Then, with the device connected by USB, unlocked and trusting the Mac:

```sh
tools/ios_install.sh ios/build/src/Release-iphoneos/S2G_Port.app ios/game
```

- Without `ios/game` it only installs (or updates) the app; the files on the
  device stay.
- Before every install it copies the app's settings and saved games to the
  Mac (`~/Library/Application Support/S2G_Port/ios-backup/<UDID>/<date>`), and
  puts them back when the app on the device has none.
- `-r` removes the app first (only after that copy worked) and then installs
  and puts the saves back: with a free Apple ID, iOS refuses to update an app
  while three such apps are on the device. Give the game folder again then.
- Copying again replaces files of the same name; saved games and settings are
  kept.
- With several devices connected, choose one: `-u <UDID>` (list them with
  `idevice_id -l`).
- The first start on a device still needs **Trust** in Settings (step 8).

### Another device

A free Apple ID's profile lists the devices the app may run on, and Apple
registers a device only when Xcode builds for it. So for a new iPad or iPhone,
once:

1. Xcode needs its iOS platform for that (Settings, **Components**, the iOS
   entry, about 8 GB with the simulator; Xcode also offers it in a dialog
   when Run needs it). Older devices also need the support files of step 5.
2. Connect the device, unlock it, tap **Trust**; in Xcode's **Devices and
   Simulators** wait until it is ready. On iOS 16 and newer turn on
   Developer Mode (step 6).
3. In the project, choose the device at the top and press **Run**. This
   registers it and makes a new profile with all your devices.
4. Build again as above and install with `-u <UDID>`. Check that the device
   is in the profile first:

```sh
security cms -D -i ios/build/src/Release-iphoneos/S2G_Port.app/embedded.mobileprovision | grep -A5 ProvisionedDevices
```

If the install says `ApplicationVerificationFailed` ("A valid provisioning
profile for this executable was not found"), or Xcode "Unable to install"
with code -402620395, the device is not in the profile yet. Building with
cmake alone keeps the old profile; once the device is ready and in Developer
Mode, this also registers it without the Run button (delete the built
`S2G_Port.app` first):

```sh
xcodebuild -project ios/build/s2g_port.xcodeproj -scheme s2g -configuration Release \
  -destination "platform=iOS,id=<UDID>" -allowProvisioningUpdates \
  -allowProvisioningDeviceRegistration build
```

The profile Xcode makes may list only the new device; build once like this
for every other device while it is connected to add it back. A free
Apple ID allows a few devices and 3 apps at a time.

### Updating over Wi-Fi (iOS 17 and newer)

A device paired with Xcode ("Connect via network" in Devices and Simulators)
takes an update without the cable, keeping the game's files and saves:

```sh
xcrun devicectl list devices                                  # the device's identifier
xcrun devicectl device install app --device <ID> ios/build/src/Release-iphoneos/S2G_Port.app
```

Unlock the device first. This makes no copy of the saves on the Mac (the
script does); older iPads need the cable and the script.

## Playing with fingers

- Tap: what a mouse click does. Drag: scroll the map. Pinch: zoom.
- Two fingers tapped together (short, without moving): the houses' names on
  or off (the key C); while a road is being laid out, it stops the road
  instead. Three fingers: the houses' status (the key S).
- A window's title bar: drag it to move the window; tap it twice quickly to
  close the window (as its close button does).
- The map window (the globe on the bar) has a second row of buttons on touch
  screens: pause (P), double speed (V), to the headquarters (H) and back to
  the last place (B).
- On the start screens a two-finger tap goes back, as Esc does (e.g. out of
  the credits at once).
- A road is also stopped the game's way: tap its end (or the start flag) and
  choose the stop button.
- Windows are drawn half as large again as on a computer and the bar at the
  bottom twice as large; tooltips appear above the button touched.
- When the app goes into the background (home button, another app) a game
  being played is saved into the autosave slot, as iOS may end the app
  there; after a new start the main menu's "continue last game" carries on
  from it (or load it from the load window's last slot).
- Other apps' sound (music, videos) pauses while the game is in front, and
  may go on when you leave it (Music, Spotify and podcasts do; YouTube stays
  paused by design). The phone's silent switch mutes the game.
- The options window has no full-screen and quit buttons there (the app is
  always full screen), so it fits above the bar.
- The same layout on a Mac, to try it out: `s2g --touch-ui`, at an iPad's
  size with `--window-size 1024x768` (every window was checked so).

## 11. After 7 days

A free Apple ID signs the app for 7 days; then it no longer opens. It stays
installed with all its files: the game files, saved games and settings.
Connect the iPad, build again (a new profile for 7 days) and press **Run** in
Xcode (step 8) or run `tools/ios_install.sh` with the app only (section 10);
the new copy replaces the old one and keeps the files.

## As a framework (for embedding in another app)

`-DS2_IOS_FRAMEWORK=ON` (default OFF) builds `S2G_Port.framework` instead of
the app. It needs SDL3 as a shared framework (the embedding app ships the one
copy of SDL), and exports only SDL's four main callbacks (`SDL_AppInit`,
`SDL_AppIterate`, `SDL_AppEvent`, `SDL_AppQuit`), which the embedding app
calls. The framework is not signed here; the embedding app signs it.

```sh
cmake -S SDL3-3.4.20 -B sdl-shared-build -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_FRAMEWORK=ON \
  -DCMAKE_INSTALL_PREFIX=$PWD/sdl-shared-install
cmake --build sdl-shared-build --config Release --target install -- -sdk iphoneos CODE_SIGNING_ALLOWED=NO
# SDL (3.4.10 to 3.4.20 at least) installs the framework's CMake config apart from its targets:
cp sdl-shared-install/SDL3.framework/Versions/A/Resources/CMake/SDL3Config*.cmake \
   sdl-shared-install/SDL3.framework/Resources/CMake/

cmake -S . -B build-ios-fw -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0 -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DS2_BUILD_TESTS=OFF -DS2_BUILD_TOOLS=OFF -DS2_SANITIZE=OFF -DS2_IOS_FRAMEWORK=ON \
  -DSDL3_DIR=$PWD/sdl-shared-install/SDL3.framework/Resources/CMake
cmake --build build-ios-fw --config Release --target s2g -- -sdk iphoneos
nm -gU build-ios-fw/src/Release-iphoneos/S2G_Port.framework/S2G_Port   # the four SDL_App* only
```

The embedding app passes `--documents <folder>` in `argv` to keep the game's
files apart from its own (see the README): the game is then looked for in that
folder, and its settings and saves go to `<folder>/S2G_Port`.
Everything else such an app needs (the game data, the files to back up, the
icon, the Info.plist keys, shared saved games) is in `ios/EMBEDDING.md`.

## Where the saves are

The app keeps its settings and saved games in its files' folder
**S2G_Port** (Finder, the iPad, Files, S2G_Port, S2G_Port; or the Files app on
the iPad), so they can be copied off the device. Deleting the app on the iPad
deletes them with it: copy them first, or let `tools/ios_install.sh` do it
(it copies them to the Mac on every install).
