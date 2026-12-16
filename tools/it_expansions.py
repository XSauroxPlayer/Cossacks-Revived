"""Italian for the expansions (The Art of War, Back to War), which exist in English only.

Their texts are cut into units (a line of prose, or the text after the key of a "KEY text" line). A unit gets its
Italian from, in order: translations/expansions_it.txt (our translation memory), then the Italian European Wars
(FX edition, lang\\it\\ALL.GSC), when the same English sentence is there. What has neither stays English.

translations/expansions_it.txt: blocks of two lines, "< english" then "> italiano", a blank line between blocks;
UTF-8 (the game gets cp1252). The English of a unit is its key: a changed English sentence needs a new block.

Usage: python tools/it_expansions.py stats
       python tools/it_expansions.py export [words per batch]   untranslated units -> scratch/translate/todo_NNN.txt
       python tools/it_expansions.py check <file>...             codes kept, characters the game can show
       python tools/it_expansions.py import <file>...            completed batches -> the translation memory
       python tools/it_expansions.py glossary                    translations/glossary_it.txt from European Wars
tools/build.py calls make(game folder, lang folder) for each expansion."""
import re
import struct
import sys

import numpy as np
from scipy import ndimage, signal
from pathlib import Path

import gsc

ROOT = Path(__file__).resolve().parent.parent
TM = ROOT / 'translations' / 'expansions_it.txt'
GAMES = {'ArtOfWar': ['patch02.gs1', 'patch01.gs1', 'ALL.GSC'], 'BackToWar': ['patch02.gs1', 'PATCH01.GS1', 'ALL.GSC']}
# "KEY text" files: only the text is translated
KEYED = {'COMMENT.TXT', 'MISSIONS\\MISS_NAME.TXT', 'TEXT\\MDLIST.TXT'}
NOT_TEXT = {'TEXT\\AI.TXT'}                      # data with a .TXT name
OUT_ARCHIVE = 'mods.gs1'                         # read before the game's own archives (see NOTES.md)
# pictures the expansions redrew with the same buttons in the same places: European Wars' Italian ones fit (seen)
SAME_LAYOUT = {'INTERFACE\\MAIN_MENU.GP'}
# words the expansions added to a background, which European Wars has not: written again in Italian with letters
# of the picture's own words (after the merge). Per picture: the band (top row, height), the columns to clear, and the
# letters: (top row of their band, first column, column after), placed one after the other; None is a space.
NEW_WORDS = {'INTERFACE\\BACKGROUND_OPTIONS.BMP': [       # "Save Replay" -> "Salva replay", letters of "Save
    (495, 25, (100, 190), [(495, 103, 111), (495, 111, 118),  # Replay" (S a) and "Scorrimento" (r)
                           (495, 164, 168), (495, 119, 126), (495, 111, 118), None, (443, 126, 132),
                           (495, 148, 156), (495, 156, 164), (495, 164, 168), (495, 168, 175), (495, 175, 184)])]}
# pictures the expansions made with more frames: these frames come from European Wars' Italian one (seen in game)
GP_FRAMES = {'INTERFACE\\OPTIONS.GP': range(8, 12)}     # Apply / Cancel, normal and lit
# NATIONS.LST: the nation's name is its second column; the Italian European Wars names the old ones
NEW_NATIONS = {'BAVARIA': 'Baviera', 'DENMARK': 'Danimarca', 'SWITZERLAND': 'Svizzera', 'VENGRIA': 'Ungheria'}
CODES = re.compile(r'\{.\}|%\d*[a-z]|\[%s\]|\\')   # must survive a translation: colours, placeholders, line breaks


def decode(entry: bytes, data: bytes) -> bytes:
    return bytes(b ^ 0x78 for b in data) if entry[80] == 1 else data


def encode(entry: bytes, text: bytes) -> bytes:
    return bytes(b ^ 0x78 for b in text) if entry[80] == 1 else text


def translatable(name: str) -> bool:
    if name in NOT_TEXT:
        return False
    return name.endswith('.TXT') and name.split('\\')[0] in ('MISSIONS', 'HISTORY_BATTL', 'TEXT') or \
        name in ('COMMENT.TXT',) or name.startswith('DESCRIPTION\\') and name.endswith('.MD')


def keyed(name: str) -> bool:
    return name in KEYED or name.startswith('TEXT\\') and name != 'TEXT\\TEXT18.TXT'


