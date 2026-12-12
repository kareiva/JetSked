# JetSked elevation tile format (`.jskt`), version 1

JetSked's own elevation format. It is unrelated to AirScout's per-locator
SQLite tiles. The tiles are produced on the host by
`tools/elevation/build_tiles.py` and published at:

```
https://qrz.lt/ly2en/jetsked/elevation/v1/
```

## Layout on the server

```
elevation/v1/
├── index.json                 ← list of models, manifest paths, attribution
├── NOTICE.txt                 ← source citations and the Copernicus notices (verbatim)
├── globe/manifest.json        ← GLOBE, 30″ (~1 km), global
├── globe/N54/N54E025.jskt
├── glo90/manifest.json        ← Copernicus GLO-90, 3″ (~90 m) — fills the upstream SRTM3 slot
├── glo90/N54/N54E025.jskt
├── glo30/manifest.json        ← Copernicus GLO-30, 1″ (~30 m) — fills the upstream SRTM1 slot
└── glo30/N54/N54E025.jskt
```

**Tiles:**
- Each file covers the 1° × 1° cell whose south-west corner the name gives:
  `N54E025` is 54–55°N, 25–26°E, and `S12W077` is 12–11°S, 77–76°W.
- Latitude has two digits, longitude three.
- Files are grouped in directories by latitude band (`N54/`).

**Missing tiles:**
- **A tile missing from a manifest is open water: treat it as 0 m.**
- One exception: a tile absent from `glo30` but present in `glo90` is a
  withheld or void GLO-30 tile. Use the `glo90` tile instead.

## `manifest.json`

```json
{
  "format": "jetsked-elevation",
  "version": 1,
  "model": "glo30",
  "resolution_arcsec": 1,
  "source": "Copernicus DEM GLO-30 (AWS Open Data, s3://copernicus-dem-30m)",
  "generated": "2026-12-12T21:00:00Z",
  "tiles": {
    "N54E025": { "path": "N54/N54E025.jskt", "bytes": 4123456,
                 "sha256": "…", "min": 102, "max": 293 }
  }
}
```

A client checks `sha256` after download. When the manifest changes, the
client re-downloads only the tiles whose `sha256` changed.

## Tile file

All values are little-endian. A 64-byte header is followed by one zstd frame.

| Offset | Type | Field | Notes |
|---|---|---|---|
| 0 | `char[4]` | magic | `JSKT` |
| 4 | `u16` | version | `1` |
| 6 | `u8` | model | `1` = globe, `2` = glo90, `3` = glo30 |
| 7 | `u8` | flags | bit 0: payload is row-delta encoded (always set in v1) |
| 8 | `i16` | south | tile south edge, integer degrees |
| 10 | `i16` | west | tile west edge, integer degrees |
| 12 | `u32` | rows | number of rows |
| 16 | `u32` | cols | number of columns |
| 20 | `f64` | lat0 | latitude of the **centre** of row 0 (the northernmost row) |
| 28 | `f64` | lon0 | longitude of the **centre** of column 0 (the westernmost column) |
| 36 | `f64` | dlat | row spacing in degrees (positive; latitude decreases with row) |
| 44 | `f64` | dlon | column spacing in degrees |
| 52 | `i16` | min | minimum elevation in the tile, excluding nodata |
| 54 | `i16` | max | maximum elevation in the tile |
| 56 | `u32` | crc32 | CRC-32 (zlib) of the decoded `int16` grid, little-endian, row-major |
| 60 | `u32` | payload | length of the zstd frame in bytes |
| 64 | `u8[payload]` | data | zstd frame |

### Decoding

1. Decompress the zstd frame. It holds `rows × cols` `int16` little-endian
   values, row-major, north row first.
2. If flags bit 0 is set, undo the row delta. Within each row,
   `v[0] = d[0]` and `v[i] = v[i-1] + d[i]`, with 16-bit wrap-around
   arithmetic. Rows are independent.
3. Check the CRC-32 against the header.

Values are elevations in metres, rounded to the nearest integer:
- Copernicus values are relative to EGM2008.
- GLOBE values are relative to mean sea level.
- `-32768` means no data. Treat it like a missing tile: fall back to the next
  model, or 0.
- GLOBE's ocean flag (`-500`) is stored as `0`.

### Grid geometry

The sample at `(row, col)` sits at:

```
lat = lat0 - row * dlat
lon = lon0 + col * dlon
```

Never assume square tiles or a fixed size:
- **Copernicus** keeps its native grid. It is pixel-is-point, with the
  first sample on the tile's north edge and west edge. Longitude spacing
  widens with latitude: GLO-30 is 1″ below 50°, then 1.5″, 2″, 3″, 4″ and
  6″ towards the poles; GLO-90 widens likewise. For example, GLO-90 `N54E025`
  is 1200 × 800.
- **GLOBE** tiles are 120 × 120, pixel-is-area, with centres half a cell in
  from the edges.

Interpolate bilinearly. Near a tile edge, take the neighbouring samples from
the adjacent tile.

## Versioning

Any incompatible change gets a new path (`elevation/v2/`) and a new header
version. A v1 client must refuse any header version other than 1.
