# EEZ BB3+ Application
# Copyright (C) 2026-present, Envox d.o.o.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.

"""Makes the files of the front panel of the simulators from the 3D view of the enclosure.

    python make-front-panel.py "<eez-bb3plus-enclosure>/Enclosure/silicone frame/BB3plus enclosure 3D view.html" "<eez-bb3plus>"

<eez-bb3plus> is the repository of the hardware, with the prints of the front masks.

- src/emscripten/web/enclosure.mesh: the enclosure of the web simulator, what is seen from
  the front; enclosure-rear.mesh: the rest of it, for the rotation
- the bitmap front_panel in src/bb3/simulator/simulator.eez-project: the 2D front panel
  of the PC simulator
- modules/module-<name>/simulator/front.mesh: the module of the web simulator
- modules/module-<name>/src/simulator/front_mask.qoi: the front mask of the module on
  the 2D front panel (bb3_sim_front_t in modules/interface/bb3-module-library.h)

BIO2210 is not in the 3D view: it has only the picture of the mask, made of its print.
The web simulator puts the picture on a plain mask.

It needs numpy and Pillow. Run it again when the enclosure or a module changes.

A mesh file is deflated: the length of the header (uint32), the header (JSON, padded with
spaces to 4 bytes) and the data. The header has the pieces:

    name, kind, colour
    nv, ni        number of vertices and indices
    po, no, io    offsets in the data: positions (3 x uint16, scaled: lo + p / 65535 * size),
                  normals (2 x int16, octahedral), indices (uint16)
    lo, size      mm; X to the right, Y into the enclosure, Z up

The kinds the web page handles itself: "screen", "knob", "switch<1-4>", "led" and the
masks of the free places "blank-full" and "blank-half". A module and the blank masks are
in the place of the slot 1.
"""

import base64
import json
import os
import re
import sys
import zlib

import numpy as np
from PIL import Image

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))

# the mask of the modules in the 3D view
MASK_COLOUR = "#e3e3e3"
MASK_PRINT_COLOUR = "#3b3b3b"

# parts smaller than this are left out (mm), nobody sees them
MIN_PART_SIZE = 3.0

LED_COLOURS = ("#ff0000", "#ffff00", "#00c000")


class Piece:
    def __init__(self, name, kind, colour, positions, normals, triangles):
        self.name = name
        self.kind = kind
        self.colour = colour
        self.positions = positions  # mm
        self.normals = normals  # octahedral
        self.triangles = triangles

    def select(self, triangle_mask, kind=None):
        triangles = self.triangles[triangle_mask]
        used, index = np.unique(triangles, return_inverse=True)
        return Piece(self.name, kind or self.kind, self.colour, self.positions[used],
                     self.normals[used], index.reshape(-1, 3))


def read_view(path):
    """key -> pieces"""
    text = open(path, encoding="utf-8").read()
    meta = json.loads(re.search(r'id="mesh-meta">(.*?)</script>', text, re.S)[1])
    data = base64.b64decode(re.search(r'id="mesh-data">(.*?)</script>', text, re.S)[1])
    if meta.get("deflate"):
        data = zlib.decompress(data)
    parts = {}
    for p in meta["pieces"]:
        q = np.frombuffer(data, np.uint16, p["nv"] * 3, p["po"]).reshape(-1, 3)
        positions = np.array(p["lo"]) + q / 65535 * np.array(p["size"])
        normals = np.frombuffer(data, np.int16, p["nv"] * 2, p["no"]).reshape(-1, 2)
        triangles = np.frombuffer(data, np.uint16, p["ni"], p["io"]).reshape(-1, 3).astype(np.int64)
        parts.setdefault(p["key"], []).append(
            Piece(p["part"], p["kind"], p["colour"], positions, normals, triangles))
    return parts