PATH = re.compile(r'^[\w.]+\\[\w\\. -]+$')
LEAD = re.compile(r'^(\s*(?:\{.\})?\s*)(.*?)(\s*)$', re.S)


def split_line(name: str, line: str):
    """(before, unit, after): unit is '' when the line has nothing to translate"""
    if keyed(name):
        m = re.match(r'^(\s*\S+\s+)(.*?)(\s*)$', line)
        if not m or not re.search(r'[A-Za-z]{2}', m.group(2)):
            return line, '', ''
        return m.group(1), m.group(2), m.group(3)
    m = LEAD.match(line)
    before, unit, after = m.groups()
    if not re.search(r'[A-Za-z]{2}', unit) or unit.startswith('#') or PATH.match(unit) or \
            re.fullmatch(r'[\w.]+\.(m3d|bmp|txt|dll|gp|smk|avi)', unit, re.I):
        return line, '', ''
    return before, unit, after


def texts(folder: Path, archives) -> dict:
    """{name: (entry, text)} of the translatable files, the first archive holding a file winning"""
    out = {}
    for a in archives:
        if (folder / a).exists():
            for name, (entry, data) in gsc.read(folder / a).items():
                if name not in out and translatable(name):
                    out[name] = (entry, decode(entry, data).decode('cp1252'))
    return out


def ew_pairs() -> dict:
    """English unit -> Italian unit, from the two European Wars"""
    en = texts(ROOT / 'game', ['patch01.gs1', 'ALL.GSC'])
    it = texts(ROOT / 'game' / 'lang' / 'it', ['ALL.GSC'])
    pairs = {}
    for name, (_, t) in en.items():
        if name not in it:
            continue
        a, b = t.split('\r\n'), it[name][1].split('\r\n')
        if keyed(name):
            ib = {}
            for line in b:
                k = line.split(None, 1)
                if k: ib.setdefault(k[0], split_line(name, line)[1])
            for line in a:
                k = line.split(None, 1)
                u = split_line(name, line)[1]
                if u and k and ib.get(k[0]):
                    pairs.setdefault(u, ib[k[0]])
        elif len(a) == len(b):
            for x, y in zip(a, b):
                u, v = split_line(name, x)[1], split_line(name, y)[1]
                if u and v:
                    pairs.setdefault(u, v)
    return pairs


def load_tm() -> dict:
    tm = {}
    if TM.exists():
        en = None
        for line in TM.read_text(encoding='utf-8').splitlines():
            if line.startswith('< '):
                en = line[2:]
            elif line.startswith('> ') and en is not None:
                if line[2:].strip():
                    tm[en] = line[2:]
                en = None
    return tm


def save_tm(tm: dict):
    TM.parent.mkdir(parents=True, exist_ok=True)
    TM.write_text(''.join(f'< {k}\n> {v}\n\n' for k, v in tm.items()), encoding='utf-8')


def units_by_file():
    """[(game, name, unit)] in file order, each unit once"""
    seen, out = set(), []
    for game, archives in GAMES.items():
        for name, (_, t) in texts(ROOT / 'game' / game, archives).items():
            for line in t.split('\r\n'):
                u = split_line(name, line)[1]
                if u and u not in seen:
                    seen.add(u)
                    out.append((game, name, u))
    return out


def pictures(game: Path) -> list:
    """[(entry, data)]: the Italian European Wars' pictures (menus with words) for those the expansion has unchanged"""
    en = {}
    for a in ('patch01.gs1', 'ALL.GSC'):
        for name, v in gsc.read(ROOT / 'game' / a).items():
            en.setdefault(name, v)
    it = gsc.read(ROOT / 'game' / 'lang' / 'it' / 'ALL.GSC')
    ours = {}
    for a in GAMES[game.name]:
        if (game / a).exists():
            for name, v in gsc.read(game / a).items():
                ours.setdefault(name, v)
    out = []
    for name, (entry, data) in ours.items():
        if not (name.startswith('INTERFACE\\') and name.endswith(('.GP', '.BMP')) and name in en and name in it and
                it[name][1] != en[name][1]):
            continue
        if en[name][1] == data or name in SAME_LAYOUT:
            out.append((gsc.entry(it[name][0], name), it[name][1]))   # its own XOR flag
        elif name in GP_FRAMES:
            ours_d, it_d = decode(entry, data), decode(*it[name])
            shared, frames = gp(ours_d)
            it_shared, it_frames = gp(it_d)
            if shared == it_shared and max(GP_FRAMES[name]) < len(it_frames):
                for i in GP_FRAMES[name]:
                    frames[i] = it_frames[i]
                out.append((gsc.entry(entry, name), encode(entry, gp_file(ours_d, shared, frames))))
        elif name.endswith('.BMP') and (m := merge_bmp(decode(entry, data), decode(*en[name]), decode(*it[name]))):
            if name in NEW_WORDS:
                m = new_words(name, m)
            out.append((gsc.entry(entry, name), encode(entry, m)))
    return out


