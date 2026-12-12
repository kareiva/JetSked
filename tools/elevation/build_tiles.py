#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
"""Download raw elevation data and convert it to JetSked .jskt tiles.

Runs on the publishing host. Sources (anonymous HTTPS):
  globe  NOAA GLOBE 30"        https://www.ngdc.noaa.gov/mgg/topo/DATATILES/elev/
  glo90  Copernicus DEM GLO-90 https://copernicus-dem-90m.s3.amazonaws.com/
  glo30  Copernicus DEM GLO-30 https://copernicus-dem-30m.s3.amazonaws.com/

Output layout and tile format: docs/elevation-format.md.
Re-running resumes: existing valid tiles are kept, manifests are rebuilt.

Dependencies (distro packages): numpy, tifffile, zstandard
  Fedora: python3-numpy python3-tifffile python3-zstandard
  Debian: python3-numpy python3-tifffile python3-zstandard
Optional: imagecodecs (used for GeoTIFF decoding if present; a built-in
DEFLATE + predictor decoder is used otherwise).
"""

from __future__ import annotations

import argparse
import concurrent.futures as cf
import datetime as dt
import gzip
import hashlib
import json
import math
import os
import re
import struct
import sys
import time
import urllib.error
import urllib.request
import zlib
from pathlib import Path

try:
    import numpy as np
    import tifffile
    import zstandard
except ImportError as exc:  # pragma: no cover
    sys.exit(f"missing dependency: {exc.name}\n"
             "  Fedora: sudo dnf install python3-numpy python3-tifffile python3-zstandard\n"
             "  Debian: sudo apt install python3-numpy python3-tifffile python3-zstandard")

FORMAT_VERSION = 1
USER_AGENT = "JetSked-tilebuilder/1 (+https://github.com/kareiva/JetSked)"
NODATA = -32768
HEADER = struct.Struct("<4sHBBhhIIddddhhII")  # 64 bytes
assert HEADER.size == 64
ZSTD_LEVEL = 9  # level 19 is ~30x slower for ~15% smaller tiles

MODELS = {
    "globe": {"id": 1, "arcsec": 30,
              "source": "NOAA NGDC GLOBE v1.0, 30 arc-second (https://www.ngdc.noaa.gov/mgg/topo/globe.html)"},
    "glo90": {"id": 2, "arcsec": 3, "bucket": "copernicus-dem-90m", "code": "30",
              "source": "Copernicus DEM GLO-90 (AWS Open Data, s3://copernicus-dem-90m)"},
    "glo30": {"id": 3, "arcsec": 1, "bucket": "copernicus-dem-30m", "code": "10",
              "source": "Copernicus DEM GLO-30 Public (AWS Open Data, s3://copernicus-dem-30m)"},
}

GLOBE_BASE = "https://www.ngdc.noaa.gov/mgg/topo/DATATILES/elev/"
# GLOBE source tiles: letter -> (north, south, west, east, rows); 10800 columns each.
GLOBE_TILES = {}
for i, (n, s, rows) in enumerate([(90, 50, 4800), (50, 0, 6000), (0, -50, 6000), (-50, -90, 4800)]):
    for j, w in enumerate([-180, -90, 0, 90]):
        GLOBE_TILES["abcdefghijklmnop"[i * 4 + j]] = (n, s, w, w + 90, rows)
GLOBE_OCEAN = -500

NOTICE = """JetSked elevation data, format version 1
Generated {generated} by tools/elevation/build_tiles.py (GPL-3.0-only).

globe/  NOAA GLOBE, 30 arc-second.
  GLOBE Task Team and others (Hastings, D.A., Dunbar, P.K., et al.), 1999.
  The Global Land One-kilometer Base Elevation (GLOBE) Digital Elevation
  Model, Version 1.0. NOAA National Geophysical Data Center, Boulder, Colorado.
  Converted to JetSked tiles; ocean (-500) stored as 0.

glo90/  produced using Copernicus WorldDEM-90 (c) DLR e.V. 2010-2014 and
        (c) Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS
        by the European Union and ESA; all rights reserved.
glo30/  produced using Copernicus WorldDEM-30 (c) DLR e.V. 2010-2014 and
        (c) Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS
        by the European Union and ESA; all rights reserved.

  The organisations in charge of the Copernicus programme by law or by
  delegation do not incur any liability for any use of the Copernicus
  WorldDEM-30 and WorldDEM-90.
  Copernicus DEM was accessed from https://registry.opendata.aws/copernicus-dem.
  These tiles are resampled to 16-bit integer metres and re-encoded; they are
  not endorsed by the Copernicus programme. Recipients are bound by the same
  Copernicus DEM licence terms.
"""


