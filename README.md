# PokoType

Cute, relaxing typing sounds — but only in the apps you pick.

PokoType is a tiny native Windows tray utility (`poko.exe`, one file, no installer, no runtime). Tick the
apps you want in its settings window, and every key you press there gets a soft little sound. Everywhere
else it stays silent and does nothing at all.

- **Three built-in sounds**, embedded in the exe: *Water Droplet*, *Cream* and *Gura*.
- **Enter has its own sound** in every pack: a deeper drop, a warm bell, a small rising chime.
- **Arrow keys** make a much quieter tick, and only when the text cursor actually moves.
- **Mouse buttons** (optional, off by default) get their own soft click.
- **Held keys** keep sounding only while they are really changing text (see below).
- **Organic feel**: each key press varies in pitch by about ±1.5% and slightly in loudness. A limiter keeps
  bursts of overlapping keys from clipping.
- **Your own sounds**: pick any `.mp3`, `.wav`, `.ogg` or `.m4a` file with a file browser.
- **Lives in the tray**: closing the settings window does not quit the app.
- The interface is shown in Japanese on a Japanese Windows, in English otherwise.

## Install

Download the installer from the [Releases](../../releases) page and run it:

- `PokoType-<version>-x64.msi` for 64-bit Windows (most PCs)
- `PokoType-<version>-x86.msi` for 32-bit Windows

It installs to *Program Files* and adds a Start menu shortcut. To remove it, use *Settings > Apps*.
The installers are built by GitHub Actions from the tagged source
([.github/workflows/release.yml](.github/workflows/release.yml)).

## Build

Requirements: Windows 10 or 11, Visual Studio 2022 (or the Build Tools) with the *Desktop development with
C++* workload, and CMake 3.20+ (the one bundled with Visual Studio is fine).

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The result is `build\Release\poko.exe`. It is statically linked against the C++ runtime, so that one file
is all you need to copy somewhere and run.

With Ninja, from a *x64 Native Tools Command Prompt*:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

You can also open the folder directly in Visual Studio (*File > Open > Folder*) and build the `poko` target.

## Use

1. Run `poko.exe`. The first time, the settings window opens on its own.
2. On the right, tick the apps that should make sounds. The list shows every app that currently has a
   window open. For an app that is not running, use **Add an app** and either browse to it or just type its
   name (for example `notepad.exe`).
3. On the left, pick a sound (it plays a preview) and set the volume.
4. Close the window. PokoType keeps running in the notification area.

Tray icon: left-click opens the settings, right-click shows the menu (on/off, sound, settings, quit).
The icon turns grey while PokoType is switched off. Starting `poko.exe` a second time just opens the
settings of the copy that is already running.

Switch on **Mouse button sounds** to also hear a soft click for mouse buttons pressed inside a target app
(right and middle buttons are pitched slightly differently). The mouse is only watched while a target app
is focused and the option is on.

Switch on **Start with Windows** to have PokoType start quietly in the tray when you sign in. This adds a
per-user entry under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` (no administrator rights needed);
switching it off removes it. If you move `poko.exe`, the entry is corrected the next time you run it.

## Your own sounds

Besides the three built-in sounds you can register any number of **presets** (up to 30), each a named set
of your own audio files. In the settings window:

- **+ New preset** adds one, selects it and lets you type its name straight away.
- Click a preset in the list (or pick it from the tray menu) to use it.
- Click its name to rename it (or press F2); the round `x` beside the name deletes the preset. Your audio
  files are never deleted.

Each preset has four slots:

| Slot | Played for |
| --- | --- |
| **Keys** | regular keys |
| **Enter** | the Enter key |
| **Click** | mouse buttons (when *Mouse button sounds* is on) |
| **Arrows** | arrow keys moving the text cursor (played quietly) |

Every slot is optional: one left empty plays the *Water Droplet* sound for that slot.

Click a slot to browse for a file; the new sound is previewed straight away. The small
`x` on a slot forgets the file. PokoType remembers where the file is rather than copying it, so keep it in
place.

- `.wav` (8/16/24/32-bit PCM or float) is read directly.
- `.ogg` (Vorbis) is decoded by the bundled public-domain [stb_vorbis](third_party/stb_vorbis.c).
- `.mp3` and `.m4a` are decoded by the codecs that ship with Windows (Media Foundation), which is only
  loaded when such a file is actually used.
- Only sounds of 3 seconds or less can be picked; a longer file is refused with a message.

## Editing the built-in sounds

The built-in sounds are ordinary WAV files in [res/sounds/](res/sounds/). They are embedded into `poko.exe`
when it is built, so to change one, replace the file and build again.

```text
res/sounds/
  droplet/    key.wav enter.wav      Water Droplet
  cream/      key.wav enter.wav      Cream
  gura/       key1.wav ... enter.wav Gura
  common/     click.wav              left / right mouse button (all packs)
              button.wav             every other mouse button: middle, back, forward (all packs)
              move.wav               arrow keys (all packs)