def nations(game: Path):
    """(entry, data) of NATIONS.LST with Italian names, or None"""
    def column(path):
        names = {}
        for name, (entry, data) in gsc.read(path).items():
            if name == 'NATIONS.LST':
                for line in decode(entry, data).decode('cp1252').split('\r\n'):
                    f = line.split()
                    if len(f) > 2: names[f[0]] = f[1]
        return names
    it = column(ROOT / 'game' / 'lang' / 'it' / 'ALL.GSC') | NEW_NATIONS
    for a in GAMES[game.name]:
        if not (game / a).exists():
            continue
        files = gsc.read(game / a)
        if 'NATIONS.LST' in files:
            entry, data = files['NATIONS.LST']
            lines = []
            for line in decode(entry, data).decode('cp1252').split('\r\n'):
                f = line.split()
                if len(f) > 2 and f[0] in it:
                    line = line.replace(f[1], it[f[0]], 1)
                lines.append(line)
            return gsc.entry(entry, 'NATIONS.LST'), encode(entry, '\r\n'.join(lines).encode('cp1252'))
    return None


def problems(en: str, it: str) -> str:
    """what is wrong with a translation, '' if nothing"""
    if not it.strip():
        return 'empty'
    if sorted(CODES.findall(en)) != sorted(CODES.findall(it)):
        return f'codes {CODES.findall(en)} -> {CODES.findall(it)}'
    try:
        it.encode('cp1252')
    except UnicodeEncodeError as e:
        return f'character {it[e.start]!r} the game cannot show'
    if any(c in it for c in '\u201c\u201d\u2018\u2019\u2013\u2014\u2026'):
        return 'typographic quotes, dashes or ellipsis: use plain \' " - ...'
    return ''


def gp(data: bytes):
    """(shared block, [frames]) of a GPAK sprite file: "GPAK", u16 frames, u16 2, u32 offset and u16 size of a block
    the frames share, u32 offset of each frame; a frame's bytes are its own (no offsets into the file)"""
    count, = struct.unpack_from('<H', data, 4)
    shared_at, shared_size = struct.unpack_from('<IH', data, 8)
    at = list(struct.unpack_from(f'<{count}I', data, 14)) + [len(data)]
    return data[shared_at:shared_at + shared_size], [data[at[i]:at[i + 1]] for i in range(count)]


def gp_file(head: bytes, shared: bytes, frames: list) -> bytes:
    at = 14 + 4 * len(frames) + len(shared)
    table = []
    for f in frames:
        table.append(at)
        at += len(f)
    return head[:4] + struct.pack('<HHIH', len(frames), struct.unpack_from('<H', head, 6)[0], 14 + 4 * len(frames),
                                  len(shared)) + struct.pack(f'<{len(frames)}I', *table) + shared + b''.join(frames)


