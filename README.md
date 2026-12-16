# Cossacks Revived

[Italiano](README.it.md)

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/xsauroxplayer)

An unofficial patch for **Cossacks: European Wars** (GSC Game World, 2001) and its expansions **The Art of War** and
**Back to War** on Windows 10/11. It is applied to your own copy of the games: full screen at your monitor's
resolution, window mode, Alt+Tab that works, low CPU use, and a complete Italian translation of the two expansions,
which were never released in Italian.

![The expansions' menus in Italian](docs/screenshot.png)

## Play

1. You need your own copy of Cossacks: European Wars **1.15** (English). Tested with the English CD release
   updated to 1.15 (`dmcr.exe` md5 `dea74f413575793febca00c82b09b154`). The Steam and GOG editions are not tested
   yet.
2. Optional, the expansions: copy the folder of The Art of War (1.30) into `ArtOfWar\` and the folder of Back to War
   (1.35) into `BackToWar\`, both inside the European Wars folder. They must be versions that start without the disc
   (the original CDs' copy protection does not run on Windows 10/11).
3. Download `Cossacks-Revived.zip` from the [Releases](../../releases) page and extract it into the European Wars
   folder (the one with `dmcr.exe`), letting it overwrite the files.
4. Start **`Cossacks.exe`**, pick the game and the language.

![Launcher](docs/launcher.png)

Every game keeps its exe name `dmcr.exe`: the AI and mission DLLs look for it.

## What it does

- **Display:** our `ddraw.dll` draws the game's 8-bit picture with Direct3D 11 (GDI fallback). Borderless full
  screen or window (Alt+Enter), any resolution up to the monitor's (widths rounded down to a multiple of 32, as the
  game draws the land in 32-pixel columns), the 1024x768 menus scaled with sharp pixels.
- **Alt+Tab and the mouse:** the game no longer locks the cursor to its screen or moves it while in the background.
- **CPU:** the game's busy wait kept one core at 100%; now about 8%, same game speed.
- **Sound and speed:** the game's default settings had the sound at -40 dB and a slow pace; a new `mode.dat` gets
  sound and music at 75 and speed 25.
- **CD music:** the 16 CD audio tracks play from `music\track02.ogg` ... `track17.ogg` (Ogg Vorbis) if you put them
  there, in each game's folder.
- **Movies:** `Video\*.avi` (only on the German CD) play inside the game's picture, skippable.
- **Multiplayer menu without DirectPlay:** Windows 11 no longer asks to install the DirectPlay feature.
  `directplay=1` in the ini turns it back on for LAN games.
- **Translations:** a changed font no longer shifts every picture of the game (the font check crashed the Russian
  and German translations and garbled the Ukrainian one).
- **Italian for the expansions:** missions, briefings, units, menus and in-game texts of The Art of War and Back to
  War (about 4,600 texts), with the terms of the official Italian European Wars (FX Interactive) and its menu
  pictures. A few pictures stay in English (the Start button, campaign titles painted in backgrounds).
- **Launcher:** `Cossacks.exe` picks European Wars or an expansion and the language; "don't ask again" remembers
  the choice.
- **No registry:** the settings live in `CossacksRevived.ini` next to each game.

### Other languages for European Wars

European Wars in Italian, German, Russian or Ukrainian comes from the language packs listed in
[this Steam guide](https://steamcommunity.com/sharedfiles/filedetails/?id=1963696111). They are not in the patch:
`tools/build.py` turns them into `lang\<code>\` folders (see [Building](#building)), and the launcher then offers
them.

## Settings

`CossacksRevived.ini` (the launcher writes `language`, `game` and `ask`):

| Section | Key | Meaning |
|---|---|---|
| `[game]` | `language` | `en`, `it`, `de`, `ru`, `uk`: the files of a language are in `lang\<code>\` |
| `[launcher]` | `ask` | `1` = the launcher asks at every start, `0` = it starts the last choice |
| `[launcher]` | `game` | `ew`, `aow` (`ArtOfWar\`), `btw` (`BackToWar\`) |
| `[display]` | `mode` | `fullscreen` (borderless) or `window` |
| `[display]` | `game_resolution` | the first game's resolution, `WxH` or `auto` (then change it in Options) |
| `[display]` | `max_width`, `max_height` | largest resolution offered, `0` = the monitor's |
| `[display]` | `filter` | `sharp`, `smooth` or `nearest` |
| `[display]` | `integer_scale` | `1` = whole multiples only |
| `[display]` | `renderer` | `gpu` (Direct3D 11) or `gdi` |
| `[display]` | `fps` | frame limit for full-screen flips, `0` = none |
| `[mouse]` | `capture` | `1` = the cursor stays in the picture in full screen |
| `[audio]` | `music_volume` | CD music volume, percent |
| `[network]` | `directplay` | `1` = DirectPlay for LAN games |
| `[debug]` | `log` | `0` none, `1` `ddraw_log.txt`, `2` everything, `3` also every file opened |

## Known issues

- Not tested yet: the campaigns from start to end, saving and loading, LAN games.
- The Steam and GOG editions are not tested: their exes may differ from the ones above.

## Building

Requirements: Windows, Visual Studio 2022 (C++ x86 tools and CMake), Python 3.12+, 7-Zip, innoextract (for the
music).

```
build.bat
python tools\build.py [European Wars folder] [game folder]
powershell -ExecutionPolicy Bypass -File tools\make_dist.ps1
```

- `build.bat` builds `ddraw.dll`, `dplayx.dll`, the launcher and the test tool `deskrun.exe`.
- `tools/build.py` makes the game folder `game\` from an installed European Wars 1.15 (default `Cossacks\`), the
  language packs in `langpacks\` and the expansions and music of an installer in the repository folder (names and
  md5 at the top of the script; missing ones are skipped).
- `tools/it_expansions.py` builds the expansions' `lang\it\mods.gs1` from `translations/` (export, check, import,
  glossary).
- `tools/gsc.py` reads and writes the GSC archives.
- `tools/make_dist.ps1` writes `dist\Cossacks-Revived.zip`.

The details are in [NOTES.md](NOTES.md).

## Testing

- `[debug] log=2` writes everything to `ddraw_log.txt`.
- `tools/run_test.ps1` runs the game on a hidden desktop (muted, the cursor never touched) with scripted clicks and
  screenshots; `tools/sheet.py` puts the screenshots side by side.

## Credits

- Sean Barrett: stb_vorbis (public domain / MIT).
- FX Interactive: the Italian edition of European Wars, whose terms and pictures the expansions' translation reuses.
- The authors of the language packs and of the Steam guide.

## License

The patch's code is under the [MIT license](LICENSE). Cossacks and its data belong to their rights holders.

## Support

If you like this project, you can support me on [Ko-fi](https://ko-fi.com/xsauroxplayer).
