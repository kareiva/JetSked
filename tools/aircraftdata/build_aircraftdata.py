#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
"""Build JetSked's aircraft reference databases from open sources.

Outputs (in --out):
  aircraft.db3  Aircrafts (FAA registry), AircraftTypes (FAA type designators),
                Airports (OurAirports); the schema of src/aircraft/aircraft_db.cpp.
                Public-domain data only.
  airlines.db3  Airlines (OpenFlights), kept apart because it is ODbL.
  NOTICE.txt    Sources and licences; ship it with both files.

Sources (anonymous HTTPS, cached in --work):
  airports.csv            OurAirports, public domain
  ReleasableAircraft.zip  FAA Releasable Aircraft Database, US public domain
  airlines.dat            OpenFlights, ODbL 1.0 + DbCL 1.0
  types.csv               FAA JO 7360.1 Aircraft Type Designators, US public
                          domain. The FAA publishes them only as a PDF, so
                          this CSV is extracted by hand (see README.md); it is
                          never downloaded.

With --from-dir, all inputs are read from that directory and nothing is
downloaded. The FAA registry may be given as MASTER.txt + ACFTREF.txt instead
of the zip. Only the Python standard library is used.
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import io
import os
import re
import sqlite3
import sys
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

USER_AGENT = "JetSked-aircraftdata/1 (+https://github.com/kareiva/JetSked)"
SCHEMA_VERSION = 1  # PRAGMA user_version; must match src/aircraft/aircraft_db.cpp

SOURCES = {
    "airports.csv": "https://davidmegginson.github.io/ourairports-data/airports.csv",
    "ReleasableAircraft.zip": "https://registry.faa.gov/database/ReleasableAircraft.zip",
    "airlines.dat": "https://raw.githubusercontent.com/jpatokal/openflights/master/data/airlines.dat",
}

# The schema of src/aircraft/aircraft_db.cpp (migration 1). Keep the two in step.
SCHEMA = """
CREATE TABLE Aircrafts (Hex TEXT UNIQUE NOT NULL DEFAULT '', Call TEXT NOT NULL DEFAULT '',
  Reg TEXT NOT NULL DEFAULT '', TypeCode TEXT, LastUpdated INTEGER, PRIMARY KEY (Hex));
CREATE INDEX idx_Aircrafts_Reg ON Aircrafts (Reg);
CREATE INDEX idx_Aircrafts_Call ON Aircrafts (Call);
CREATE TABLE AircraftTypes (ICAO TEXT NOT NULL DEFAULT '', IATA TEXT NOT NULL DEFAULT '',
  Manufacturer TEXT, Model TEXT, Category INT32, LastUpdated INTEGER, PRIMARY KEY (ICAO, IATA));
CREATE INDEX idx_AircraftTypes_ICAO ON AircraftTypes (ICAO);
CREATE INDEX idx_AircraftTypes_IATA ON AircraftTypes (IATA);
CREATE TABLE Airlines (ICAO TEXT NOT NULL DEFAULT '', IATA TEXT NOT NULL DEFAULT '', Airline TEXT,
  Country TEXT, LastUpdated INTEGER, PRIMARY KEY (ICAO, IATA));
CREATE INDEX idx_Airlines_ICAO ON Airlines (ICAO);
CREATE INDEX idx_Airlines_IATA ON Airlines (IATA);
CREATE TABLE Airports (ICAO TEXT NOT NULL DEFAULT '', IATA TEXT NOT NULL DEFAULT '', Lat DOUBLE,
  Lon DOUBLE, Alt DOUBLE, Airport TEXT, Country TEXT, LastUpdated INTEGER, PRIMARY KEY (ICAO, IATA));
CREATE INDEX idx_Airports_ICAO ON Airports (ICAO);
CREATE INDEX idx_Airports_IATA ON Airports (IATA);
CREATE TABLE AircraftRegistrations (Prefix TEXT NOT NULL DEFAULT '', Country TEXT, Remarks TEXT,
  LastUpdated INTEGER, PRIMARY KEY (Prefix));
