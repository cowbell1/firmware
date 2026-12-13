#!/usr/bin/env python3
"""Render OpenStreetMap data into an InkHUD SD card map file (/Map/MapTile.bin).

Tiles are web-mercator 256 x 256, 1 bit per pixel, styled for e-paper: cased roads, hatched water,
railways, buildings at the closest zoom, place / road / water names with white halos.

  render  --geojson AREA.geojsonseq --bbox W,S,E,N --zooms 10-16 --out MapTile.bin
          (GeoJSON sequence from: osmium export AREA.osm.pbf -f geojsonseq)
  preview MapTile.bin --zoom Z --lat LAT --lon LON --out PNG [--size N]   (reads tiles back the way the firmware does)

File format (read by src/graphics/niche/InkHUD/Applets/Bases/Map/SDMapTiles.cpp):
  header  "MTB1", layout u8, gridColumns u8, gridRows u8, blockCount u8, tileCount u32, dataSize u32
  index   grid layout: per block zoom u8, originX u16, originY u16; tile = block * cols * rows + dx * rows + dy
  payload per tile: kind u8 (0 LZ4, 1 white, 2 black), compressedSize u16, dataOffset u32
  data    LZ4 blocks of 8192 bytes: column-major, byte = (x / 8) * 256 + y, bit = x % 8, 1 = black
"""

import argparse
import base64
import io
import json
import math
import os
import struct
import sys
import time
from collections import defaultdict

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

TILE = 256
TILE_BYTES = 8192
GRID = 16  # Tiles per block side (grid layout)
KIND_LZ4, KIND_WHITE, KIND_BLACK = 0, 1, 2
FONT_DIR = '/usr/share/fonts/truetype/dejavu/'

# ---------------------------------------------------------------- LZ4 (block format)
try:
    import lz4.block as _lz4

    def lz4_compress(data):
        return _lz4.compress(data, store_size=False, mode='high_compression')
except ImportError:  # Pure Python fallback: greedy, standard block format
    def lz4_compress(data):
        n = len(data)
        out = bytearray()
        table = {}
        anchor = i = 0
        limit = n - 12  # A match may not start in the last 12 bytes
        while i < limit:
            key = data[i:i + 4]
            cand = table.get(key)
            table[key] = i
            if cand is None or i - cand > 0xFFFF:
                i += 1
                continue
            mlen = 4
            while i + mlen < n - 5 and data[cand + mlen] == data[i + mlen]:
                mlen += 1
            lit = i - anchor
            token_l = min(lit, 15)
            token_m = min(mlen - 4, 15)
            out.append((token_l << 4) | token_m)
            if lit >= 15:
                rest = lit - 15
                while rest >= 255:
                    out.append(255)
                    rest -= 255
                out.append(rest)
            out += data[anchor:i]
            off = i - cand
            out += bytes((off & 0xFF, off >> 8))
            if mlen - 4 >= 15:
                rest = mlen - 4 - 15
                while rest >= 255:
                    out.append(255)
                    rest -= 255
                out.append(rest)
            for j in range(i + 1, min(i + mlen, limit)):
                table[data[j:j + 4]] = j
            i += mlen
            anchor = i
        lit = n - anchor
        out.append(min(lit, 15) << 4)
        if lit >= 15:
            rest = lit - 15
            while rest >= 255:
                out.append(255)
                rest -= 255
            out.append(rest)
        out += data[anchor:]
        return bytes(out)


def lz4_decompress(src, capacity):
    """Port of MapTileUtils::decompress() in the firmware, to check what we write"""
    s, out = 0, bytearray()
    n = len(src)
    while s < n:
        token = src[s]; s += 1
        lit = token >> 4
        if lit == 15:
            while True:
                e = src[s]; s += 1
                lit += e
                if e != 255:
                    break
        out += src[s:s + lit]; s += lit
        if s >= n:
            break
        off = src[s] | (src[s + 1] << 8); s += 2
        if off == 0 or off > len(out):
            raise ValueError('bad offset')
        mlen = (token & 15) + 4
        if mlen == 19:
            while True:
                e = src[s]; s += 1
                mlen += e
                if e != 255:
                    break
        for _ in range(mlen):
            out.append(out[-off])
        if len(out) > capacity:
            raise ValueError('overflow')
    return bytes(out)