```

- **One key sound per pack**: the variety between key presses comes from the app, which plays `key.wav` at
  one of a few pitches (never the same one twice in a row): about ±1 semitone for *Water Droplet* and up to
  +2 semitones for *Cream*. The steps are the `keySteps` lines in `LoadSoundPack` in
  [src/sounds.cpp](src/sounds.cpp).
- **Gura is the exception**: its key and Enter sounds are never pitched (no steps, no random variation, no
  lower Space / Backspace). Give it variety by adding recordings: `gura/key1.wav`, `gura/key2.wav`, ...
- **Extra recordings (optional)**: any further file whose name starts with `key` (`key2.wav`, ...) is
  picked at random as well, up to 8; the same goes for `enter*`, `click*`, `button*` and `move*`.
- **Format**: uncompressed WAV, 8/16/24/32-bit PCM or 32-bit float, any sample rate, mono or stereo. Audio
  beyond 8 seconds is cut off.
- **Level**: files are played as they are, without normalising. The stock files peak at about 0.8
  (−2 dBFS); matching that keeps the packs equally loud.
- **What else the app does to them**: ±1.5% random pitch, Space and Backspace a little lower, auto-repeat
  and arrow keys quieter. `common/click.wav` is played a little lower for the right button than the left,
  `common/button.wav` a little lower for the back / forward buttons than the middle one, and
  `common/move.wav` slightly differently per arrow direction.
- The folder names are fixed (they map to the three built-in sounds in the settings window); adding a new
  folder does not create a new built-in sound.

A small synthesiser in [tools/gen_sounds.cpp](tools/gen_sounds.cpp) can write a full set of starter sounds.
To get them back (this **overwrites** the files in `res/sounds`):

```bat
cmake --build build --config Release --target gen_sounds
build\Release\gen_sounds.exe res\sounds
```

## When a held key makes sound

A fresh key press always makes a sound. Auto-repeat (holding a key down) is different: holding Backspace in
an empty field, or holding a key while no text field is focused, does nothing — so it should be silent.

PokoType cannot read other apps' text, but Windows apps announce every move of the text cursor as an
accessibility event. So a repeated key (and every arrow key) sounds *when the cursor moves in response to
it*:

- Held letters, Backspace, Enter, arrows: one sound per character actually typed, deleted or moved over.
  They go quiet at the start of the text, or when nothing editable has focus.
- Held **Delete** removes text without moving the cursor, so there is no way to tell whether it is still
  deleting anything. It sounds once per press and does not repeat.
- Shift, Ctrl, Alt, Win and the lock keys sound once per press and never repeat.
- An app that never reports a text cursor (some terminals and custom-drawn apps) cannot be judged at all,
  so held keys always sound there.

## Settings file

Preferences are saved to `%APPDATA%\PokoType\config.ini` whenever you change something:

```ini
[PokoType]
Enabled=1
Volume=30
MouseButtons=0
SoundPack=#0
PresetCount=1
Targets=Code.exe|notepad.exe

