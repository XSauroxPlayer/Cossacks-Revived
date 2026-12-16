"""Builds the game folder (default game\\) from an installed Cossacks: European Wars 1.15 (default Cossacks\\).

The installed copy may hold someone's play: saved games, player profiles, generated random maps, temporary texts
and the game settings are left out (the game makes them again). The exe keeps its name dmcr.exe: the AI DLLs look
for the module "DMCR.EXE" and the mission DLLs import from "dmcr.exe". Then our ddraw.dll, dplayx.dll, the
launcher Cossacks.exe and CossacksRevived.ini (build.bat builds them first).

Languages: the game is English; langpacks\\ holds the files of other editions (see LANGS), from which the
folders game\\lang\\<code>\\ are made (ddraw.dll reads a language's files from there, see wrapper/src/game.c). The
German edition also gives the movies of the CD (Video\\*.avi, Cinepak) to every language. A missing pack is skipped.

Music: the CD's audio tracks, as Ogg Vorbis files, come from an Inno Setup installer (see INSTALLER), in an archive
in langpacks\\ or the repository folder; its files are taken out with innoextract (on the PATH or langpacks\\innoextract.exe), never by
running the installer. They become game\\music\\trackNN.ogg, which ddraw.dll plays as the CD (wrapper/src/cdaudio.c).
The same installer holds the stand-alone expansions The Art of War and Back to War (see EXPANSIONS): they become
game\\ArtOfWar\\ and game\\BackToWar\\, each with its music, our ddraw.dll and dplayx.dll; the launcher starts them.

Usage: python tools/build.py [source folder] [game folder]"""
import fnmatch
import hashlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

import gsc
import it_expansions

ROOT = Path(__file__).resolve().parent.parent
SRC = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'Cossacks'
DST = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / 'game'
EXE_MD5 = 'dea74f413575793febca00c82b09b154'      # dmcr.exe 1.15, PE time stamp 0x3aaca3d1

# paths relative to the game folder, lower case, '/' separators
SKIP = [
    '*.sav',                    # saved games (AUTO.sav, auto.sav.sav, campaign saves)
    'players.txt',              # the list of player profiles
    'players/*',                # the profiles (campaign progress) but the template, see KEEP
    'rnd *',                    # random maps the game generated
    'tmp*.txt', 'miss.txt',     # texts the game writes while playing
    'mode.dat',                 # settings: resolution, speeds, music (ddraw.dll writes a new one)
    'cossacks.reg',             # written by the game at every start (a DirectPlay lobby .reg file, never imported)
    '*.url',                    # links to web sites long gone
]
KEEP = ['players/standart player info.txt']
# needed by the game: the build fails without them
REQUIRED = ['dmcr.exe', 'ALL.GSC', 'patch01.GS1', 'nres.dat', 'unrar.dll', 'AI/Russia.dll', 'Sound', 'Missions',
            'agew_1.pal']

SEVEN_ZIP = Path(r'C:\Program Files\7-Zip\7z.exe')
# code: (archive in langpacks\, its md5, {path in the archive: path in lang\<code>\}, files of the game it hides)
# Sources: the Steam guide https://steamcommunity.com/sharedfiles/filedetails/?id=1963696111 and the guides it
# links (Russian 374876175, Ukrainian 445496300).
LANGS = {
    'it': ('CEW_ITA.zip', '182489fda40c7b90d7b3ed0c7bf81936',                  # FX Interactive edition, 1.15
           {'ALL.GSC': 'ALL.GSC', 'Info': 'Info'}, ['patch01.gs1']),           # its ALL.GSC holds the patch
    'de': ('CEW_DE.zip', '8d43c279d12d85dbea02d2228a2c9202',                   # cdv edition, 1.00: see german()
           {'Info': 'Info'}, []),
    'ru': ('Cossacks-EW_rus_text.7z', 'd0a048a969a34aaf3115a0658c936800',      # fan translation (csmania)
           {'Patch02.GS1': 'patch02.gs1'}, []),
    'uk': ('Cossacks European Wars (ukr).rar', '4209940a8ee2a645fa2e4bf103ff6b5e',  # fan translation (Xshot)
           {'All.gsc': 'ALL.GSC', 'patch01.GS1': 'patch01.gs1', 'Patch02.gs1': 'patch02.gs1'}, []),
}

