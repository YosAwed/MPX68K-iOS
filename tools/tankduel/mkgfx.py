#!/usr/bin/env python3
"""Generate gfx.h for TANK DUEL: sprite patterns, BG tiles and the font.

All artwork is drawn here procedurally (no external assets), so the disk
contains nothing but original material.
"""
import math, sys

# ---------------------------------------------------------------- sprites
# Tank colour indices (palette blocks 2 and 3 share the layout):
# 1 hull dark, 2 hull mid, 3 hull light, 4 tread dark, 5 tread light,
# 6 barrel, 7 hatch
def tank_pixel(u, v, phase):
    # u: right, v: down, in the "facing up" frame, origin at the centre
    if abs(u) < 1.05 and -8.0 <= v <= -1.0:
        return 6
    r2 = u * u + (v - 1.0) ** 2
    if r2 < 1.3 ** 2:
        return 7
    if r2 < 3.3 ** 2:
        return 3
    if abs(u) < 4.2 and -5.2 <= v <= 6.2:
        if abs(u) > 3.3 or v > 5.3 or v < -4.4:
            return 1
        return 2
    if 4.2 <= abs(u) <= 7.2 and -6.8 <= v <= 6.8:
        return 4 if int(math.floor((v + 7 + phase) / 1.5)) % 2 == 0 else 5
    return 0

def render(fn, angle_deg, *args):
    a = math.radians(angle_deg)
    ca, sa = math.cos(a), math.sin(a)
    img = []
    for y in range(16):
        row = []
        for x in range(16):
            votes = {}
            for sy in range(4):
                for sx in range(4):
                    px = x + (sx + 0.5) / 4 - 8
                    py = y + (sy + 0.5) / 4 - 8
                    u = px * ca + py * sa
                    v = -px * sa + py * ca
                    c = fn(u, v, *args)
                    votes[c] = votes.get(c, 0) + 1
            # transparent only if it clearly dominates
            best = max(votes.items(), key=lambda kv: (kv[1] if kv[0] else kv[1] - 3, kv[0]))
            row.append(best[0])
        img.append(row)
    return img

def circle_img(layers):
    """layers: list of (radius, colour), drawn largest first."""
    img = [[0] * 16 for _ in range(16)]
    for r, c in layers:
        for y in range(16):
            for x in range(16):
                if (x + 0.5 - 8) ** 2 + (y + 0.5 - 8) ** 2 < r * r:
                    img[y][x] = c
    return img

def ring_img(r0, r1, c, dots=0):
    img = [[0] * 16 for _ in range(16)]
    for y in range(16):
        for x in range(16):
            d = math.hypot(x + 0.5 - 8, y + 0.5 - 8)
            if r0 <= d < r1:
                ang = math.atan2(y + 0.5 - 8, x + 0.5 - 8)
                if not dots or int((ang + math.pi) / (2 * math.pi) * dots * 2) % 2 == 0:
                    img[y][x] = c
    return img

def arrow_img():
    rows = [
        "................",
        "................",
        "................",
        "................",
        "....11111111....",
        "....12222221....",
        ".....122221.....",
        "......1221......",
        ".......11.......",
    ]
    img = [[0] * 16 for _ in range(16)]
    for y, r in enumerate(rows):
        for x, ch in enumerate(r):
            if ch != '.':
                img[y][x] = int(ch)
    return img

# Effects palette (block 4): 1 white, 2 yellow, 3 orange, 4 red, 5 smoke, 6 dark smoke
sprites = []
names = []
def add(name, img):
    names.append(name)
    sprites.append(img)

add("SP_BLANK", [[0] * 16 for _ in range(16)])
for ph in (0, 1):
    add("SP_TANK_UP%d" % ph, render(tank_pixel, 0, ph * 0.75))
    add("SP_TANK_RIGHT%d" % ph, render(tank_pixel, 90, ph * 0.75))
    add("SP_TANK_DIAG%d" % ph, render(tank_pixel, 45, ph * 0.75))
add("SP_BULLET", circle_img([(2.6, 2), (1.6, 1)]))
add("SP_EXPL0", circle_img([(3.5, 3), (2.4, 2), (1.2, 1)]))
add("SP_EXPL1", circle_img([(6.0, 4), (4.6, 3), (3.0, 2), (1.5, 1)]))
add("SP_EXPL2", circle_img([(7.8, 5), (6.4, 4), (4.6, 3), (2.5, 2)]))
add("SP_EXPL3", ring_img(4.5, 7.9, 6, dots=0))
add("SP_EXPL4", ring_img(6.0, 8.0, 6, dots=6))
add("SP_SPARK", ring_img(2.0, 4.2, 2, dots=4))
add("SP_ARROW", arrow_img())