[Preset0]
Name=Rainy day
KeySound=C:\Users\me\Music\pop.mp3
EnterSound=
ClickSound=
MoveSound=
```

`SoundPack` is either the name of a built-in sound or `#N` for the preset in `[PresetN]`.

## How it stays light

- **The keyboard hook only exists while a target app is focused.** A `SetWinEventHook`
  (`EVENT_SYSTEM_FOREGROUND`) callback looks up the foreground process name and installs the
  `WH_KEYBOARD_LL` hook only if it is one of your targets, and removes it again the moment focus moves on.
  The text-cursor watcher follows the same rule and only listens to that one process. In every other app,
  PokoType never sees a keystroke and never wakes up.
- **The audio stream only runs while something is audible.** The engine uses WASAPI in shared, event-driven
  mode at the device's smallest period for low latency. It opens the output on the first key press and stops
  it after one second of silence; in between, its thread sleeps on an event.
- **Only the selected sound is in memory.** The settings window is drawn with GDI+, which is loaded when
  the window or tray menu first opens; the window itself is destroyed when closed.

## Good to know

- **Apps running as administrator**: Windows does not deliver keystrokes from elevated windows to normal
  programs. To get sounds in an elevated app, run `poko.exe` as administrator too.
- **Store apps** (Calculator, the new Notepad, ...) are matched by their real process name, not
  `ApplicationFrameHost.exe`; they show up correctly in the list.
- PokoType never records, stores or sends what you type. The hook only reads the key code to tell Enter,
  Space, Backspace and the arrows apart from everything else.

## Building the installers yourself

With the .NET SDK installed (for the WiX tool pinned in `.config/dotnet-tools.json`):

```bat
powershell -ExecutionPolicy Bypass -File tools\build_release.ps1 -Version 1.0.0
```

This builds both architectures and writes the two `.msi` files to `dist\`.

## License

The source code is released under the [MIT License](LICENSE).

The audio files in `res/sounds/` are **not** covered by the MIT License. They remain subject to the terms
of their respective creators:

- *Water Droplet* and *Cream* are based on free sound effects by Taira Komori
  (<https://taira-komori.jpn.org/>).
- The *Gura* sounds are fan-made clips; all rights belong to their respective owners.

If you fork or redistribute this project, check those terms yourself or replace the files with your own
(see *Editing the built-in sounds*).

## Credits

- Icons inside the app are from [Lucide](https://lucide.dev) (ISC licence), drawn from their SVG path data
  by a small path renderer in [src/ui.cpp](src/ui.cpp). The shark is the one exception: Lucide has no
  shark, so it is drawn in the same style.
- Ogg Vorbis decoding: [stb_vorbis](third_party/stb_vorbis.c) by Sean Barrett (public domain / MIT).

The licence texts are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md); ship that file with the exe.

## Project layout

```text
CMakeLists.txt
src/
  main.cpp        entry point, tray icon and menu, foreground / keyboard / text-cursor hooks
  settings.cpp    settings window (custom drawn)
  ui.cpp          palette, fonts, GDI+ drawing helpers, Lucide icon renderer
  audio.cpp       WASAPI output, voice mixer, pitch variation, limiter
  sounds.cpp      embedded built-in sounds, WAV / Media Foundation loading
  ogg.cpp         Ogg Vorbis loading (wraps stb_vorbis)
  focus.cpp       foreground process lookup, running-app list
  config.cpp      INI persistence
res/
  poko.rc         icons, version info
  poko.exe.manifest   visual styles + per-monitor DPI awareness
  poko.ico, poko_off.ico
  sounds/         the built-in sounds as WAV files (embedded at build time)
third_party/
  stb_vorbis.c    Ogg Vorbis decoder by Sean Barrett (public domain / MIT)
tools/
  make_icon.ps1   regenerates the two .ico files
  gen_sounds.cpp  regenerates the stock WAV files (optional build target)
```
