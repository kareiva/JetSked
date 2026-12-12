# Elevation tile builder

`build_tiles.py` downloads raw elevation data and converts it to JetSked
`.jskt` tiles (`docs/elevation-format.md`). Run it on any workstation with
enough disk and bandwidth, then upload the output's `elevation/` directory to
`https://qrz.lt/ly2en/jetsked/`, roughly once a year. Upload the tiles before
`manifest.json` and `index.json`.

| Model | Source (anonymous HTTPS) | Fills upstream slot |
|---|---|---|
| `globe` | NOAA GLOBE 30″, 16 source tiles | GLOBE |
| `glo90` | Copernicus DEM GLO-90, AWS `copernicus-dem-90m` (~26,500 tiles) | SRTM3 |
| `glo30` | Copernicus DEM GLO-30, AWS `copernicus-dem-30m` | SRTM1 |

## Install

```sh
# Fedora
sudo dnf install python3-numpy python3-tifffile python3-zstandard
# Debian
sudo apt install python3-numpy python3-tifffile python3-zstandard
```

`imagecodecs` is optional. Without it, a built-in DEFLATE and
floating-point-predictor decoder reads the Copernicus GeoTIFFs.

## Run

```sh
# Small test area (Lithuania), all models:
./build_tiles.py --out /srv/www/qrz.lt/ly2en/jetsked --work /srv/jetsked-work \
                 --bbox 53,20,57,27

# The whole world, one model at a time (each run resumes where it stopped):
./build_tiles.py --out /srv/www/qrz.lt/ly2en/jetsked --work /srv/jetsked-work --models glo90 --workers 8
./build_tiles.py --out /srv/www/qrz.lt/ly2en/jetsked --work /srv/jetsked-work --models glo30 --workers 8
./build_tiles.py --out /srv/www/qrz.lt/ly2en/jetsked --work /srv/jetsked-work --models globe

# Check every published tile:
./build_tiles.py --out /srv/www/qrz.lt/ly2en/jetsked --verify
```

**Behaviour:**
- **Re-runs are safe.** Valid tiles are kept, partial downloads resume, and
  every manifest is rebuilt from the tiles on disk.
- **Disk use is low.** Raw source files are deleted after conversion unless
  you pass `--keep-raw`. Only the output and one in-flight source file per
  worker stay on disk.
- **Output:** `elevation/v1/{index.json,NOTICE.txt,<model>/manifest.json,<model>/<band>/<tile>.jskt}`.
- **Serving:** the web server needs no special configuration: static files
  over HTTPS. Serve `.jskt` as `application/octet-stream`.

## Measured speed (2026-12-12, one test tile N54E025 near Vilnius)

| Step | Measured |
|---|---|
| AWS Copernicus download (test machine, home connection) | ~0.7 MB/s. GLO-30 tile 30.5 MB in 44 s; GLO-90 tile 3.7 MB |
| NOAA GLOBE download | **~18 KB/s** (NOAA throttles). One 25 MB source tile takes ~23 min; all 16 tiles (322 MB) take ~5 h |
| GeoTIFF decode | GLO-30 0.7 s, GLO-90 0.2 s |
| `.jskt` encode, zstd level 9 (the default) | GLO-30 ~1 s, GLO-90 < 0.2 s |
| `.jskt` encode, zstd level 19 | GLO-30 **34 s**, for a ~15% smaller file. That's why 9 is the default |
| Output size | GLO-30 4.4 MB (source 30.5 MB); GLO-90 0.6 MB (source 3.7 MB) |

## Rough full-world estimate (± 50%)

| Model | Output | Download | Processing (4 workers) |
|---|---|---|---|
| glo90 | ~15–25 GB | ~70–100 GB | ~1 h |
| glo30 | ~100–150 GB | several hundred GB | ~3–5 h |
| globe | < 1 GB | 322 MB | minutes (the download itself takes ~5 h) |

**Bandwidth dominates the total time.** At 0.7 MB/s, GLO-30 would take
1–2 weeks to download; on a host with ~50 MB/s it takes a few hours. Run
`glo90` first: it is small and covers the whole world, and the client falls
back to it wherever `glo30` is missing.