"""

# jetsked::PlaneCategory: None 0, Light 1, Medium 2, Heavy 3, SuperHeavy 4.
# ICAO wake turbulence letters and FAA weight classes.
CATEGORIES = {
    "L": 1, "LIGHT": 1, "SMALL": 1, "SMALL+": 1, "S": 1, "S+": 1,
    "M": 2, "MEDIUM": 2, "LARGE": 2, "B757": 2,
    "H": 3, "HEAVY": 3,
    "J": 4, "SUPER": 4, "SUPERHEAVY": 4,
}

FT_TO_M = 0.3048
HEX_RE = re.compile(r"^[0-9A-F]{6}$")

NOTICE = """JetSked aircraft reference data
Generated {generated} by tools/aircraftdata/build_aircraftdata.py (GPL-3.0-only).

aircraft.db3
  Airports: OurAirports (https://ourairports.com/data/), released to the
    public domain by its contributors. Elevations converted from feet to metres.
  Aircraft (US-registered only): FAA Releasable Aircraft Database
    (https://registry.faa.gov/database/ReleasableAircraft.zip), a work of the
    US Government, public domain. Owner names and addresses are not included.
  Aircraft types: FAA Order JO 7360.1, Aircraft Type Designators, a work of
    the US Government, public domain.

airlines.db3
  Airlines: OpenFlights airline database (https://openflights.org/data),
  made available under the Open Database License (ODbL) 1.0,
  https://opendatacommons.org/licenses/odbl/1-0/. Any rights in individual
  contents of the database are licensed under the Database Contents License
  (DbCL) 1.0, https://opendatacommons.org/licenses/dbcl/1-0/.
  airlines.db3 is a derivative database of OpenFlights and is itself offered
  under the ODbL 1.0; it was produced by selecting the ICAO, IATA, name and
  country columns of airlines.dat.
"""


def log(msg: str) -> None:
    print(msg, file=sys.stderr, flush=True)


def norm(s: str) -> str:
    """Upper case, letters and digits only: for matching FAA names."""
    return re.sub(r"[^0-9A-Z]", "", s.upper())


def clean(s: str | None) -> str:
    s = (s or "").strip()
    return "" if s == "\\N" else s


# --- input -------------------------------------------------------------------


def http_get(url: str, dest: Path, retries: int = 3) -> None:
    if not url.startswith("https://"):
        raise SystemExit(f"refusing a non-HTTPS URL: {url}")
    part = dest.with_name(dest.name + ".part")
    for attempt in range(1, retries + 1):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=300) as resp, open(part, "wb") as f:
                if not resp.geturl().startswith("https://"):
                    raise SystemExit(f"{url} redirected to a non-HTTPS URL")
                while chunk := resp.read(1 << 20):
                    f.write(chunk)
            part.replace(dest)
            return
        except urllib.error.HTTPError as exc:
            if exc.code in (401, 403, 404):
                part.unlink(missing_ok=True)
                raise SystemExit(
                    f"{url}: HTTP {exc.code}. Download it in a browser and save it as {dest}; "
                    "the next run uses the cached copy.") from exc
            err = exc
        except (urllib.error.URLError, TimeoutError, ConnectionError) as exc:
            err = exc
        log(f"  {url}: {err}; retry {attempt}/{retries}")
        time.sleep(5 * attempt)
    part.unlink(missing_ok=True)
    raise SystemExit(f"cannot download {url}")


def fetch_inputs(work: Path, refresh: bool) -> None:
    work.mkdir(parents=True, exist_ok=True)
    for name, url in SOURCES.items():
        dest = work / name
        if dest.exists() and not refresh:
            log(f"cached  {dest}")
            continue
        log(f"fetch   {url}")
        http_get(url, dest)


def read_text(path: Path) -> str:
    return path.read_bytes().decode("utf-8-sig", errors="replace")


def faa_files(src: Path) -> tuple[str, str] | None:
    """MASTER.txt and ACFTREF.txt contents, from the zip or loose files."""
    zpath = src / "ReleasableAircraft.zip"
    if zpath.exists():
        with zipfile.ZipFile(zpath) as z:
            names = {Path(n).name.upper(): n for n in z.namelist()}
            if "MASTER.TXT" not in names or "ACFTREF.TXT" not in names:
                raise SystemExit(f"{zpath}: MASTER.txt or ACFTREF.txt missing")
            return (z.read(names["MASTER.TXT"]).decode("utf-8-sig", errors="replace"),
                    z.read(names["ACFTREF.TXT"]).decode("utf-8-sig", errors="replace"))
    master, ref = src / "MASTER.txt", src / "ACFTREF.txt"
    if master.exists() and ref.exists():
        return read_text(master), read_text(ref)
    return None


def faa_rows(text: str):
    """DictReader over an FAA registry file with trimmed column names and values."""
    reader = csv.reader(io.StringIO(text))
    header = [h.strip().upper() for h in next(reader, [])]
    for row in reader:
        yield {h: (row[i].strip() if i < len(row) else "") for i, h in enumerate(header) if h}


# --- tables ------------------------------------------------------------------


def load_types(path: Path, stamp: int):
    """types.csv: Designator, Manufacturer, Model, WTC (and optional IATA)."""
    types: dict[str, tuple] = {}
    by_name: dict[tuple[str, str], str] = {}
    if not path.exists():
        log(f"warning: {path} not found; AircraftTypes stays empty (see README.md)")
        return types, by_name
    with open(path, newline="", encoding="utf-8-sig") as f:
        for row in csv.DictReader(f):
            row = {k.strip().lower(): clean(v) for k, v in row.items() if k}
            icao = row.get("designator", "").upper()
            if not re.fullmatch(r"[A-Z0-9]{2,4}", icao):
                continue
            man, model = row.get("manufacturer", ""), row.get("model", "")
            cat = CATEGORIES.get(row.get("wtc", "").upper().replace(" ", ""), 0)
            by_name.setdefault((norm(man), norm(model)), icao)
            # One row per designator, as upstream's lookups expect; the first wins.
            types.setdefault(icao, (icao, row.get("iata", "").upper(), man, model, cat, stamp))
    return types, by_name


def load_aircraft(src: Path, by_name: dict, stamp: int) -> list[tuple]:
    files = faa_files(src)
    if files is None:
        log("warning: no FAA registry found; Aircrafts stays empty")
        return []
    master, acftref = files
    models = {r.get("CODE", ""): (norm(r.get("MFR", "")), norm(r.get("MODEL", "")))
              for r in faa_rows(acftref)}
    out = {}
    for r in faa_rows(master):
        hexcode = r.get("MODE S CODE HEX", "").upper()
        nnum = r.get("N-NUMBER", "").upper()
        if not HEX_RE.match(hexcode) or not nnum:
            continue
        type_code = by_name.get(models.get(r.get("MFR MDL CODE", ""), ("", "")), "")
        # Only the registration and type: owner names and addresses are never copied.
        out[hexcode] = (hexcode, "", "N" + nnum, type_code, stamp)
    return list(out.values())


def load_airports(path: Path, stamp: int) -> list[tuple]:
    out = {}
    with open(path, newline="", encoding="utf-8-sig") as f:
        for r in csv.DictReader(f):
            if r.get("type", "") == "closed":
                continue
            icao = clean(r.get("icao_code")).upper()
            ident = clean(r.get("ident")).upper()
            if not icao and re.fullmatch(r"[A-Z]{4}", ident) and clean(r.get("gps_code")).upper() == ident:
                icao = ident  # older OurAirports files have no icao_code column
            iata = clean(r.get("iata_code")).upper()
            if not icao and not iata:
                continue
            try:
                lat, lon = float(r["latitude_deg"]), float(r["longitude_deg"])
            except (KeyError, ValueError):
                continue
            if not (-90 <= lat <= 90 and -180 <= lon <= 180):
                continue
            try:
                alt_m = round(float(r.get("elevation_ft") or 0) * FT_TO_M, 1)
            except ValueError:
                alt_m = 0.0
            out[(icao, iata)] = (icao, iata, lat, lon, alt_m, clean(r.get("name")),
                                 clean(r.get("iso_country")).upper(), stamp)
    return list(out.values())


def load_airlines(path: Path, stamp: int) -> list[tuple]:
    """OpenFlights airlines.dat: id, name, alias, IATA, ICAO, callsign, country, active."""
    out = {}
    with open(path, newline="", encoding="utf-8-sig") as f:
        for row in csv.reader(f):
            if len(row) < 8:
                continue
            name, iata, icao, country = clean(row[1]), clean(row[3]).upper(), clean(row[4]).upper(), clean(row[6])
            if not re.fullmatch(r"[A-Z]{3}", icao):
                continue  # callsign lookups need the ICAO designator
            if not re.fullmatch(r"[A-Z0-9]{2}", iata):
                iata = ""
            key = (icao, iata)
            # Prefer active airlines when a code is reused.
            if key not in out or clean(row[7]).upper() == "Y":
                out[key] = (icao, iata, name, country, stamp)
    return list(out.values())


# --- output ------------------------------------------------------------------


def write_db(path: Path, tables: dict[str, tuple[str, list[tuple]]]) -> None:
    tmp = path.with_name(path.name + ".tmp")
    tmp.unlink(missing_ok=True)
    con = sqlite3.connect(tmp)
    try:
        con.executescript(SCHEMA)
        for table, (cols, rows) in tables.items():
            marks = ",".join("?" * len(cols.split(",")))
            con.executemany(f"INSERT OR REPLACE INTO {table} ({cols}) VALUES ({marks})", rows)
        con.execute(f"PRAGMA user_version = {SCHEMA_VERSION}")
        con.commit()
        con.execute("VACUUM")
    finally:
        con.close()
    tmp.replace(path)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=Path("jetsked-out/aircraftdata"),
                    help="output directory (default: jetsked-out/aircraftdata)")
    ap.add_argument("--work", type=Path, default=Path("jetsked-work/aircraftdata"),
                    help="download cache (default: jetsked-work/aircraftdata)")
    ap.add_argument("--from-dir", type=Path,
                    help="read every input from this directory; download nothing")
    ap.add_argument("--types", type=Path,
                    help="type designator CSV (default: types.csv in the input directory)")
    ap.add_argument("--refresh", action="store_true", help="download again even if cached")
    ap.add_argument("--timestamp", type=int,
                    help="LastUpdated in Unix seconds (default: SOURCE_DATE_EPOCH or now)")
    args = ap.parse_args()

    stamp = args.timestamp
    if stamp is None:
        stamp = int(os.environ.get("SOURCE_DATE_EPOCH", time.time()))

    if args.from_dir:
        src = args.from_dir
    else:
        fetch_inputs(args.work, args.refresh)
        src = args.work
    types_csv = args.types or src / "types.csv"

    types, by_name = load_types(types_csv, stamp)
    aircraft = load_aircraft(src, by_name, stamp)
    airports = load_airports(src / "airports.csv", stamp)
    airlines = load_airlines(src / "airlines.dat", stamp)

    args.out.mkdir(parents=True, exist_ok=True)
    write_db(args.out / "aircraft.db3", {
        "Aircrafts": ("Hex, Call, Reg, TypeCode, LastUpdated", aircraft),
        "AircraftTypes": ("ICAO, IATA, Manufacturer, Model, Category, LastUpdated", list(types.values())),
        "Airports": ("ICAO, IATA, Lat, Lon, Alt, Airport, Country, LastUpdated", airports),
    })
    write_db(args.out / "airlines.db3", {
        "Airlines": ("ICAO, IATA, Airline, Country, LastUpdated", airlines),
    })
    generated = dt.datetime.fromtimestamp(stamp, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    (args.out / "NOTICE.txt").write_text(NOTICE.format(generated=generated), encoding="utf-8")
    log(f"aircraft.db3: {len(aircraft)} aircraft, {len(types)} types, {len(airports)} airports")
    log(f"airlines.db3: {len(airlines)} airlines")
    log(f"written to {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