# ---------------------------------------------------------------- utilities

def log(msg: str) -> None:
    print(f"[{dt.datetime.now(dt.timezone.utc):%H:%M:%S}] {msg}", flush=True)


def tile_name(south: int, west: int) -> str:
    return f"{'N' if south >= 0 else 'S'}{abs(south):02d}{'E' if west >= 0 else 'W'}{abs(west):03d}"


def tile_relpath(south: int, west: int) -> str:
    name = tile_name(south, west)
    return f"{name[:3]}/{name}.jskt"


def in_bbox(south: int, west: int, bbox) -> bool:
    if bbox is None:
        return True
    s, w, n, e = bbox
    return south < n and south + 1 > s and west < e and west + 1 > w


def http_get(url: str, dest: Path | None = None, retries: int = 6) -> bytes | None:
    """GET with retries. Returns bytes (dest None) or writes dest atomically. 404 -> None."""
    delay = 2.0
    for attempt in range(1, retries + 1):
        try:
            headers = {"User-Agent": USER_AGENT}
            tmp = dest.with_suffix(dest.suffix + ".part") if dest is not None else None
            have = tmp.stat().st_size if tmp is not None and tmp.exists() else 0
            if have:
                headers["Range"] = f"bytes={have}-"   # resume a partial download
            req = urllib.request.Request(url, headers=headers)
            with urllib.request.urlopen(req, timeout=120) as resp:
                if dest is None:
                    return resp.read()
                mode = "ab" if have and resp.status == 206 else "wb"
                with open(tmp, mode) as fh:
                    while chunk := resp.read(1 << 20):
                        fh.write(chunk)
                os.replace(tmp, dest)
                return b""
        except urllib.error.HTTPError as exc:
            if exc.code == 404:
                return None
            if exc.code == 416 and dest is not None:  # stale partial file: restart
                dest.with_suffix(dest.suffix + ".part").unlink(missing_ok=True)
            err = exc
        except (urllib.error.URLError, OSError, TimeoutError) as exc:
            err = exc
        if attempt == retries:
            raise RuntimeError(f"GET {url} failed after {retries} attempts: {err}")
        time.sleep(delay)
        delay = min(delay * 2, 60)
    return None


# ---------------------------------------------------------------- tile codec

def encode_tile(grid: np.ndarray, model: str, south: int, west: int,
                lat0: float, lon0: float, dlat: float, dlon: float, level: int = ZSTD_LEVEL) -> bytes:
    grid = np.ascontiguousarray(grid, dtype="<i2")
    rows, cols = grid.shape
    valid = grid[grid != NODATA]
    vmin, vmax = (int(valid.min()), int(valid.max())) if valid.size else (NODATA, NODATA)
    crc = zlib.crc32(grid.tobytes()) & 0xFFFFFFFF
    delta = grid.copy()
    delta[:, 1:] = np.diff(grid, axis=1)  # int16 wrap-around
    payload = zstandard.ZstdCompressor(level=level).compress(delta.astype("<i2").tobytes())
    header = HEADER.pack(b"JSKT", FORMAT_VERSION, MODELS[model]["id"], 1, south, west,
                         rows, cols, lat0, lon0, dlat, dlon, vmin, vmax, crc, len(payload))
    return header + payload


def decode_tile(data: bytes) -> tuple[dict, np.ndarray]:
    (magic, version, model, flags, south, west, rows, cols, lat0, lon0, dlat, dlon,
     vmin, vmax, crc, plen) = HEADER.unpack_from(data)
    if magic != b"JSKT" or version != FORMAT_VERSION:
        raise ValueError("not a JSKT v1 tile")
    if len(data) != HEADER.size + plen:
        raise ValueError("truncated tile")
    raw = zstandard.ZstdDecompressor().decompress(data[HEADER.size:], max_output_size=rows * cols * 2)
    grid = np.frombuffer(raw, dtype="<i2").reshape(rows, cols)
    if flags & 1:
        grid = np.cumsum(grid, axis=1, dtype=np.int16)
    if zlib.crc32(np.ascontiguousarray(grid, dtype="<i2").tobytes()) & 0xFFFFFFFF != crc:
        raise ValueError("CRC mismatch")
    meta = dict(model=model, south=south, west=west, rows=rows, cols=cols, lat0=lat0, lon0=lon0,
                dlat=dlat, dlon=dlon, min=vmin, max=vmax)
    return meta, grid


def write_tile(out_dir: Path, model: str, south: int, west: int, blob: bytes) -> None:
    path = out_dir / model / tile_relpath(south, west)
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".jskt.part")
    tmp.write_bytes(blob)
    os.replace(tmp, path)