# What the German 1.00 ALL.GSC gives: its texts and the pictures with words, not its game data (the 1.15 one stays).
GERMAN = ['*.txt', 'description\\*.md', 'nations.lst', 'interface\\*', 'romw.gp', 'border.gp']
GERMAN_NOT = ['economy.txt', 'soundlist.txt', 'dump.txt']
# the 1.15 English names of 1.00 texts
GERMAN_RENAMED = {'TEXT\\TEXT1_ENG.TXT': 'TEXT\\TEXT1_ENG-PRAVKA.TXT', 'TEXT\\TEXT3_ENG.TXT': 'TEXT\\TEXT3_ENG-PRAVKA.TXT'}


def german(x: Path, out: Path):
    """lang\\de\\patch02.gs1 from the German ALL.GSC: the files of GERMAN that differ from the English 1.15 ones,
    never those of patch01.gs1 (the 1.15 versions)"""
    de = gsc.read(find(x, 'All.gsc'))
    en = gsc.read(SRC / 'ALL.GSC')
    patch = gsc.read(SRC / 'patch01.GS1')
    files = []
    for name, (entry, data) in de.items():
        low = name.lower()
        if not any(fnmatch.fnmatchcase(low, p) for p in GERMAN) or low in GERMAN_NOT or name in patch:
            continue
        if name in en and en[name][1] == data:
            continue
        files.append((entry, data))
        if name in GERMAN_RENAMED:
            files.append((gsc.entry(entry, GERMAN_RENAMED[name]), data))
    out.mkdir(parents=True, exist_ok=True)
    gsc.write(out / 'patch02.gs1', files, (SRC / 'patch01.GS1').read_bytes()[:10])


def trim_lines(text: bytes) -> bytes:
    """the German 1.00 lists end lines with spaces, which 1.15 keeps in the file names"""
    return re.sub(rb'[ \t]+\r\n', b'\r\n', text)


def ru_descriptions(text: bytes) -> bytes:
    """the Russian list names the descriptions Sin1.txt..Sin9.txt; its files are Sin01.txt..Sin09.txt"""
    return re.sub(rb'(\\Sin)(\d\.txt)', rb'\g<1>0\2', text)


def english(name: str):
    """the file as the English 1.15 has it"""
    return lambda text: gsc.read(SRC / 'ALL.GSC')[name][1]


# (language, archive in lang\<code>, file in it, change of its text)
FIXES = [
    ('de', 'patch02.gs1', 'MISSIONS\\MISSIONS.TXT', trim_lines),
    ('ru', 'patch02.gs1', 'MISSIONS\\MISSIONS.TXT', ru_descriptions),
]
# ru and uk blank the encyclopedia button (their encyclopedia is not translated): it stays clickable, unseen. Back as
# it was; the encyclopedia shows in English.
for lang, archive in (('ru', 'patch02.gs1'), ('uk', 'ALL.GSC')):
    for name in ('INTERFACE\\ANM_ENC_OFF.GP', 'INTERFACE\\ANM_ENC_ON.GP'):
        FIXES.append((lang, archive, name, english(name)))