def sprite_bytes(img):
    out = []
    for bx, by in ((0, 0), (0, 8), (8, 0), (8, 8)):     # TL, BL, TR, BR
        for y in range(8):
            for x in range(0, 8, 2):
                out.append((img[by + y][bx + x] << 4) | img[by + y][bx + x + 1])
    return out

# ---------------------------------------------------------------- BG tiles
# BG palette (block 1): 1 floor, 2 floor line, 3 steel light, 4 steel mid,
# 5 steel dark, 6 brick light, 7 brick mid, 8 mortar, 9 panel, 10 text,
# 11 shadow
tiles = []
tnames = []
def tadd(name, img):
    tnames.append(name)
    tiles.append(img)

def floor(variant):
    img = [[1] * 8 for _ in range(8)]
    for i in range(8):
        img[7][i] = 2
        img[i][7] = 2
    if variant:
        img[3][3] = 2
    return img

def steel():
    img = [[4] * 8 for _ in range(8)]
    for i in range(8):
        img[0][i] = 3; img[i][0] = 3
        img[7][i] = 5; img[i][7] = 5
    img[0][7] = 4; img[7][0] = 4
    img[3][3] = 3; img[3][4] = 5; img[4][3] = 5; img[4][4] = 5
    return img

def brick():
    img = [[7] * 8 for _ in range(8)]
    for x in range(8):
        img[3][x] = 8; img[7][x] = 8
        img[0][x] = 6; img[4][x] = 6
    for y in range(0, 3):
        img[y][5] = 8
    for y in range(4, 7):
        img[y][1] = 8
    img[0][5] = 8; img[4][1] = 8
    return img

tadd("T_FLOOR", floor(0))
tadd("T_FLOOR2", floor(1))
tadd("T_STEEL", steel())
tadd("T_BRICK", brick())
tadd("T_PANEL", [[9] * 8 for _ in range(8)])
tadd("T_RUBBLE", [[1 if (x * 3 + y * 5) % 7 else 2 for x in range(8)] for y in range(8)])

FONT = {
 'A': ".###. #...# #...# ##### #...# #...# #...#",
 'B': "####. #...# #...# ####. #...# #...# ####.",
 'C': ".###. #...# #.... #.... #.... #...# .###.",
 'D': "####. #...# #...# #...# #...# #...# ####.",
 'E': "##### #.... #.... ####. #.... #.... #####",
 'F': "##### #.... #.... ####. #.... #.... #....",
 'G': ".###. #...# #.... #.### #...# #...# .####",
 'H': "#...# #...# #...# ##### #...# #...# #...#",
 'I': ".###. ..#.. ..#.. ..#.. ..#.. ..#.. .###.",
 'J': "..### ...#. ...#. ...#. #..#. #..#. .##..",
 'K': "#...# #..#. #.#.. ##... #.#.. #..#. #...#",
 'L': "#.... #.... #.... #.... #.... #.... #####",
 'M': "#...# ##.## #.#.# #.#.# #...# #...# #...#",
 'N': "#...# ##..# #.#.# #..## #...# #...# #...#",
 'O': ".###. #...# #...# #...# #...# #...# .###.",
 'P': "####. #...# #...# ####. #.... #.... #....",
 'Q': ".###. #...# #...# #...# #.#.# #..#. .##.#",
 'R': "####. #...# #...# ####. #.#.. #..#. #...#",
 'S': ".#### #.... #.... .###. ....# ....# ####.",
 'T': "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#..",
 'U': "#...# #...# #...# #...# #...# #...# .###.",
 'V': "#...# #...# #...# #...# #...# .#.#. ..#..",
 'W': "#...# #...# #...# #.#.# #.#.# #.#.# .#.#.",
 'X': "#...# #...# .#.#. ..#.. .#.#. #...# #...#",
 'Y': "#...# #...# .#.#. ..#.. ..#.. ..#.. ..#..",
 'Z': "##### ....# ...#. ..#.. .#... #.... #####",
 '0': ".###. #...# #..## #.#.# ##..# #...# .###.",
 '1': "..#.. .##.. ..#.. ..#.. ..#.. ..#.. .###.",
 '2': ".###. #...# ....# ...#. ..#.. .#... #####",
 '3': "####. ....# ....# .###. ....# ....# ####.",
 '4': "...#. ..##. .#.#. #..#. ##### ...#. ...#.",
 '5': "##### #.... ####. ....# ....# #...# .###.",
 '6': "..##. .#... #.... ####. #...# #...# .###.",
 '7': "##### ....# ...#. ..#.. .#... .#... .#...",
 '8': ".###. #...# #...# .###. #...# #...# .###.",
 '9': ".###. #...# #...# .#### ....# ...#. .##..",
 '-': "..... ..... ..... ##### ..... ..... .....",
 '!': "..#.. ..#.. ..#.. ..#.. ..#.. ..... ..#..",
 '.': "..... ..... ..... ..... ..... ..... ..#..",
 ':': "..... ..#.. ..... ..... ..... ..#.. .....",
 '/': "....# ...#. ...#. ..#.. .#... .#... #....",
 '?': ".###. #...# ....# ...#. ..#.. ..... ..#..",
 '>': ".#... ..#.. ...#. ....# ...#. ..#.. .#...",
 '(': "...#. ..#.. .#... .#... .#... ..#.. ...#.",
 ')': ".#... ..#.. ...#. ...#. ...#. ..#.. .#...",
 '=': "..... ..... ##### ..... ##### ..... .....",
 '+': "..... ..#.. ..#.. ##### ..#.. ..#.. .....",
}
FONT_ORDER = " " + "".join(FONT.keys())