def tile_ok(path: Path) -> bool:
    try:
        decode_tile(path.read_bytes())
        return True
    except Exception:
        return False


# ---------------------------------------------------------------- GeoTIFF reading

def _geokeys(page) -> dict:
    tag = page.tags.get(34735)  # GeoKeyDirectoryTag
    keys = {}
    if tag is not None:
        v = list(tag.value)
        for i in range(1, v[3] + 1):
            key, loc, _cnt, off = v[4 * i:4 * i + 4]
            if loc == 0:
                keys[key] = off
    return keys


def _unpredict(buf: np.ndarray, height: int, width: int, dtype: np.dtype, predictor: int) -> np.ndarray:
    """Undo the TIFF predictor. `dtype` carries the file's byte order."""
    nbytes = dtype.itemsize
    if predictor == 1:
        return buf.view(dtype).reshape(height, width)
    if predictor == 2:
        arr = buf.view(dtype).reshape(height, width).astype(dtype.newbyteorder("="))
        return np.cumsum(arr, axis=1, dtype=arr.dtype)
    if predictor == 3:
        # Floating point (Adobe TN3): byte-wise differencing over the row, then
        # bytes stored as planes, most significant first -> big-endian words.
        b = buf.reshape(height, width * nbytes)
        b = np.cumsum(b, axis=1, dtype=np.uint8)
        b = b.reshape(height, nbytes, width).transpose(0, 2, 1)
        return np.ascontiguousarray(b).view(np.dtype(f">f{nbytes}")).reshape(height, width)
    raise ValueError(f"unsupported TIFF predictor {predictor}")


def read_geotiff(path: Path) -> tuple[np.ndarray, float, float, float, float]:
    """Return (float grid, lat0, lon0, dlat, dlon) with lat0/lon0 = centre of pixel (0,0)."""
    with tifffile.TiffFile(path) as tif:
        page = tif.pages[0]
        scale = page.tags[33550].value          # ModelPixelScale
        tie = page.tags[33922].value            # ModelTiepoint (i, j, k, x, y, z)
        pixel_is_point = _geokeys(page).get(1025, 1) == 2   # GTRasterTypeGeoKey
        dlon, dlat = float(scale[0]), float(scale[1])
        x0 = float(tie[3]) - float(tie[0]) * dlon
        y0 = float(tie[4]) + float(tie[1]) * dlat
        lon0, lat0 = (x0, y0) if pixel_is_point else (x0 + dlon / 2, y0 - dlat / 2)
        try:
            grid = page.asarray()
        except ValueError:  # imagecodecs missing: built-in decoder
            grid = _decode_page(tif, page)
    return grid.astype(np.float64), lat0, lon0, dlat, dlon