MOVIES = ('de', ['video/cdv.avi', 'video/logo.avi', 'video/kz.avi'])  # from the German pack, for every language
# The installer of the music and the expansions: langpacks\installer.txt (not in the repository), three lines: the
# archive (rar or zip, in langpacks\ or the repository folder), its md5, the Inno Setup installer in it.
INSTALLER_TXT = ROOT / 'langpacks' / 'installer.txt'
INSTALLER = tuple(INSTALLER_TXT.read_text().split('\n')[:3]) if INSTALLER_TXT.exists() else None
MUSIC = 'app\\Music'                       # Track02.ogg..Track17.ogg, the CD's audio tracks
# The stand-alone expansions: folder in the installer -> folder in game\ (the launcher's names). Their dmcr.exe must
# start without the disc.
EXPANSIONS = {'app\\TAoW': 'ArtOfWar', 'app\\BtW': 'BackToWar'}
EXPANSION_SKIP = SKIP + [
    'winmm.dll', 'winmm.ini',   # the installer's CD music (ogg-winmm): ddraw.dll plays music\ itself
    'gw_server.dll',            # online lobby, never loaded (dmcr.exe asks for IntExplorerNew.dll); with dmcr.exe
    'intexplorer.dll',          # it matches a Windows compatibility entry that asks for administrator rights
    'players/gsc600.txt',       # someone's profile
]
MANUALS = {'it': 'Manuale_Cossacks.pdf'}                               # the edition's manual, to the game folder


def unpack(archive: Path, md5: str, out: Path) -> bool:
    if not archive.exists():
        print(f'{archive.name} missing: language skipped')
        return False
    digest = hashlib.md5(archive.read_bytes()).hexdigest()
    if digest != md5:
        sys.exit(f'{archive}: md5 {digest}, expected {md5}')
    if not out.exists():
        subprocess.run([str(SEVEN_ZIP), 'x', '-y', f'-o{out}', str(archive)], check=True, stdout=subprocess.DEVNULL)
    return True


def find(root: Path, rel: str) -> Path:
    """rel in root, whatever the case of its parts"""
    p = root
    for part in rel.split('/'):
        p = next((c for c in p.iterdir() if c.name.lower() == part.lower()), None)
        if p is None:
            sys.exit(f'{root}: {rel} missing')
    return p


def copy(src: Path, dst: Path):
    if src.is_dir():
        for f in src.rglob('*'):
            if f.is_file():
                copy(f, dst / f.relative_to(src))
        return
    dst.parent.mkdir(parents=True, exist_ok=True)
    if not dst.exists() or dst.stat().st_size != src.stat().st_size:
        shutil.copy2(src, dst)


def from_installer(folder: str) -> Path | None:
    """folder of the installer, taken out with innoextract (once); None without the installer"""
    out = ROOT / 'scratch' / 'langpacks' / 'installer'
    path = out / 'out' / Path(folder.replace('\\', '/'))
    if path.exists():
        return path
    if INSTALLER is None:
        return None
    rar, md5, setup = (s.strip() for s in INSTALLER)
    archive = next((d / rar for d in (ROOT / 'langpacks', ROOT) if (d / rar).exists()), None)
    if archive is None:
        return None
    tool = shutil.which('innoextract') or ROOT / 'langpacks' / 'innoextract.exe'
    if not Path(tool).exists():
        sys.exit('innoextract missing (https://constexpr.org/innoextract/): put innoextract.exe in langpacks\\')
    unpack(archive, md5, out / 'rar')
    subprocess.run([str(tool), '-e', '-q', '-I', folder, '-d', str(out / 'out'), str(out / 'rar' / setup)],
                   check=True, stdout=subprocess.DEVNULL)
    return path


def music(src: Path, dst: Path) -> int:
    """src\\Track02.ogg.. -> dst\\music\\track02.ogg.., the names ddraw.dll plays as the CD"""
    n = 0
    for f in sorted(src.glob('Track*.ogg')):
        copy(f, dst / 'music' / f.name.lower())
        n += 1
    if not n:
        sys.exit(f'{src}: no Track*.ogg')
    return n