def glyph_rows(ch):
    if ch == ' ':
        return ["....."] * 7
    return FONT[ch].split()

font_first = len(tiles)
for ch in FONT_ORDER:
    rows = glyph_rows(ch)
    img = [[9] * 8 for _ in range(8)]
    for y in range(7):
        for x in range(5):
            if rows[y][x] == '#':
                img[y][x + 1] = 10
                if y + 1 < 8 and x + 2 < 8 and img[y + 1][x + 2] == 9:
                    img[y + 1][x + 2] = 11
    # shadow must not cover letter pixels: redo letters on top
    for y in range(7):
        for x in range(5):
            if rows[y][x] == '#':
                img[y][x + 1] = 10
    tiles.append(img)
    tnames.append(None)

# Big letters for the title: 5x7 glyph at 3x scale with a shadow = 16x24
# (drawn into 2x3 tiles: 15 wide + shadow, 21 tall + shadow)
TITLE = "TANKDUEL"
big_first = len(tiles)
big_index = {}
for ch in sorted(set(TITLE)):
    rows = glyph_rows(ch)
    img = [[9] * 16 for _ in range(24)]
    for y in range(7):
        for x in range(5):
            if rows[y][x] == '#':
                for dy in range(3):
                    for dx in range(3):
                        yy, xx = y * 3 + dy + 1, x * 3 + dx + 1
                        if yy < 24 and xx < 16 and img[yy][xx] == 9:
                            img[yy][xx] = 11
    for y in range(7):
        for x in range(5):
            if rows[y][x] == '#':
                for dy in range(3):
                    for dx in range(3):
                        c = 10
                        if dy == 0 and (y == 0 or rows[y - 1][x] != '#'):
                            c = 12
                        if dy == 2 and (y == 6 or rows[y + 1][x] != '#'):
                            c = 13
                        img[y * 3 + dy][x * 3 + dx] = c
    big_index[ch] = len(tiles) - big_first
    for ty in range(3):
        for tx in range(2):
            tiles.append([row[tx * 8:tx * 8 + 8] for row in img[ty * 8:ty * 8 + 8]])
            tnames.append(None)

def tile_bytes(img):
    out = []
    for y in range(8):
        for x in range(0, 8, 2):
            out.append((img[y][x] << 4) | img[y][x + 1])
    return out