def components(piece):
    """The number of the connected part of each triangle, and the boxes of the parts."""
    _, vertex = np.unique(np.round(piece.positions, 2), axis=0, return_inverse=True)
    t = vertex.reshape(-1)[piece.triangles]
    label = np.arange(t.max() + 1)
    while True:
        low = label[t].min(1)
        new = label.copy()
        for k in range(3):
            np.minimum.at(new, t[:, k], low)
        new = new[new]
        if (new == label).all():
            break
        label = new
    _, part = np.unique(label[t[:, 0]], return_inverse=True)
    n = part.max() + 1
    corners = piece.positions[piece.triangles]
    lo = np.full((n, 3), np.inf)
    hi = np.full((n, 3), -np.inf)
    np.minimum.at(lo, part, corners.min(1))
    np.maximum.at(hi, part, corners.max(1))
    return part, lo, hi


def split(piece, get_kind):
    """The pieces by the kind of the connected parts, None is left out."""
    part, lo, hi = components(piece)
    kinds = [get_kind(lo[i], hi[i]) for i in range(len(lo))]
    result = []
    for kind in sorted(set(k for k in kinds if k is not None)):
        numbers = [i for i, k in enumerate(kinds) if k == kind]
        result.append(piece.select(np.isin(part, numbers), kind.split("#")[0]))
    return result


