# Cossacks: European Wars 1.15: notes

Source: an installed `Cossacks\` folder (English, v1.15). Exe `dmcr.exe`, md5 dea74f413575793febca00c82b09b154, PE time
stamp 0x3aaca3d1, image base 0x400000. Decompilation: `decomp/dmcr/all.c` (Ghidra headless, `tools/ghidra/ExportDecomp.java`).

## Engine facts

- WinMain FUN_0044e475. Window class "Kernel", title "Game", WS_POPUP at screen size (FUN_0044ebfc).
- No CD check: section `icd0` is a CD-Guard leftover, `_CDGINIT_EnCD` (0x44ca01) only clears 0x591634.
- DirectDraw (FUN_0044f483): SetCooperativeLevel 0x11, SetDisplayMode(w, h, 8), only a primary surface. The game
  draws into its own buffer (0x9c8770, w*(h+128)) and copies it to the primary. **It keeps the pointer of one Lock of
  the primary and writes there for ever after, without Lock/Unlock** (video memory on the cards of its time): our
  ddraw.dll compares the 8-bit primary row by row every 15 ms (present.c, present_thread / convert_frame).
- Mode list (FUN_0044f31a): up to 32 8-bit modes with width >= 800; 640x480 hicolor for the movies.
- Menus always 1024x768; a game runs at mode.dat's resolution (FUN_00479c79 / FUN_00479d5e).
- The land is drawn in 32-pixel columns and 16-pixel rows (FUN_0045d72c(0, y, cols<<5, rows<<4)): with a width not
  a multiple of 32 the last column keeps leftovers (red band at 3440x1440 after Alt+Tab). Offered widths are rounded
  down to a multiple of 32 (3424x1440).
- mode.dat: "w h a6c73c a6d794 a6d794 a6d65c speed(a6de60, 50) 596ed4(5) 59162c(1) music(592fa8, 2)".
  The game's defaults are those (FUN at all.c ~39780). The shipped one had an invalid size (1024x480).
  Sound volume a6c73c: a sound plays at (100 - v) * -40 hundredths of dB (all.c ~56344), so the default 0 is
  -40 dB, hardly audible (user's report 2026-12-16: "no audio"); installs seen had 41 and 75. Speed:
  38 and 0 (no wait, ~35 turns/s here at 3424x1440), default 50 (~10/s, "very slow"). ddraw.dll
  writes a missing mode.dat with sound 75, music 75, speed 25 (~16 turns/s).
- Game turn pacing (FUN_0044d701, single player): busy loop of PeekMessage + GetTickCount until
  `speed*2` ms passed (speed 50 = 100 ms = 10 turns/s, the original pace). Our PeekMessageA hook sleeps 1 ms on an
  empty queue asked again within 0.5 ms: one core at 100% -> about 8%, same pace.
- WndProc FUN_0044a9d2: WM_ACTIVATEAPP sets 0x9c8364 (runs only while active; on reactivation re-inits DirectDraw);
  MM_MCINOTIFY -> next music track (FUN_00450f9a).
- The game calls ClipCursor (its screen) and SetCursorPos (centre) at menus and game starts (FUN_0044ca0d ...).
  Both act on the whole session: our hooks never pass ClipCursor on (confine_cursor alone clips, [mouse] capture=1,
  full screen, game in front) and SetCursorPos only while the game is in front, never in tests.
- Music: MCI CDAudio (FUN_00450c53), tracks 2..17 (Tracks.cd optional); volume via the mixer CD line. Emulated in
  cdaudio.c from `music\trackNN.ogg`. No tracks here (the installed copy has no CD).
- Movies: MCI AVIVideo of Video\cdv.avi, LOGO.avi, kz.avi (FUN_0054d470: open with the window as callback,
  MCI_WINDOW, MCI_PUT (0, top, 640, height), play with notify; end = MM_MCINOTIFY(1, device), FUN_0044a662) in
  640x480x16, only if the files exist. They come from the German edition's CD folder (Cinepak, PCM; Windows'
  iccvid.dll). MCI would draw them with GDI under our Direct3D picture: video.c plays them itself (AVIFile +
  AVIStreamGetFrame, waveOut) into the virtual screen (present_video). Around them the game clears its screen with
  memset(pitch * 480 * bpp/8), twice the 640x480x16 surface: primary surfaces get spare rows (surface.c).
- Every WM_ACTIVATEAPP(TRUE) makes the game set its display mode again: one while active already (the
  compatibility shim's, our tests') undid the movies' 640x480 mode; a repeated TRUE is not passed on.
- DirectPlay: DirectPlayLobbyCreateA at start, CoCreateInstance(CLSID_DirectPlay) for multiplayer. Off by default
  ([network] directplay=0, our stub dplayx.dll + CoCreateInstance hook) so Windows 11 never asks to install the
  DirectPlay feature; the game then returns to the main menu from "Choose a Connection".
- AI DLLs (AI\*.dll) look for the module "DMCR.EXE", mission DLLs import from "dmcr.exe": **the exe must keep its
  name**. Renamed, starting a game shows "ERROR! Can not detect DMCR.EXE" and hangs.
- sysmain.sdb has an entry for dmcr.exe with shim "Cossacks" (AcSpecfc.dll: a mciSendCommandA hook, a WM_ACTIVATEAPP
  sent at start). It is applied; our hooks sit on top of it. Nothing observed against us.
- HView.exe (encyclopedia: book button at 862,468 in the mission screens, FUN_004892cd) is run with
  WinExec("HView.exe"), logged by game.c. MFC dialog with the Internet Explorer control showing Info\intro.htm;
  it starts on Windows 11 and writes nothing to the registry (checked HKCU\Software, Classes, VirtualStore).

## Music

The CD's audio tracks 2..17 (track 1 is data), as Ogg Vorbis, come from an Inno Setup installer described in
langpacks\installer.txt (not in the repository: archive name, md5, installer in it). build.py takes only
app\Music\Track*.ogg out with innoextract (never runs the installer) to game\music\trackNN.ogg; cdaudio.c plays them
as the CD (log: "cdaudio: 17 tracks, 33:13 of music"; the menu asks for track 13, then 14).

## Expansions

The same installer holds the stand-alone expansions The Art of War 1.30 (TAoW\) and Back to War 1.35 (BtW\), each
a whole game (own dmcr.exe, ALL.GSC, music). Their exes start without the disc and both have the time stamp
0x594d0000 (the original CDs' copy protection does not run on Windows 10/11). build.py makes
game\ArtOfWar\ and game\BackToWar\ with music\, our ddraw.dll/dplayx.dll and an ini; the launcher starts them
(--game ew|aow|btw, [launcher] game). Both reach a running single mission with our ddraw.dll (menus 1024x768,
game at 3424x1440, BtW's intro movies through video.c). English only.
- BtW: Windows' compatibility database (sysmain.sdb) has an entry for dmcr.exe with gw_server.dll next to it that
  asks for administrator rights (CreateProcess error 740). gw_server.dll is only imported by intExplorer.dll (online
  lobby), which nothing loads (dmcr.exe asks for IntExplorerNew.dll): both are left out. Windows caches the
  decision per path: after a change, test on a new path or touch the exe (scratch/elev/elevlib.py checks it
  without running anything: CreateProcess suspended, then terminated).
- The installer's winmm.dll/winmm.ini (ogg-winmm CD music) are left out: our cdaudio.c plays music\.
- Italian (user's request, 2026-12-16; no Italian edition of the expansions exists): tools/it_expansions.py makes
  <game>\lang\it\mods.gs1 (the expansion exes read mods.gs1/mods01/mods02 before patch0N and ALL.GSC: checked,
  "Difficulty: Media" in AoW). Texts are cut into units (a prose line, or the text after the key of "KEY text"
  files); a unit's Italian comes from translations/expansions_it.txt (our translation, made in batches with the
  glossary translations/glossary_it.txt of the official FX terms and translations/style_it.txt), else from the
  Italian European Wars when the English sentence is the same. Menu pictures the expansion shares unchanged with
  European Wars come from the FX ALL.GSC; backgrounds the expansion redrew get the FX Italian words painted in
  (merge_bmp: RGB compare, the three palettes differ) when every word falls on pixels still equal to European Wars'
  English picture, word by word (merge_bmp: patches of changed pixels; a word whose place was redrawn is looked for
  up to 48 px away by masked squared differences via FFT, e.g. the Options panel moved 13 px up and repainted ~7
  levels darker, and goes in as ours + (Italian - English) so ours' shade stays). MAIN_MENU.GP: the expansions
  redrew the same 6 buttons in the same places, the FX Italian one fits (SAME_LAYOUT). OPTIONS.GP has 25 frames in
  the expansions, 17 in European Wars: frames 8-11 (Apply/Cancel) come from the FX one (GP_FRAMES). GP format:
  "GPAK", u16 frames, u16 2, u32 offset + u16 size of a shared block, u32 frame offsets; frames hold no file offsets
  (round trip identical on 1852 files). "Save Replay" (only in the expansions) is rewritten "Salva replay" with
  letters cut from the panel's own words (NEW_WORDS). Copied pictures keep their own archive's XOR flag.
  NATIONS.LST names from the FX edition too (Baviera, Danimarca, Svizzera, Ungheria added). Still English: the
  "Start" button, campaign titles painted in backgrounds (Caribbean Pirates...), the user missions "Level N-..."
  (their names are file names). The "European Wars" ribbon on some expansion backgrounds is the expansion's own. Translation done 2026-12-16: 4624 units by 10 parallel agents + the
  761 from European Wars; all passed `check`, accents verified in game. The launcher writes the language into the
  expansion's own ini (English when the expansion lacks it).

## Languages

The game is the English 1.15; others come from the packs of the Steam guide
https://steamcommunity.com/sharedfiles/filedetails/?id=1963696111 (kept in langpacks\, md5 in tools/build.py):
- it: FX Interactive edition 1.15 (2006): ALL.GSC (holds the 1.15 patch, in Italian: the English patch01.gs1 is
  hidden, lang\it\hide.txt), Info\ (encyclopedia), Manuale_Cossacks.pdf. Its dmcr.exe (2001-05-25) has no text.
- uk: fan translation (Xshot): All.gsc, patch01.GS1, Patch02.gs1.
- ru: fan translation (csmania): Patch02.GS1 only (507 files); its MISSIONS.TXT names the descriptions Sin1..9.txt,
  the files are Sin01..09.txt (fixed by build.py).
- de: cdv edition 1.00 (2000). Its whole ALL.GSC would bring 1.00 game data (AI, economy, unit files) and lack
  1.15 files, so build.py makes lang\de\patch02.gs1 of its texts and pictures with words only (not those patch01
  has: the 1.15 screens stay English), TEXT1/3_ENG.TXT also as the 1.15 names TEXT1/3_ENG-PRAVKA.TXT, and trims
  the spaces 1.00 left at line ends of MISSIONS.TXT (1.15 keeps them in file names: no mission descriptions).
- ru and uk blank the encyclopedia button (clickable, unseen): build.py puts the English one back.
- Font check (0x449c5e): at start the game adds up the bytes of romw.gp and keeps sum - 0x10d2d5 at 0x592c7c,
  which the sprite blitter 0x46ad3b adds to every source address. A changed font (all three translations) shifts
  every picture: ru crashed at 0x46af26 at the first menu (-0x3634), de too (-0x280), uk drew wrong pixels
  (+0x4ea). ddraw.dll makes the offset 0 ("sub eax, 0x10d2d5" -> "xor eax, eax").
- The packs' own exes are not used: ru/uk carry a 2001-09-19 build changed by someone to import mdraw.dll and
  minmm.dll; de a 1.00 exe.
- GSC archives: tools/gsc.py (list, --without, --pick; read/write/edit for build.py). "GSCfmt", count at 10,
  entries of 0x51 bytes (hash, name 64, -(1 + data offset), size, 0, flag 1 = text XOR 0x78), data after the
  directory. Hash (0x4036b0): the name in capitals, zero padded to 64 bytes, as 16 big-endian dwords, added. The
  game looks for patch02.gs1, patch01.gs1, then A*.gsc; the first archive holding a file wins.
- ddraw.dll ([game] language, CS_LANGUAGE in tests) sends reads to lang\<code>\ (CreateFileA, FindFirstFileA) and
  hides lang\<code>\hide.txt's files; HView.exe of the language runs from lang\<code>\ (its Info\ next to it).
  Cossacks.exe (launcher/) asks the language among the folders there.

## Tests

`tools/run_test.ps1` runs the game on a hidden desktop (deskrun), muted, cursor never touched. Useful script
(Random Map game): `4:click 288,177;7:click 187,607;10:click 294,404;14:click 913,623`. Main menu buttons (virtual
1024x768): Single Player 288,177, Multiplayer 290,263, Options 290,427, Intro 290,509.
`scratch/clipwatch.py <s>` checks the session's cursor clip during a test.

## Tests and Windows' per-app volume (2026-12-16)
- waveOutSetVolume on an open device sets the application's volume in Windows' mixer, and Windows keeps it per exe
  path (HKCU\Software\Microsoft\Internet Explorer\LowRegistry\Audio\PolicyConfig\PropertyStore, property 3 =
  VT_R4 volume). Our muted tests (video.c) stored 0.0 for game\dmcr.exe and game\BackToWar\dmcr.exe: the user's
  games were silent. Tests now play silence (zeroed PCM) and never change any volume.