def _decode_page(tif, page) -> np.ndarray:
    if page.compression not in (1, 8, 32946):
        raise ValueError(f"unsupported TIFF compression {page.compression}")
    dtype = np.dtype(page.dtype).newbyteorder(tif.byteorder)
    H, W = page.imagelength, page.imagewidth
    out = np.empty((H, W), dtype=dtype.newbyteorder("="))
    if page.is_tiled:
        th, tw = page.tilelength, page.tilewidth
        across = math.ceil(W / tw)
        shapes = [((i // across) * th, (i % across) * tw, th, tw) for i in range(len(page.dataoffsets))]
    else:
        rps = page.rowsperstrip or H
        shapes = [(i * rps, 0, min(rps, H - i * rps), W) for i in range(len(page.dataoffsets))]
    fh = tif.filehandle
    for (r, c, h, w), off, cnt in zip(shapes, page.dataoffsets, page.databytecounts):
        fh.seek(off)
        data = fh.read(cnt)
        if page.compression != 1:
            data = zlib.decompress(data)
        block = _unpredict(np.frombuffer(data, dtype=np.uint8).copy(), h, w, dtype, int(page.predictor))
        hh, ww = min(h, H - r), min(w, W - c)
        out[r:r + hh, c:c + ww] = block[:hh, :ww]
    return out


def to_int16(grid: np.ndarray, nodata_values=()) -> np.ndarray:
    bad = ~np.isfinite(grid)
    for v in nodata_values:
        bad |= grid == v
    out = np.rint(np.clip(np.nan_to_num(grid, nan=0.0), -32767, 32767)).astype(np.int16)
    out[bad] = NODATA
    return out


# ---------------------------------------------------------------- Copernicus

COP_RE = re.compile(r"Copernicus_DSM_COG_(\d\d)_([NS])(\d\d)_00_([EW])(\d\d\d)_00_DEM")


def copernicus_tiles(model: str, work: Path) -> list[tuple[str, int, int]]:
    bucket = MODELS[model]["bucket"]
    cache = work / f"{model}-tileList.txt"
    if not cache.exists() or time.time() - cache.stat().st_mtime > 7 * 86400:
        data = http_get(f"https://{bucket}.s3.amazonaws.com/tileList.txt")
        if not data:
            raise RuntimeError(f"cannot fetch tileList.txt for {bucket}")
        cache.write_bytes(data)
    tiles = []
    for line in cache.read_text().split():
        m = COP_RE.fullmatch(line.strip())
        if m:
            south = int(m.group(3)) * (1 if m.group(2) == "N" else -1)
            west = int(m.group(5)) * (1 if m.group(4) == "E" else -1)
            tiles.append((line.strip(), south, west))
    return tiles


def convert_copernicus(model: str, name: str, south: int, west: int,
                       out_dir: str, work_dir: str, keep_raw: bool, level: int) -> tuple[str, str]:
    out_path = Path(out_dir) / model / tile_relpath(south, west)
    if out_path.exists() and tile_ok(out_path):
        return name, "kept"
    raw = Path(work_dir) / model / f"{name}.tif"
    raw.parent.mkdir(parents=True, exist_ok=True)
    if not raw.exists():
        url = f"https://{MODELS[model]['bucket']}.s3.amazonaws.com/{name}/{name}.tif"
        if http_get(url, raw) is None:
            return name, "missing"
    grid, lat0, lon0, dlat, dlon = read_geotiff(raw)
    blob = encode_tile(to_int16(grid, nodata_values=(-32767.0, -9999.0)), model, south, west,
                       lat0, lon0, dlat, dlon, level)
    write_tile(Path(out_dir), model, south, west, blob)
    if not keep_raw:
        raw.unlink(missing_ok=True)
    return name, "built"


def build_copernicus(model: str, out_dir: Path, work: Path, bbox, workers: int, keep_raw: bool,
                     level: int) -> int:
    tiles = [t for t in copernicus_tiles(model, work) if in_bbox(t[1], t[2], bbox)]
    log(f"{model}: {len(tiles)} source tiles selected")
    failures = 0
    counts = {"built": 0, "kept": 0, "missing": 0}
    with cf.ProcessPoolExecutor(max_workers=workers) as pool:
        futs = {pool.submit(convert_copernicus, model, n, s, w, str(out_dir), str(work), keep_raw, level): n
                for n, s, w in tiles}
        for i, fut in enumerate(cf.as_completed(futs), 1):
            try:
                _, status = fut.result()
                counts[status] += 1
            except Exception as exc:
                failures += 1
                log(f"{model}: FAILED {futs[fut]}: {exc}")
            if i % 100 == 0 or i == len(futs):
                log(f"{model}: {i}/{len(futs)} done {counts} failed={failures}")
    return failures


# ---------------------------------------------------------------- GLOBE

def build_globe(out_dir: Path, work: Path, bbox, keep_raw: bool, level: int) -> int:
    failures = 0
    for letter, (north, south, west, east, rows) in GLOBE_TILES.items():
        if bbox is not None and not (south < bbox[2] and north > bbox[0] and west < bbox[3] and east > bbox[1]):
            continue
        cells = [(s, w) for s in range(south, north) for w in range(west, east) if in_bbox(s, w, bbox)]
        todo = [(s, w) for s, w in cells if not tile_ok(out_dir / "globe" / tile_relpath(s, w))]
        if not todo:
            log(f"globe: source tile {letter} up to date")
            continue
        gz = work / "globe" / f"{letter}10g.gz"
        gz.parent.mkdir(parents=True, exist_ok=True)
        try:
            if not gz.exists():
                log(f"globe: downloading {letter}10g.gz")
                if http_get(GLOBE_BASE + f"{letter}10g.gz", gz) is None:
                    raise RuntimeError("404")
            raw = gzip.decompress(gz.read_bytes())
            if len(raw) != rows * 10800 * 2:
                raise RuntimeError(f"unexpected size {len(raw)} for {letter}10g")
            src = np.frombuffer(raw, dtype="<i2").reshape(rows, 10800)
        except Exception as exc:
            failures += 1
            log(f"globe: FAILED source tile {letter}: {exc}")
            continue
        built = 0
        step = 1.0 / 120.0
        for s, w in todo:
            r0 = (north - (s + 1)) * 120
            c0 = (w - west) * 120
            cell = src[r0:r0 + 120, c0:c0 + 120]
            if np.all(cell == GLOBE_OCEAN):
                continue  # open water: no tile
            grid = np.where(cell == GLOBE_OCEAN, 0, cell).astype(np.int16)
            blob = encode_tile(grid, "globe", s, w, (s + 1) - step / 2, w + step / 2, step, step, level)
            write_tile(out_dir, "globe", s, w, blob)
            built += 1
        log(f"globe: source tile {letter}: {built} tiles built")
        if not keep_raw:
            gz.unlink(missing_ok=True)
    return failures


# ---------------------------------------------------------------- manifests

def build_manifest(model: str, out_dir: Path, generated: str) -> dict:
    tiles = {}
    total = 0
    for path in sorted((out_dir / model).glob("*/*.jskt")):
        data = path.read_bytes()
        meta, _grid = decode_tile(data)
        rel = path.relative_to(out_dir / model).as_posix()
        tiles[path.stem] = {"path": rel, "bytes": len(data),
                            "sha256": hashlib.sha256(data).hexdigest(),
                            "min": meta["min"], "max": meta["max"]}
        total += len(data)
    manifest = {"format": "jetsked-elevation", "version": FORMAT_VERSION, "model": model,
                "resolution_arcsec": MODELS[model]["arcsec"], "source": MODELS[model]["source"],
                "generated": generated, "tiles": tiles}
    tmp = out_dir / model / "manifest.json.part"
    tmp.write_text(json.dumps(manifest, indent=1, sort_keys=True))
    os.replace(tmp, out_dir / model / "manifest.json")
    log(f"{model}: manifest with {len(tiles)} tiles, {total / 1e9:.2f} GB")
    return {"model": model, "manifest": f"{model}/manifest.json", "tiles": len(tiles), "bytes": total,
            "resolution_arcsec": MODELS[model]["arcsec"], "source": MODELS[model]["source"]}


# ---------------------------------------------------------------- main

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True, type=Path,
                    help="output root; tiles go to OUT/elevation/v1/ (point it at the web root "
                         "served as https://qrz.lt/ly2en/jetsked/)")
    ap.add_argument("--work", type=Path, default=Path("./jetsked-work"), help="download cache")
    ap.add_argument("--models", default="globe,glo90,glo30", help="comma list of globe,glo90,glo30")
    ap.add_argument("--bbox", help="S,W,N,E in degrees, e.g. 53,20,57,27 (default: whole world)")
    ap.add_argument("--workers", type=int, default=4, help="parallel Copernicus conversions (default 4)")
    ap.add_argument("--keep-raw", action="store_true", help="keep downloaded source files")
    ap.add_argument("--zstd-level", type=int, default=ZSTD_LEVEL,
                    help=f"zstd level 1-22 (default {ZSTD_LEVEL}; 19 is ~30x slower, ~15%% smaller)")
    ap.add_argument("--verify", action="store_true", help="only decode and check every published tile")
    args = ap.parse_args()

    out_dir = args.out / "elevation" / f"v{FORMAT_VERSION}"
    models = [m.strip() for m in args.models.split(",") if m.strip()]
    for m in models:
        if m not in MODELS:
            ap.error(f"unknown model {m}")
    bbox = tuple(float(x) for x in args.bbox.split(",")) if args.bbox else None
    if bbox and len(bbox) != 4:
        ap.error("--bbox needs S,W,N,E")

    if args.verify:
        bad = 0
        for m in models:
            for path in (out_dir / m).glob("*/*.jskt"):
                if not tile_ok(path):
                    bad += 1
                    log(f"BAD {path}")
        log(f"verify: {bad} bad tiles")
        return 1 if bad else 0

    out_dir.mkdir(parents=True, exist_ok=True)
    args.work.mkdir(parents=True, exist_ok=True)
    generated = dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    failures = 0
    for m in models:
        log(f"=== {m} ===")
        if m == "globe":
            failures += build_globe(out_dir, args.work, bbox, args.keep_raw, args.zstd_level)
        else:
            failures += build_copernicus(m, out_dir, args.work, bbox, args.workers, args.keep_raw,
                                         args.zstd_level)

    entries = [build_manifest(m, out_dir, generated)
               for m in MODELS if (out_dir / m).is_dir()]
    index = {"format": "jetsked-elevation", "version": FORMAT_VERSION, "generated": generated,
             "models": entries, "notice": "NOTICE.txt",
             "fallback": {"glo30": "glo90"}, "missing_tile_elevation_m": 0}
    (out_dir / "index.json").write_text(json.dumps(index, indent=1))
    (out_dir / "NOTICE.txt").write_text(NOTICE.format(generated=generated))
    log(f"done: {failures} failures" + (" - re-run to retry" if failures else ""))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