def write_mesh(path, pieces):
    header = []
    data = b""
    for piece in pieces:
        if len(piece.triangles) == 0:
            continue
        assert len(piece.positions) <= 65536
        lo = piece.positions.min(0)
        size = np.maximum(piece.positions.max(0) - lo, 1e-6)
        p = {"name": piece.name, "kind": piece.kind, "colour": piece.colour,
             "nv": len(piece.positions), "ni": piece.triangles.size,
             "lo": [round(float(x), 4) for x in lo], "size": [round(float(x), 4) for x in size]}
        for name, array in (("po", np.round((piece.positions - lo) / size * 65535).astype("<u2")),
                            ("no", piece.normals.astype("<i2")),
                            ("io", piece.triangles.astype("<u2"))):
            p[name] = len(data)
            data += array.tobytes()
            data += bytes(-len(data) % 4)
        header.append(p)
    text = json.dumps({"pieces": header}, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    packed = zlib.compress(len(text).to_bytes(4, "little") + text + data, 9)
    open(path, "wb").write(packed)
    print("%s: %d triangles, %d KB" % (os.path.relpath(path, REPO), sum(p["ni"] for p in header) // 3, len(packed) // 1024))


def cylinder(name, kind, colour, x, z, radius, y0, y1, bevel=0.6, segments=48):
    """A turned part that stands out of the front panel: y0 is its front, y1 its back."""
    profile = [(0, y0), (radius - bevel, y0), (radius, y0 + bevel), (radius, y1)]
    positions, normals, triangles = [], [], []
    for (ra, ya), (rb, yb) in zip(profile, profile[1:]):
        d = np.array([yb - ya, rb - ra]) / np.hypot(yb - ya, rb - ra)
        base = len(positions)
        for i in range(segments + 1):
            c, s = np.cos(2 * np.pi * i / segments), np.sin(2 * np.pi * i / segments)
            n = np.array([c * d[0], -d[1], s * d[0]])
            n = n / np.abs(n).sum()
            oct_ = n[:2] if n[2] >= 0 else (1 - np.abs(n[[1, 0]])) * np.where(n[:2] >= 0, 1, -1)
            for r, y in ((ra, ya), (rb, yb)):
                positions.append((x + r * c, y, z + r * s))
                normals.append(np.round(oct_ * 32767))
        for i in range(segments):
            a = base + 2 * i
            triangles += [(a, a + 2, a + 1), (a + 1, a + 2, a + 3)]
    return Piece(name, kind, colour, np.array(positions), np.array(normals), np.array(triangles))


def make_enclosure(parts):
    pieces = []
    # what is seen from the front
    for key in ("fp", "ff"):
        pieces += parts[key]
    pieces += [piece for piece in parts["ft"] if "front" in piece.name]
    for piece in parts["kn"]:
        piece.kind = "knob"
        pieces.append(piece)

    for key, kind in (("blankF", "blank-full"), ("blankH", "blank-half")):
        for piece in parts[key]:
            piece.kind = kind
            pieces.append(piece)

    # The display board: the glass and the caps of the user switches at the left
    # edge of the front panel, the switch 1 at the top.
    for piece in parts["tft"]:
        if piece.kind == "screen":
            pieces.append(piece)
            continue

        def get_kind(lo, hi):
            size = hi - lo
            if hi[0] > 14 or lo[1] > 0 or size[0] < 9 or size[2] < 9 or size[2] > 15:
                return None
            return "switch%d" % (1 + int(round((93.5 - (lo[2] + hi[2]) / 2) / 18)))
        for cap in split(piece, get_kind):
            print("  ", cap.kind, cap.positions.min(0).round(1), cap.positions.max(0).round(1), len(cap.triangles))
            cap.colour = "#dfe1e4"
            pieces.append(cap)

    # not in the 3D view: the power button and the PE terminal in their holes
    pieces.append(cylinder("Power button", "plastic", "#9da1a6", 12.5, 7.1, 5.0, -4.0, 6.0))
    pieces.append(cylinder("PE terminal", "plastic", "#1f7a3a", 124.1, 9.1, 4.6, -8.0, 6.0))
    write_mesh(os.path.join(REPO, "src/emscripten/web/enclosure.mesh"), pieces)

    rear = [piece for key in ("bp", "tp", "rp", "fr") for piece in parts[key]]
    rear += [piece for piece in parts["ft"] if "front" not in piece.name]
    write_mesh(os.path.join(REPO, "src/emscripten/web/enclosure-rear.mesh"), rear)
    return pieces


def make_module(name, module_pieces):
    pieces = []
    for piece in module_pieces:
        if piece.colour in (MASK_COLOUR, MASK_PRINT_COLOUR) or piece.kind == "pcb":
            pieces.append(piece)
            continue

        def get_kind(lo, hi):
            size = hi - lo
            if piece.colour in LED_COLOURS and lo[1] < 0 and hi[2] > 70 and max(size[0], size[2]) < 4:
                # one piece for each LED
                return "led#%d,%d" % (round(lo[0]), round(lo[2]))
            return piece.kind if np.linalg.norm(size) >= MIN_PART_SIZE or lo[1] < 6 else None
        pieces += split(piece, get_kind)
    write_mesh(os.path.join(REPO, "modules/module-%s/simulator/front.mesh" % name), pieces)
    return pieces


################################################################################
# The pictures of the 2D front panel: what is seen straight from the front

# the pixels of the display: 800 for 108 mm
PIXELS_PER_MM = 800 / 108
SAMPLES = 4

# the masks, mm: a slot has one or two places
PLACE_WIDTH = 17.75
MASK_LEFT = 133.45
MASK_TOP = 109.0
MASK_BOTTOM = -2.5

# the window of the simulator: the frame without its outer edge; the display is at 204, 126
PANEL_SIZE = (1900, 920)
PANEL_LEFT = 18.3 - 204 / PIXELS_PER_MM
PANEL_TOP = 98.65 + 126 / PIXELS_PER_MM

HOLE_COLOUR = (14, 15, 22)
LIGHT = np.array([-0.35, -1, 0.55]) / np.linalg.norm([-0.35, -1, 0.55])


def write_qoi(path, image):
    """image: rows of RGB pixels, https://qoiformat.org"""
    h, w = image.shape[:2]
    out = bytearray(b"qoif" + w.to_bytes(4, "big") + h.to_bytes(4, "big") + bytes([3, 0]))
    index = [None] * 64
    prev, run = (0, 0, 0), 0
    for pixel in map(tuple, image.reshape(-1, 3).tolist()):
        if pixel == prev:
            run += 1
            if run == 62:
                out.append(0xC0 | (run - 1))
                run = 0
            continue
        if run:
            out.append(0xC0 | (run - 1))
            run = 0
        position = (pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + 255 * 11) % 64
        dr, dg, db = ((a - b + 128) % 256 - 128 for a, b in zip(pixel, prev))
        if index[position] == pixel:
            out.append(position)
        elif max(dr, dg, db) <= 1 and min(dr, dg, db) >= -2:
            out.append(0x40 | (dr + 2) << 4 | (dg + 2) << 2 | (db + 2))
        elif -32 <= dg <= 31 and -8 <= dr - dg <= 7 and -8 <= db - dg <= 7:
            out += bytes([0x80 | (dg + 32), (dr - dg + 8) << 4 | (db - dg + 8)])
        else:
            out += bytes([0xFE, *pixel])
        index[position] = pixel
        prev = pixel
    if run:
        out.append(0xC0 | (run - 1))
    out += bytes([0] * 7 + [1])
    open(path, "wb").write(out)


def render(pieces, left, top, width, height):
    """The picture (rows of RGB pixels) of the rectangle with the left top corner at left, top (mm)."""
    w, h = width * SAMPLES, height * SAMPLES
    scale = PIXELS_PER_MM * SAMPLES
    depth = np.full((h, w), np.inf, np.float32)
    image = np.empty((h, w, 3), np.uint8)
    image[:] = HOLE_COLOUR
    for piece in pieces:
        corners = piece.positions[piece.triangles]
        corners = corners[corners[:, :, 1].min(1) < 14]
        normal = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
        length = np.linalg.norm(normal, axis=1)
        corners, normal = corners[length > 1e-9], normal[length > 1e-9] / length[length > 1e-9][:, None]
        normal[normal[:, 1] > 0] *= -1
        colour = np.array([int(piece.colour[i:i + 2], 16) for i in (1, 3, 5)], float)
        # what is parallel to the front panel has the colour as it is
        shade = np.clip(0.45 + 0.55 * (normal @ LIGHT) / -LIGHT[1], 0.3, 1.25)
        xs = (corners[:, :, 0] - left) * scale
        ys = (top - corners[:, :, 2]) * scale
        for x, y, d, s in zip(xs, ys, corners[:, :, 1], shade):
            x0, x1 = max(int(x.min()), 0), min(int(x.max()) + 1, w)
            y0, y1 = max(int(y.min()), 0), min(int(y.max()) + 1, h)
            area = (y[1] - y[2]) * (x[0] - x[2]) + (x[2] - x[1]) * (y[0] - y[2])
            if x1 <= x0 or y1 <= y0 or abs(area) < 1e-9:
                continue
            c = np.clip(colour * s, 0, 255).astype(np.uint8)
            px = np.arange(x0, x1) + 0.5 - x[2]
            # in parts, a big triangle needs a lot of memory
            for yy in range(y0, y1, 256):
                ye = min(yy + 256, y1)
                py = (np.arange(yy, ye) + 0.5 - y[2])[:, None]
                a = ((y[1] - y[2]) * px + (x[2] - x[1]) * py) / area
                b = ((y[2] - y[0]) * px + (x[0] - x[2]) * py) / area
                z = a * d[0] + b * d[1] + (1 - a - b) * d[2]
                inside = (a >= -1e-6) & (b >= -1e-6) & (a + b <= 1 + 1e-6) & (z < depth[yy:ye, x0:x1])
                depth[yy:ye, x0:x1][inside] = z[inside]
                image[yy:ye, x0:x1][inside] = c
    image = image.reshape(height, SAMPLES, width, SAMPLES, 3).mean((1, 3))
    return np.round(image).astype(np.uint8)


def write_png(image):
    h, w = image.shape[:2]
    rows = np.concatenate([np.zeros((h, 1), np.uint8), image.reshape(h, -1)], 1)

    def chunk(name, data):
        return len(data).to_bytes(4, "big") + name + data + zlib.crc32(name + data).to_bytes(4, "big")
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", w.to_bytes(4, "big") + h.to_bytes(4, "big") + bytes([8, 2, 0, 0, 0]))
            + chunk(b"IDAT", zlib.compress(rows.tobytes(), 9)) + chunk(b"IEND", b""))


def make_mask(name, pieces, width):
    # the simulator draws the LEDs
    image = render([p for p in pieces if p.kind != "led"], MASK_LEFT, MASK_TOP,
                   round(PLACE_WIDTH * width * PIXELS_PER_MM), round((MASK_TOP - MASK_BOTTOM) * PIXELS_PER_MM))
    path = os.path.join(REPO, "modules/module-%s/src/simulator/front_mask.qoi" % name)
    write_qoi(path, image)
    print("%s: %d KB" % (os.path.relpath(path, REPO), os.path.getsize(path) // 1024))
    for p in pieces:
        if p.kind == "led":
            lo, hi = p.positions.min(0), p.positions.max(0)
            print("   LED %s: x %.2f, y %.2f, size %.2f" % (
                p.colour, (lo[0] + hi[0]) / 2 - MASK_LEFT, MASK_TOP - (lo[2] + hi[2]) / 2, hi[0] - lo[0]))
    return image


# The parts of the picture of the MIO168+ mask that every mask of one place has, pixels
# (left, top, right, bottom): the holes and the screws
MASK_PARTS = [(44, 4, 88, 44), (32, 92, 80, 140), (32, 712, 80, 760), (44, 782, 88, 824)]
# its 24-pin connector, and the distance of its first row of pins from the top
CONNECTOR = (37, 474, 97, 712)
CONNECTOR_FIRST_ROW = 16


def make_mask_from_print(name, print_path, mio_image, connector_rows):
    """The mask of a module that is not in the 3D view: its print, with the parts and the
    connectors of the MIO168+ mask. connector_rows: the first row of each connector (mm
    from the top)."""
    height, width = mio_image.shape[:2]
    ink = Image.open(print_path).convert("L")
    # the marks for the cut are in the corners
    ink = np.asarray(ink).copy()
    mark = round(ink.shape[1] * 0.22)
    for rows in (slice(0, mark), slice(-mark, None)):
        for columns in (slice(0, mark), slice(-mark, None)):
            ink[rows, columns] = 255
    ink = np.asarray(Image.fromarray(ink).resize((width, height), Image.LANCZOS), float)[:, :, None] / 255
    dark, light = (np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)], float) for c in (MASK_PRINT_COLOUR, MASK_COLOUR))
    image = np.round(dark + (light - dark) * ink).astype(np.uint8)
    for left, top, right, bottom in MASK_PARTS:
        image[top:bottom, left:right] = mio_image[top:bottom, left:right]
    left, top, right, bottom = CONNECTOR
    for row in connector_rows:
        y = round(row * PIXELS_PER_MM) - CONNECTOR_FIRST_ROW
        image[y:y + bottom - top, left:right] = mio_image[top:bottom, left:right]
    path = os.path.join(REPO, "modules/module-%s/src/simulator/front_mask.qoi" % name)
    write_qoi(path, image)
    print("%s: %d KB" % (os.path.relpath(path, REPO), os.path.getsize(path) // 1024))


def make_front_panel(pieces):
    """The bitmap front_panel of simulator.eez-project: without the modules and the knob."""
    pieces = [p for p in pieces if p.kind != "knob" and not p.kind.startswith("blank")]
    png = write_png(render(pieces, PANEL_LEFT, PANEL_TOP, *PANEL_SIZE))
    path = os.path.join(REPO, "src/bb3/simulator/simulator.eez-project")
    project = json.load(open(path, encoding="utf-8"))
    bitmap = next(b for b in project["bitmaps"] if b["name"] == "front_panel")
    bitmap["image"] = "data:image/png;base64," + base64.b64encode(png).decode()
    text = json.dumps(project, indent=2, ensure_ascii=False)
    open(path, "w", encoding="utf-8", newline="\n").write(text)
    print("%s: front_panel, PNG %d KB" % (os.path.relpath(path, REPO), len(png) // 1024))


def main():
    parts = read_view(sys.argv[1])
    make_front_panel(make_enclosure(parts))
    make_mask("dcp405plus", make_module("dcp405plus", parts["dcp"]), 2)
    mio_image = make_mask("mio168plus", make_module("mio168plus", parts["mio"]), 1)
    make_mask_from_print(
        "bio2210", os.path.join(sys.argv[2], "fabrication/silkscreens/BIO2210 module/BIO2210 front mask.png"),
        mio_image, (26.8, 66.1))


main()