def expansions() -> list:
    done = []
    for folder, name in EXPANSIONS.items():
        src = from_installer(folder)
        if src is None:
            break
        dst = DST / name
        for f in sorted(src.rglob('*')):
            rel = f.relative_to(src).as_posix()
            low = rel.lower()
            if not f.is_file() or low.startswith('music/') or \
                    (low not in KEEP and any(fnmatch.fnmatchcase(low, p) for p in EXPANSION_SKIP)):
                continue
            copy(f, dst / rel)
        music(src / 'Music', dst)
        build = ROOT / 'wrapper' / 'build'
        for dll in (build / 'ddraw' / 'Release' / 'ddraw.dll', build / 'dplayx' / 'Release' / 'dplayx.dll'):
            shutil.copy2(dll, dst / dll.name)
        if not (dst / 'CossacksRevived.ini').exists():
            shutil.copy2(ROOT / 'wrapper' / 'CossacksRevived.ini', dst / 'CossacksRevived.ini')
        italian = it_expansions.make(dst, dst / 'lang' / 'it')
        done.append(f'{name} (it: {italian} texts)')
    return done


def languages():
    tmp = ROOT / 'scratch' / 'langpacks'
    done = []
    for code, (archive, md5, files, hide) in LANGS.items():
        x = tmp / code
        if not unpack(ROOT / 'langpacks' / archive, md5, x):
            continue
        out = DST / 'lang' / code
        for src, dst in files.items():
            copy(find(x, src), out / dst)
        if (out / 'Info').exists():
            shutil.copy2(DST / 'HView.exe', out / 'HView.exe')   # it shows <its folder>\Info\intro.htm
        if code == 'de':
            german(x, out)
        for lang, archive, name, change in FIXES:
            if lang == code:
                gsc.edit(out / archive, name, change)
        (out / 'hide.txt').write_text(''.join(h + '\n' for h in hide))
        if code == MOVIES[0]:
            for m in MOVIES[1]:
                copy(find(x, m), DST / 'Video' / Path(m).name)
        if code in MANUALS:
            copy(find(x, MANUALS[code]), DST / MANUALS[code])
        done.append(code)
    return done


def skipped(rel: str) -> bool:
    rel = rel.lower()
    return rel not in KEEP and any(fnmatch.fnmatchcase(rel, p) for p in SKIP)


def main():
    missing = [r for r in REQUIRED if not (SRC / r).exists()]
    if missing:
        sys.exit(f'{SRC}: missing {", ".join(missing)}')
    exe = (SRC / 'dmcr.exe').read_bytes()
    if hashlib.md5(exe).hexdigest() != EXE_MD5:
        sys.exit(f'{SRC / "dmcr.exe"} is not the 1.15 exe this port patches for (md5 {hashlib.md5(exe).hexdigest()})')
    DST.mkdir(parents=True, exist_ok=True)
    copied = left = 0
    for f in sorted(SRC.rglob('*')):
        if not f.is_file():
            continue
        rel = f.relative_to(SRC).as_posix()
        if skipped(rel):
            left += 1
            continue
        out = DST / rel
        out.parent.mkdir(parents=True, exist_ok=True)
        if not out.exists() or out.stat().st_size != f.stat().st_size or out.stat().st_mtime < f.stat().st_mtime:
            shutil.copy2(f, out)
        copied += 1
    build = ROOT / 'wrapper' / 'build'
    for dll in (build / 'ddraw' / 'Release' / 'ddraw.dll', build / 'dplayx' / 'Release' / 'dplayx.dll',
                build / 'launcher' / 'Release' / 'Cossacks.exe'):
        if not dll.exists():
            sys.exit(f'{dll} missing: run build.bat first')
        shutil.copy2(dll, DST / dll.name)
    ini = DST / 'CossacksRevived.ini'
    if not ini.exists():
        shutil.copy2(ROOT / 'wrapper' / 'CossacksRevived.ini', ini)
    langs = languages()
    tracks = from_installer(MUSIC)
    tracks = music(tracks, DST) if tracks else 0
    games = expansions()
    print(f'{DST}: {copied} game files, {left} left out (saves, profiles, settings), ddraw.dll, dplayx.dll, Cossacks.exe, '
          f'languages en {" ".join(langs)}, {tracks} music tracks, expansions: {", ".join(games) or "none"}')


if __name__ == '__main__':
    main()