# ---------------------------------------------------------------- tile bitmap packing
_REV = bytes(int(f'{b:08b}'[::-1], 2) for b in range(256))


def pack_tile(img):
    """256 x 256 'L' image (black < 128) -> firmware tile bytes"""
    bw = img.point(lambda v: 255 if v < 128 else 0).convert('1')  # 1 = black
    rows = bw.tobytes().translate(_REV)  # Row-major, now LSB = leftmost pixel
    out = bytearray(TILE_BYTES)
    for bx in range(32):
        out[bx * 256:(bx + 1) * 256] = rows[bx::32]
    return bytes(out)


def unpack_tile(data):
    img = Image.new('L', (TILE, TILE), 255)
    px = img.load()
    for bx in range(32):
        for y in range(256):
            b = data[bx * 256 + y]
            if b:
                for bit in range(8):
                    if b & (1 << bit):
                        px[bx * 8 + bit, y] = 0
    return img


# ---------------------------------------------------------------- projection
def lonlat_to_world(lon, lat):
    """Web mercator pixel at zoom 0 (0..256)"""
    lat = max(-85.05, min(85.05, lat))
    x = (lon + 180.0) / 360.0 * TILE
    s = math.sin(math.radians(lat))
    y = (0.5 - math.log((1 + s) / (1 - s)) / (4 * math.pi)) * TILE
    return x, y