def bmp(data: bytes):
    """(palette as RGB tuples, pixel offset, width, height) of an 8-bit BMP, or None"""
    if data[:2] != b'BM' or struct.unpack_from('<H', data, 28)[0] != 8:
        return None
    off, = struct.unpack_from('<I', data, 10)
    hsize, w, h = struct.unpack_from('<Iii', data, 14)
    pal = [tuple(data[14 + hsize + 4 * i + 2 - c] for c in range(3)) for i in range((off - 14 - hsize) // 4)]
    return pal, off, w, h


def bmp_rgb(data: bytes):
    """(RGB array h x w x 3 top row first, palette array, pixel offset) of an 8-bit BMP, or None"""
    b = bmp(data)
    if not b:
        return None
    pal, off, w, h = b
    pal = np.array(pal, dtype=np.uint8)
    idx = np.frombuffer(data, np.uint8, w * h, off).reshape(h, w)[::-1]     # rows bottom-up in the file
    return pal[idx], pal, off


def merge_bmp(ours: bytes, en: bytes, it: bytes, shift=48):
    """ours with the Italian words of European Wars' picture painted in, word by word. A word is a patch of pixels
    where the Italian picture differs from the English one; it goes where ours still shows the English picture of that
    patch, in the same place or moved by up to `shift` pixels (the expansions moved some panels); None if none fits."""
    o, e, i = bmp_rgb(ours), bmp_rgb(en), bmp_rgb(it)
    if not (o and e and i) or o[0].shape != e[0].shape or i[0].shape != e[0].shape:
        return None
    ro, re_, ri = o[0], e[0], i[0]
    h, w = ro.shape[:2]
    words = (re_ != ri).any(2)
    patches, n = ndimage.label(ndimage.binary_dilation(words, np.ones((9, 9), bool)))
    out = ro.copy()
    done = 0
    for k, (sy, sx) in enumerate(ndimage.find_objects(patches), 1):
        mask = (patches[sy, sx] == k) & words[sy, sx]
        en_box, it_box = re_[sy, sx], ri[sy, sx]
        bh, bw = mask.shape
        if (ro[sy, sx] == en_box).all(2)[mask].mean() >= 0.99:
            best = (sy.start, sx.start)
        else:   # moved? the place nearby where ours looks most like the English word (masked squared differences)
            y0, x0 = max(0, sy.start - shift), max(0, sx.start - shift)
            area = ro[y0:min(h, sy.stop + shift), x0:min(w, sx.stop + shift)].astype(float)
            if area.shape[0] < bh or area.shape[1] < bw:
                continue
            m = mask.astype(float)
            ssd = sum(signal.fftconvolve(area[..., c] ** 2, m[::-1, ::-1], 'valid')
                      - 2 * signal.fftconvolve(area[..., c], (m * en_box[..., c])[::-1, ::-1], 'valid')
                      + (m * en_box[..., c].astype(float) ** 2).sum() for c in range(3))
            y, x = np.unravel_index(ssd.argmin(), ssd.shape)
            if ssd[y, x] / (3 * mask.sum()) > 150:   # a repainted panel: ~50 (7 levels); another picture: thousands
                continue
            best = (y0 + y, x0 + x)
        y0, x0 = best
        view = out[y0:y0 + bh, x0:x0 + bw]
        # ours + (Italian - English): the words change, ours' own shade of the panel stays
        view[mask] = np.clip(view[mask].astype(int) + it_box[mask].astype(int) - en_box[mask].astype(int), 0, 255)
        done += 1
    if not done:
        return None
    # back to ours' palette: nearest colour of each new one
    pal = o[1].astype(int)
    colours, inverse = np.unique(out.reshape(-1, 3), axis=0, return_inverse=True)
    nearest = np.array([((pal - c.astype(int)) ** 2).sum(1).argmin() for c in colours], np.uint8)
    idx = nearest[inverse.reshape(-1)].reshape(h, w)
    # keep ours' own index where the colour did not change (palettes may hold one colour twice)
    old = np.frombuffer(ours, np.uint8, w * h, o[2]).reshape(h, w)[::-1]
    idx = np.where((out == ro).all(2), old, idx)
    data = bytearray(ours)
    data[o[2]:o[2] + w * h] = idx[::-1].tobytes()
    return bytes(data)


def new_words(name: str, data: bytes) -> bytes:
    """data (an 8-bit BMP) with NEW_WORDS[name] written in"""
    rgb, pal, off = bmp_rgb(data)
    out = rgb.copy()
    h, w = rgb.shape[:2]
    for top, height, (c0, c1), letters in NEW_WORDS[name]:
        band = out[top:top + height, c0:c1]
        lum = band.mean(2)
        text = ndimage.binary_dilation(lum > 30, np.ones((3, 3), bool))
        for y in range(height):         # the words away: each row's own panel colour
            band[y, text[y]] = np.median(band[y, ~text[y]], axis=0) if (~text[y]).any() else band[y, text[y]]
        x = c0 + 3
        for letter in letters:
            if letter is None:
                x += 4
                continue
            src, a, b = letter
            glyph = rgb[src:src + height, a:b]
            view = out[top:top + height, x:x + (b - a)]
            lighter = glyph.mean(2) > view.mean(2)
            view[lighter] = glyph[lighter]
            x += b - a
    p = pal.astype(int)
    colours, inverse = np.unique(out.reshape(-1, 3), axis=0, return_inverse=True)
    nearest = np.array([((p - c.astype(int)) ** 2).sum(1).argmin() for c in colours], np.uint8)
    idx = nearest[inverse.reshape(-1)].reshape(h, w)
    old = np.frombuffer(data, np.uint8, w * h, off).reshape(h, w)[::-1]
    idx = np.where((out == rgb).all(2), old, idx)
    data = bytearray(data)
    data[off:off + w * h] = idx[::-1].tobytes()
    return bytes(data)


def make(game: Path, out: Path) -> int:
    """out\\mods.gs1: the Italian texts of the expansion in folder game, and the Italian pictures European Wars
    has for it; returns how many text units are Italian"""
    tm, ew = load_tm(), ew_pairs()
    files, done = pictures(game), 0
    if n := nations(game):
        files.append(n)
    for name, (entry, t) in texts(game, GAMES[game.name]).items():
        lines = []
        for line in t.split('\r\n'):
            before, u, after = split_line(name, line)
            it = tm.get(u) or ew.get(u) if u else None
            if it:
                done += 1
                line = before + it + after
            lines.append(line)
        new = '\r\n'.join(lines)
        if new != t:
            data = encode(entry, new.encode('cp1252', errors='replace'))
            files.append((gsc.entry(entry, name), data))
    out.mkdir(parents=True, exist_ok=True)
    gsc.write(out / OUT_ARCHIVE, files, (game / 'ALL.GSC').read_bytes()[:10])
    return done


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else 'stats'
    tm, ew = load_tm(), ew_pairs()
    units = units_by_file()
    todo = [x for x in units if x[2] not in tm and x[2] not in ew]
    words = lambda us: sum(len(re.findall(r'[A-Za-z]+', u)) for *_, u in us)
    if cmd == 'stats':
        print(f'units {len(units)}: from European Wars {sum(1 for *_, u in units if u in ew and u not in tm)}, '
              f'translated {sum(1 for *_, u in units if u in tm)}, to do {len(todo)} ({words(todo)} words)')
    elif cmd == 'export':
        per = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
        folder = ROOT / 'scratch' / 'translate'
        folder.mkdir(parents=True, exist_ok=True)
        batch, n, last = [], 0, None
        def flush():
            nonlocal batch, n
            if batch:
                (folder / f'todo_{n:03d}.txt').write_text(''.join(batch), encoding='utf-8')
                n += 1
                batch = []
        count = 0
        for game, name, u in todo:
            if (game, name) != last:
                batch.append(f'# {game} {name}\n')
                last = (game, name)
            batch.append(f'< {u}\n> \n\n')
            count += len(re.findall(r'[A-Za-z]+', u))
            if count >= per:
                flush()
                count, last = 0, None
        flush()
        print(f'{n} batches in {folder}')
    elif cmd == 'check':
        bad = 0
        for f in sys.argv[2:]:
            en = None
            for i, line in enumerate(Path(f).read_text(encoding='utf-8').splitlines(), 1):
                if line.startswith('< '):
                    en = line[2:]
                elif line.startswith('>') and en is not None:
                    if p := problems(en, line[2:]):
                        print(f'{f}:{i}: {p}')
                        bad += 1
                    en = None
        print('ok' if not bad else f'{bad} problems')
        sys.exit(1 if bad else 0)
    elif cmd == 'glossary':
        out = ROOT / 'translations' / 'glossary_it.txt'
        out.parent.mkdir(parents=True, exist_ok=True)
        terms = sorted({(k, v) for k, v in ew.items() if len(k.split()) <= 4 and k != v and not CODES.search(k)})
        out.write_text('# Terms of the Italian European Wars (FX Interactive): use them as they are.\n'
                       '# english = italiano\n' + ''.join(f'{k} = {v}\n' for k, v in terms) +
                       ''.join(f'{k.title()} = {v}\n' for k, v in NEW_NATIONS.items()), encoding='utf-8')
        print(f'{len(terms)} terms in {out}')
    elif cmd == 'import':
        added = 0
        for f in sys.argv[2:]:
            en = None
            for line in Path(f).read_text(encoding='utf-8').splitlines():
                if line.startswith('< '):
                    en = line[2:]
                elif line.startswith('> ') and en is not None:
                    if line[2:].strip():
                        tm[en] = line[2:]
                        added += 1
                    en = None
        save_tm(tm)
        print(f'{added} units into {TM}')


if __name__ == '__main__':
    main()