# ---------------------------------------------------------------- maps
# Top half (15 rows of 32) of each 32x30 arena; the bottom half is the top
# half turned 180 degrees, so both players get the same arena.
# '#' steel (bullets bounce), 'B' brick (one shot breaks it), '1' top-left
# tile of player 1's 16x16 start (player 2 starts at the mirrored place).
MAPS = [
 ("CROSSFIRE", [
  "################################",
  "#..............................#",
  "#..1...........................#",
  "#..............................#",
  "#.......BB..........######.....#",
  "#.......BB..........#..........#",
  "#...................#..........#",
  "#....######.........#....BB....#",
  "#.........#..............BB....#",
  "#.........#.....BBBB...........#",
  "#.........#.....BBBB.....###...#",
  "#..........................#...#",
  "#.....BB...........###.....#...#",
  "#.....BB...........#...........#",
  "#..................#...........#",
 ]),
 ("BRICKYARD", [
  "################################",
  "#..............................#",
  "#..1...........................#",
  "#..............................#",
  "#......BBBB....BBBB....BBBB....#",
  "#......B..B....B..B....B..B....#",
  "#......BBBB....BBBB....BBBB....#",
  "#..............................#",
  "#...##.....................##..#",
  "#...##.....BBBBBBBBBB......##..#",
  "#..........B........B..........#",
  "#..........B...##...B..........#",
  "#......BBBBB...##...BBBBB......#",
  "#..............................#",
  "#..............................#",
 ]),
 ("PILLARS", [
  "################################",
  "#..............................#",
  "#..1...........................#",
  "#..............................#",
  "#.....##.....##.....##.....##..#",
  "#.....##.....##.....##.....##..#",
  "#..............................#",
  "#..............B......B........#",
  "#..##....##....B......B....##..#",
  "#..##....##....B......B....##..#",
  "#..............B......B........#",
  "#..............................#",
  "#.....##.....BBBB.....##.......#",
  "#.....##.............##........#",
  "#..............................#",
 ]),
]

def full_map(top):
    assert len(top) == 15
    for r in top:
        assert len(r) == 32, (r, len(r))
    rows = [list(r) for r in top]
    for y in range(15):
        rows.append([None] * 32)
    for y in range(15):
        for x in range(32):
            c = top[y][x]
            rows[29 - y][31 - x] = '.' if c == '1' else c
    return ["".join(r) for r in rows]

def check_map(name, rows):
    solid = lambda x, y: rows[y][x] in "#B"
    steel = lambda x, y: rows[y][x] == "#"
    # 2x2 placements free of steel: bricks can be shot away
    ok = lambda x, y: all(not steel(x + i, y + j) for i in (0, 1) for j in (0, 1))
    sx = sy = None
    for y in range(30):
        for x in range(32):
            if rows[y][x] == '1':
                sx, sy = x, y
    assert sx is not None, name
    assert all(not solid(sx + i, sy + j) for i in (0, 1) for j in (0, 1)), name
    seen = {(sx, sy)}
    todo = [(sx, sy)]
    while todo:
        x, y = todo.pop()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            n = (x + dx, y + dy)
            if 0 <= n[0] < 31 and 0 <= n[1] < 29 and n not in seen and ok(*n):
                seen.add(n)
                todo.append(n)
    p2 = (30 - sx, 28 - sy)
    assert p2 in seen, "%s: player 2 unreachable" % name

map_rows = []
for name, top in MAPS:
    rows = full_map(top)
    check_map(name, rows)
    map_rows.append(rows)

TILE_BASE = 128
assert len(sprites) <= 32, len(sprites)
assert TILE_BASE + len(tiles) <= 256, len(tiles)

o = []
o.append("/* Generated by mkgfx.py: do not edit. */")
o.append("#define NUM_SPRITES %d" % len(sprites))
for i, n in enumerate(names):
    o.append("#define %s %d" % (n, i))
o.append("#define TILE_BASE %d" % TILE_BASE)
o.append("#define NUM_TILES %d" % len(tiles))
for i, n in enumerate(tnames):
    if n:
        o.append("#define %s %d" % (n, TILE_BASE + i))
o.append("#define FONT_FIRST %d" % (TILE_BASE + font_first))
o.append('static const char font_order[] = "%s";' % FONT_ORDER.replace('\\', '\\\\'))
o.append("#define BIG_FIRST %d" % (TILE_BASE + big_first))
o.append('static const char big_order[] = "%s";' % "".join(sorted(big_index, key=big_index.get)))
def arr(name, rows):
    o.append("static const unsigned char %s[] = {" % name)
    for r in rows:
        o.append("  " + ",".join("0x%02x" % b for b in r) + ",")
    o.append("};")
arr("sprite_data", [sprite_bytes(s) for s in sprites])
arr("tile_data", [tile_bytes(t) for t in tiles])
o.append("#define NUM_MAPS %d" % len(MAPS))
o.append("static const char *const map_names[] = {" + ",".join('"%s"' % n for n, _ in MAPS) + "};")
o.append("static const char map_data[%d][30][33] = {" % len(MAPS))
for rows in map_rows:
    o.append("  {" + ",".join('"%s"' % r for r in rows) + "},")
o.append("};")
open(sys.argv[1] if len(sys.argv) > 1 else "gfx.h", "w").write("\n".join(o) + "\n")

if "--preview" in sys.argv:
    for n, s in zip(names, sprites):
        print(n)
        for r in s:
            print("".join(".123456789ABCDEF"[c] for c in r))