def tile_range(bbox, z):
    w, s, e, n = bbox
    x0, y0 = lonlat_to_world(w, n)
    x1, y1 = lonlat_to_world(e, s)
    k = 2 ** z
    return int(x0 * k // TILE), int(y0 * k // TILE), int(x1 * k // TILE), int(y1 * k // TILE)


# ---------------------------------------------------------------- styles
ROAD_CLASS = {
    'motorway': 7, 'trunk': 7, 'primary': 6, 'secondary': 5, 'tertiary': 4,
    'motorway_link': 5, 'trunk_link': 5, 'primary_link': 4, 'secondary_link': 3, 'tertiary_link': 3,
    'residential': 2, 'unclassified': 2, 'living_street': 2, 'road': 2, 'service': 1, 'track': 0,
}
# rank -> zoom -> (outer width, inner white width); inner 0 = solid black line
ROAD_STYLE = {
    7: {10: (2, 0), 11: (3, 0), 12: (4, 0), 13: (6, 2), 14: (8, 4), 15: (11, 7), 16: (14, 10), 17: (20, 15)},
    6: {10: (1, 0), 11: (2, 0), 12: (3, 0), 13: (4, 0), 14: (7, 3), 15: (9, 5), 16: (12, 8), 17: (17, 12)},
    5: {11: (1, 0), 12: (2, 0), 13: (3, 0), 14: (5, 2), 15: (8, 4), 16: (10, 6), 17: (14, 10)},
    4: {12: (1, 0), 13: (2, 0), 14: (3, 0), 15: (6, 2), 16: (9, 5), 17: (13, 9)},
    3: {13: (1, 0), 14: (2, 0), 15: (4, 0), 16: (6, 2), 17: (9, 5)},
    2: {13: (1, 0), 14: (1, 0), 15: (5, 2), 16: (8, 4), 17: (12, 8)},
    1: {15: (1, 0), 16: (3, 0), 17: (5, 2)},
}
WATER_AREA = {('natural', 'water'), ('waterway', 'riverbank'), ('landuse', 'reservoir'), ('landuse', 'basin'),
              ('natural', 'bay'), ('water', 'river'), ('water', 'lake'), ('water', 'pond')}
PLACE = {  # place -> (min zoom, font size)
    'city': (10, 17), 'town': (10, 14), 'village': (11, 12), 'hamlet': (13, 11),
    'suburb': (13, 11), 'neighbourhood': (15, 10), 'locality': (15, 10),
}

_fonts = {}


def font(name, size):
    key = (name, size)
    if key not in _fonts:
        _fonts[key] = ImageFont.truetype(FONT_DIR + name, size)
    return _fonts[key]


# ---------------------------------------------------------------- data
class Feature:
    __slots__ = ('kind', 'rank', 'tags', 'parts', 'bbox', 'holes')

    def __init__(self, kind, rank, tags, parts, holes=()):
        self.kind, self.rank, self.tags, self.parts, self.holes = kind, rank, tags, parts, set(holes)
        xs = [p[0] for part in parts for p in part]
        ys = [p[1] for part in parts for p in part]
        self.bbox = (min(xs), min(ys), max(xs), max(ys))


def classify(tags, gtype):
    if gtype in ('Polygon', 'MultiPolygon'):
        for k, v in tags.items():
            if (k, v) in WATER_AREA:
                return 'water', 0
        if 'building' in tags and tags['building'] != 'no':
            return 'building', 0
        return None, 0
    if gtype in ('LineString', 'MultiLineString'):
        hw = tags.get('highway')
        if hw in ROAD_CLASS:
            return 'road', ROAD_CLASS[hw]
        rw = tags.get('railway')
        if rw in ('rail', 'light_rail') and tags.get('service') not in ('yard', 'siding', 'spur'):
            return 'rail', 0
        ww = tags.get('waterway')
        if ww in ('river', 'canal'):
            return 'river', 0
        if ww in ('stream', 'ditch', 'drain'):
            return 'stream', 0
        return None, 0
    if gtype == 'Point' and tags.get('place') in PLACE and tags.get('name'):
        return 'place', 0
    return None, 0


def load(path):
    feats = []
    with open(path, 'rb') as f:
        for raw in f:
            raw = raw.strip().lstrip(b'\x1e')
            if not raw:
                continue
            obj = json.loads(raw)
            g = obj.get('geometry') or {}
            tags = obj.get('properties') or {}
            gtype = g.get('type')
            kind, rank = classify(tags, gtype)
            if not kind:
                continue
            c = g['coordinates']
            holes = []
            if gtype == 'Point':
                parts = [[lonlat_to_world(*c)]]
            elif gtype == 'LineString':
                parts = [[lonlat_to_world(*p) for p in c]]
            elif gtype == 'MultiLineString':
                parts = [[lonlat_to_world(*p) for p in line] for line in c]
            else:  # Polygon / MultiPolygon: first ring of each polygon is the outline, the rest are holes
                polys = [c] if gtype == 'Polygon' else c
                parts = []
                for poly in polys:
                    for r, ring in enumerate(poly):
                        if r:
                            holes.append(len(parts))
                        parts.append([lonlat_to_world(*p) for p in ring])
            if not parts or not parts[0]:
                continue
            feats.append(Feature(kind, rank, tags, parts, holes))
    return feats


CELL_Z = 12  # Spatial index cell = one zoom-12 tile


def index(feats):
    cells = defaultdict(list)
    k = 2 ** CELL_Z / TILE
    for i, f in enumerate(feats):
        x0, y0, x1, y1 = f.bbox
        for cx in range(int(x0 * k), int(x1 * k) + 1):
            for cy in range(int(y0 * k), int(y1 * k) + 1):
                cells[(cx, cy)].append(i)
    return cells


def features_in(feats, cells, wx0, wy0, wx1, wy1):
    """Features whose bbox meets a zoom-0 world rectangle"""
    k = 2 ** CELL_Z / TILE
    seen = set()
    out = []
    for cx in range(int(wx0 * k), int(wx1 * k) + 1):
        for cy in range(int(wy0 * k), int(wy1 * k) + 1):
            for i in cells.get((cx, cy), ()):
                if i in seen:
                    continue
                seen.add(i)
                b = feats[i].bbox
                if b[2] >= wx0 and b[0] <= wx1 and b[3] >= wy0 and b[1] <= wy1:
                    out.append(feats[i])
    return out


# ---------------------------------------------------------------- labels (placed once per zoom, in zoom pixels)
class Label:
    __slots__ = ('text', 'font', 'x', 'y', 'angle', 'box', 'shield')

    def __init__(self, text, fnt, x, y, angle, box, shield=False):
        self.text, self.font, self.x, self.y, self.angle, self.box, self.shield = text, fnt, x, y, angle, box, shield


def text_size(fnt, text):
    b = fnt.getbbox(text)
    return b[2] - b[0], b[3] - b[1]


def rotated_box(cx, cy, w, h, angle_deg):
    a = math.radians(angle_deg)
    hw = (abs(w * math.cos(a)) + abs(h * math.sin(a))) / 2 + 2
    hh = (abs(w * math.sin(a)) + abs(h * math.cos(a))) / 2 + 2
    return (cx - hw, cy - hh, cx + hw, cy + hh)


class Placer:
    def __init__(self):
        self.grid = defaultdict(list)
        self.by_name = defaultdict(list)
        self.labels = []

    def free(self, box):
        for gx in range(int(box[0] // 64), int(box[2] // 64) + 1):
            for gy in range(int(box[1] // 64), int(box[3] // 64) + 1):
                for b in self.grid[(gx, gy)]:
                    if box[0] < b[2] and box[2] > b[0] and box[1] < b[3] and box[3] > b[1]:
                        return False
        return True

    def take(self, label, name_gap=0):
        box = label.box
        if not self.free(box):
            return False
        if name_gap:
            for (x, y) in self.by_name[label.text]:
                if (x - label.x) ** 2 + (y - label.y) ** 2 < name_gap ** 2:
                    return False
        for gx in range(int(box[0] // 64), int(box[2] // 64) + 1):
            for gy in range(int(box[1] // 64), int(box[3] // 64) + 1):
                self.grid[(gx, gy)].append(box)
        self.by_name[label.text].append((label.x, label.y))
        self.labels.append(label)
        return True


def line_label_spots(pts, need):
    """Midpoints and angles of straight-enough stretches long enough for a label, longest first"""
    spots = []
    for i in range(len(pts) - 1):
        (x0, y0), (x1, y1) = pts[i], pts[i + 1]
        L = math.hypot(x1 - x0, y1 - y0)
        if L >= need:
            ang = math.degrees(math.atan2(y1 - y0, x1 - x0))
            if ang > 90:
                ang -= 180
            elif ang < -90:
                ang += 180
            spots.append((L, (x0 + x1) / 2, (y0 + y1) / 2, ang))
    spots.sort(reverse=True)
    return spots


def place_labels(feats, z):
    k = 2 ** z
    P = Placer()
    # Places: biggest first
    order = ['city', 'town', 'village', 'suburb', 'hamlet', 'neighbourhood', 'locality']
    places = [f for f in feats if f.kind == 'place' and z >= PLACE[f.tags['place']][0]]
    places.sort(key=lambda f: order.index(f.tags['place']))
    for f in places:
        size = PLACE[f.tags['place']][1] + (2 if z >= 14 and f.tags['place'] in ('city', 'town') else 0)
        fnt = font('DejaVuSans-Bold.ttf', size)
        x, y = f.parts[0][0][0] * k, f.parts[0][0][1] * k
        w, h = text_size(fnt, f.tags['name'])
        P.take(Label(f.tags['name'], fnt, x, y, 0, rotated_box(x, y, w, h, 0)))
    # Route shields (refs) on major roads at middle zooms
    if 11 <= z <= 14:
        fnt = font('DejaVuSansCondensed-Bold.ttf', 10)
        for f in sorted((f for f in feats if f.kind == 'road' and f.rank >= 6 and f.tags.get('ref')), key=lambda f: -f.rank):
            ref = f.tags['ref'].split(';')[0].strip()
            w, h = text_size(fnt, ref)
            for part in f.parts:
                pts = [(x * k, y * k) for x, y in part]
                for L, x, y, _ in line_label_spots(pts, 20)[:3]:
                    if P.take(Label(ref, fnt, x, y, 0, rotated_box(x, y, w + 8, h + 6, 0), shield=True), name_gap=350):
                        break
    # Road names
    name_min = {7: 13, 6: 13, 5: 14, 4: 14, 3: 15, 2: 15}
    fnt = font('DejaVuSansCondensed-Bold.ttf', 11 if z >= 16 else 10)
    roads = [f for f in feats if f.kind == 'road' and f.tags.get('name') and z >= name_min.get(f.rank, 99)]
    roads.sort(key=lambda f: -f.rank)
    for f in roads:
        name = f.tags['name']
        w, h = text_size(fnt, name)
        for part in f.parts:
            pts = [(x * k, y * k) for x, y in part]
            for L, x, y, ang in line_label_spots(pts, w + 10)[:4]:
                if P.take(Label(name, fnt, x, y, ang, rotated_box(x, y, w, h, ang)), name_gap=500):
                    break
    # Water names
    if z >= 12:
        fnt = font('DejaVuSans-BoldOblique.ttf', 11)
        for f in feats:
            name = f.tags.get('name')
            if not name:
                continue
            w, h = text_size(fnt, name)
            if f.kind == 'water':
                x0, y0, x1, y1 = (v * k for v in f.bbox)
                if x1 - x0 > w * 1.4 and y1 - y0 > h * 3:
                    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
                    P.take(Label(name, fnt, cx, cy, 0, rotated_box(cx, cy, w, h, 0)), name_gap=800)
            elif f.kind == 'river' and z >= 13:
                for part in f.parts:
                    pts = [(x * k, y * k) for x, y in part]
                    for L, x, y, ang in line_label_spots(pts, w + 10)[:2]:
                        if P.take(Label(name, fnt, x, y, ang, rotated_box(x, y, w, h, ang)), name_gap=800):
                            break
    return P.labels


# ---------------------------------------------------------------- drawing
def dashed(draw, pts, width, on, off, fill):
    """Dash k covers distance [k * period, k * period + on] along the whole line"""
    period = on + off
    s0 = 0.0
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        L = math.hypot(x1 - x0, y1 - y0)
        if L <= 0:
            continue
        s1 = s0 + L
        k = int(s0 // period)
        while k * period < s1:
            a = max(s0, k * period)
            b = min(s1, k * period + on)
            if b > a:
                ta, tb = (a - s0) / L, (b - s0) / L
                draw.line([(x0 + (x1 - x0) * ta, y0 + (y1 - y0) * ta), (x0 + (x1 - x0) * tb, y0 + (y1 - y0) * tb)], fill=fill, width=width)
            k += 1
        s0 = s1


def draw_label(img, lab, ox, oy):
    """Text with a white halo; shields get a white box with a black border"""
    w, h = text_size(lab.font, lab.text)
    pad = 4
    halo = Image.new('L', (w + 2 * pad + 4, h + 2 * pad + 6), 0)
    core = Image.new('L', halo.size, 0)
    dh, dc = ImageDraw.Draw(halo), ImageDraw.Draw(core)
    dh.fontmode = dc.fontmode = '1'
    b = lab.font.getbbox(lab.text)
    tx, ty = pad + 2 - b[0], pad + 2 - b[1]
    if lab.shield:
        dh.rectangle([0, 0, halo.size[0] - 1, halo.size[1] - 1], fill=255)
        dc.rectangle([1, 1, halo.size[0] - 2, halo.size[1] - 2], outline=255, width=1)
    else:
        dh.text((tx, ty), lab.text, font=lab.font, fill=255, stroke_width=2, stroke_fill=255)
    dc.text((tx, ty), lab.text, font=lab.font, fill=255)
    if lab.angle:
        halo = halo.rotate(-lab.angle, resample=Image.NEAREST, expand=True)
        core = core.rotate(-lab.angle, resample=Image.NEAREST, expand=True)
    px = int(round(lab.x - ox - halo.size[0] / 2))
    py = int(round(lab.y - oy - halo.size[1] / 2))
    img.paste(255, (px, py, px + halo.size[0], py + halo.size[1]), halo)
    img.paste(0, (px, py, px + core.size[0], py + core.size[1]), core)


def render_area(feats, cells, labels, z, tx0, ty0, ntx, nty, margin=96):
    """Render tiles [tx0, tx0+ntx) x [ty0, ty0+nty) at zoom z as one image (plus margin)"""
    k = 2 ** z
    W, H = ntx * TILE + 2 * margin, nty * TILE + 2 * margin
    ox, oy = tx0 * TILE - margin, ty0 * TILE - margin  # Zoom-z pixel at image (0, 0)
    img = Image.new('L', (W, H), 255)
    d = ImageDraw.Draw(img)
    sel = features_in(feats, cells, ox / k, oy / k, (ox + W) / k, (oy + H) / k)

    def P(part):
        return [(x * k - ox, y * k - oy) for x, y in part]

    # Water: mask, then hatch inside and outline
    mask = Image.new('L', (W, H), 0)
    dm = ImageDraw.Draw(mask)
    rw = {11: 1, 12: 2, 13: 2, 14: 3, 15: 5, 16: 7, 17: 10}
    for f in sel:
        if f.kind == 'water':
            # Outlines filled, then holes (islands) cleared
            for i, part in enumerate(f.parts):
                pts = P(part)
                if len(pts) >= 3 and i not in f.holes:
                    dm.polygon(pts, fill=255)
            for i in f.holes:
                pts = P(f.parts[i])
                if len(pts) >= 3:
                    dm.polygon(pts, fill=0)
        elif f.kind == 'river' and z >= 11:
            for part in f.parts:
                dm.line(P(part), fill=255, width=rw.get(z, 1), joint='curve')
    if mask.getbbox():
        hatch = Image.new('L', (W, H), 255)
        dh = ImageDraw.Draw(hatch)
        step = 4 if z >= 13 else 3
        shift = (ox + oy) % step  # Continuous pattern across tiles
        for c in range(-H - step, W + step, step):
            c0 = c - shift
            dh.line([(c0, 0), (c0 + H, H)], fill=0, width=1)
        img.paste(hatch, (0, 0), mask)
        edge = ImageChops.subtract(mask, mask.filter(ImageFilter.MinFilter(3)))
        img.paste(0, (0, 0), edge)

    # Streams
    if z >= 14:
        for f in sel:
            if f.kind == 'stream':
                for part in f.parts:
                    d.line(P(part), fill=0, width=1)

    # Buildings
    if z >= 16:
        for f in sel:
            if f.kind == 'building':
                for part in f.parts:
                    pts = P(part)
                    if len(pts) >= 3:
                        d.polygon(pts, outline=0)

    # Railways: black line with a dashed white center
    if z >= 12:
        for f in sel:
            if f.kind == 'rail':
                for part in f.parts:
                    pts = P(part)
                    if z >= 14:
                        d.line(pts, fill=0, width=4, joint='curve')
                        dashed(d, pts, 2, 6, 6, 255)
                    else:
                        d.line(pts, fill=0, width=1)

    # Roads: tracks dashed, then casings low to high, then white fills low to high
    roads = sorted((f for f in sel if f.kind == 'road'), key=lambda f: f.rank)
    if z >= 14:
        for f in roads:
            if f.rank == 0:
                for part in f.parts:
                    dashed(d, P(part), 1, 4, 3, 0)
    for f in roads:
        st = ROAD_STYLE.get(f.rank, {}).get(z)
        if st:
            for part in f.parts:
                pts = P(part)
                d.line(pts, fill=0, width=st[0], joint='curve')
                if st[0] >= 4:  # Round ends so casings meet cleanly
                    r = st[0] / 2
                    for (x, y) in (pts[0], pts[-1]):
                        d.ellipse([x - r + 0.5, y - r + 0.5, x + r - 0.5, y + r - 0.5], fill=0)
    for f in roads:
        st = ROAD_STYLE.get(f.rank, {}).get(z)
        if st and st[1]:
            for part in f.parts:
                pts = P(part)
                d.line(pts, fill=255, width=st[1], joint='curve')
                r = st[1] / 2
                if r >= 1.5:
                    for (x, y) in (pts[0], pts[-1]):
                        d.ellipse([x - r + 0.5, y - r + 0.5, x + r - 0.5, y + r - 0.5], fill=255)
    # Motorway / trunk fill: 50% dither so the big roads stand out
    if z >= 13:
        motor = Image.new('L', (W, H), 0)
        dmo = ImageDraw.Draw(motor)
        any_motor = False
        for f in roads:
            if f.rank == 7:
                st = ROAD_STYLE[7].get(z)
                for part in f.parts:
                    dmo.line(P(part), fill=255, width=max(1, st[1] - 2), joint='curve')
                    any_motor = True
        if any_motor:
            if motor.getbbox():
                # Checkerboard, black where x + y + ox + oy is even (continuous across tiles)
                rows = (bytes((0, 255)) * (W // 2 + 1), bytes((255, 0)) * (W // 2 + 1))
                p = (ox + oy) & 1
                dither = Image.frombytes('L', (W, H), b''.join(rows[(y + p) & 1][:W] for y in range(H)))
                img.paste(dither, (0, 0), motor)

    # Labels last
    for lab in labels:
        b = lab.box
        if b[2] >= ox and b[0] <= ox + W and b[3] >= oy and b[1] <= oy + H:
            draw_label(img, lab, ox, oy)

    tiles = {}
    for i in range(ntx):
        for j in range(nty):
            x, y = margin + i * TILE, margin + j * TILE
            tiles[(tx0 + i, ty0 + j)] = img.crop((x, y, x + TILE, y + TILE))
    return tiles


# ---------------------------------------------------------------- file
def write_map(path, tiles_by_zoom):
    """tiles_by_zoom: {z: {(x, y): bytes or None (white)}}"""
    blocks = []
    for z in sorted(tiles_by_zoom):
        xs = [x for x, _ in tiles_by_zoom[z]]
        ys = [y for _, y in tiles_by_zoom[z]]
        for bx in range(min(xs), max(xs) + 1, GRID):
            for by in range(min(ys), max(ys) + 1, GRID):
                blocks.append((z, bx, by))
    if len(blocks) > 255:
        raise SystemExit(f'{len(blocks)} blocks: too many for the grid layout (max 255). Use a smaller area.')
    payloads = bytearray()
    data = bytearray()
    dedupe = {}
    for z, bx, by in blocks:
        for dx in range(GRID):
            for dy in range(GRID):
                t = tiles_by_zoom[z].get((bx + dx, by + dy))
                if t is None or not any(t):
                    payloads += struct.pack('<BHI', KIND_WHITE, 0, 0)
                    continue
                if t == b'\xff' * TILE_BYTES:
                    payloads += struct.pack('<BHI', KIND_BLACK, 0, 0)
                    continue
                c = lz4_compress(t)
                key = hash(c)
                if key in dedupe and data[dedupe[key][0]:dedupe[key][0] + dedupe[key][1]] == c:
                    off, size = dedupe[key]
                else:
                    off, size = len(data), len(c)
                    data += c
                    dedupe[key] = (off, size)
                payloads += struct.pack('<BHI', KIND_LZ4, size, off)
    tile_count = len(blocks) * GRID * GRID
    with open(path, 'wb') as f:
        f.write(b'MTB1' + struct.pack('<BBBBII', 1, GRID, GRID, len(blocks), tile_count, len(data)))
        for z, bx, by in blocks:
            f.write(struct.pack('<BHH', z, bx, by))
        f.write(payloads)
        f.write(data)
    return len(blocks), tile_count, len(data)


class MapFile:
    """Reads tiles exactly as SDMapTiles.cpp does"""

    def __init__(self, path):
        self.raw = open(path, 'rb').read()
        r = self.raw
        assert r[:4] == b'MTB1', 'bad magic'
        self.layout, self.cols, self.rows, self.blocks = r[4], r[5], r[6], r[7]
        self.tile_count, self.data_size = struct.unpack_from('<II', r, 8)
        positions = self.blocks if self.layout == 1 else self.tile_count
        self.payload_off = 16 + positions * 5
        self.data_off = self.payload_off + self.tile_count * 7
        assert self.data_off + self.data_size <= len(r), 'file too short'
        assert self.layout != 1 or self.tile_count == self.cols * self.rows * self.blocks

    def find(self, z, x, y):
        r = self.raw
        per = self.cols * self.rows
        for i in range(self.blocks):
            pz, px, py = struct.unpack_from('<BHH', r, 16 + i * 5)
            if pz == z and px <= x < px + self.cols and py <= y < py + self.rows:
                return i * per + (x - px) * self.rows + (y - py)
        return -1

    def zooms(self):
        return sorted({self.raw[16 + i * 5] for i in range(self.blocks)})

    def tile(self, z, x, y):
        i = self.find(z, x, y)
        if i < 0:
            return None
        kind, size, off = struct.unpack_from('<BHI', self.raw, self.payload_off + i * 7)
        if kind == KIND_WHITE:
            return bytes(TILE_BYTES)
        if kind == KIND_BLACK:
            return b'\xff' * TILE_BYTES
        out = lz4_decompress(self.raw[self.data_off + off:self.data_off + off + size], TILE_BYTES)
        assert len(out) == TILE_BYTES, 'tile does not decompress to 8192 bytes'
        return out


def cmd_render(a):
    bbox = tuple(float(v) for v in a.bbox.split(','))
    z0, z1 = (int(v) for v in a.zooms.split('-'))
    print('loading', a.geojson, flush=True)
    feats = load(a.geojson)
    counts = defaultdict(int)
    for f in feats:
        counts[f.kind] += 1
    print('features:', dict(counts), flush=True)
    cells = index(feats)
    tiles_by_zoom = {}
    t0 = time.time()
    for z in range(z0, z1 + 1):
        labels = place_labels(feats, z)
        x0, y0, x1, y1 = tile_range(bbox, z)
        tiles_by_zoom[z] = {}
        n = 0
        for mx in range(x0, x1 + 1, 8):
            for my in range(y0, y1 + 1, 8):
                ntx, nty = min(8, x1 - mx + 1), min(8, y1 - my + 1)
                for key, img in render_area(feats, cells, labels, z, mx, my, ntx, nty).items():
                    tiles_by_zoom[z][key] = pack_tile(img)
                    n += 1
        print(f'z{z}: {n} tiles, {len(labels)} labels, {time.time() - t0:.0f}s', flush=True)
    blocks, tile_count, data = write_map(a.out, tiles_by_zoom)
    print(f'wrote {a.out}: {blocks} blocks, {tile_count} tile slots, {data} bytes of tile data, '
          f'{os.path.getsize(a.out)} bytes total', flush=True)


def cmd_preview(a):
    m = MapFile(a.map)
    k = 2 ** a.zoom
    wx, wy = lonlat_to_world(a.lon, a.lat)
    cx, cy = wx * k, wy * k
    size = a.size
    img = Image.new('L', (size, size), 200)
    tx0, ty0 = int((cx - size / 2) // TILE), int((cy - size / 2) // TILE)
    tx1, ty1 = int((cx + size / 2) // TILE), int((cy + size / 2) // TILE)
    for tx in range(tx0, tx1 + 1):
        for ty in range(ty0, ty1 + 1):
            t = m.tile(a.zoom, tx, ty)
            if t is not None:
                img.paste(unpack_tile(t), (int(tx * TILE - cx + size / 2), int(ty * TILE - cy + size / 2)))
    img = img.convert('1') if not a.keep_gray else img
    img.save(a.out, optimize=True)
    if a.b64:
        buf = io.BytesIO()
        img.save(buf, 'PNG', optimize=True)
        print(f'PREVIEW-BEGIN {os.path.basename(a.out)}')
        enc = base64.b64encode(buf.getvalue()).decode()
        for i in range(0, len(enc), 4000):
            print(enc[i:i + 4000])
        print('PREVIEW-END')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('render')
    r.add_argument('--geojson', required=True)
    r.add_argument('--bbox', required=True, help='W,S,E,N degrees')
    r.add_argument('--zooms', default='10-16')
    r.add_argument('--out', default='MapTile.bin')
    p = sub.add_parser('preview')
    p.add_argument('map')
    p.add_argument('--zoom', type=int, required=True)
    p.add_argument('--lat', type=float, required=True)
    p.add_argument('--lon', type=float, required=True)
    p.add_argument('--size', type=int, default=512)
    p.add_argument('--out', required=True)
    p.add_argument('--b64', action='store_true', help='also print the PNG as base64 (for CI logs)')
    p.add_argument('--keep-gray', action='store_true')
    a = ap.parse_args()
    {'render': cmd_render, 'preview': cmd_preview}[a.cmd](a)


if __name__ == '__main__':
    main()
