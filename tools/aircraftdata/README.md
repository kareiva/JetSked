# Aircraft reference data builder

`build_aircraftdata.py` builds the aircraft reference databases that the
distribution packages ship (`docs/data-sources.md` §3). It runs on the
packager's machine and needs only the Python 3 standard library.

| Output | Tables | Sources | Licence |
|---|---|---|---|
| `aircraft.db3` | `Aircrafts`, `AircraftTypes`, `Airports` (`AircraftRegistrations` stays empty) | FAA registry, FAA type designators, OurAirports | Public domain |
| `airlines.db3` | `Airlines` | OpenFlights `airlines.dat` | ODbL 1.0 + DbCL 1.0 |
| `NOTICE.txt` | — | — | Ship it next to both files |

The schema is the one in `src/aircraft/aircraft_db.cpp`, with
`PRAGMA user_version = 1`. Change both together. JetSked looks for both files
in `$XDG_DATA_HOME/jetsked/`. It attaches `airlines.db3` read-only and keeps
it separate because it is ODbL.

## Run

```sh
# Download the sources into the cache and build (outputs are git-ignored):
tools/aircraftdata/build_aircraftdata.py --work jetsked-work/aircraftdata \
    --out jetsked-out/aircraftdata --types path/to/types.csv

# Rebuild from the cache, or from any directory of input files, offline:
tools/aircraftdata/build_aircraftdata.py --from-dir jetsked-work/aircraftdata \
    --out jetsked-out/aircraftdata

# The test inputs (fake data only):
tools/aircraftdata/build_aircraftdata.py --from-dir tools/aircraftdata/testdata \
    --out jetsked-out/aircraftdata-test --timestamp 1800000000
```

Downloads use HTTPS only and send the User-Agent
`JetSked-aircraftdata/1 (+https://github.com/kareiva/JetSked)`. Cached files
are reused until you pass `--refresh`. `LastUpdated` is `--timestamp`, or
`SOURCE_DATE_EPOCH`, or the current time.

Never write the outputs to a path that `.gitignore` does not cover. The
`jetsked-work/` and `jetsked-out/` directories and `*.db3` files are ignored.

## Inputs

| File | Source | Notes |
|---|---|---|
| `airports.csv` | <https://davidmegginson.github.io/ourairports-data/airports.csv> | Rows with an ICAO or IATA code, except `closed` ones. Elevation is converted from feet to metres. |
| `ReleasableAircraft.zip` (or `MASTER.txt` + `ACFTREF.txt`) | <https://registry.faa.gov/database/ReleasableAircraft.zip> | US aircraft only. Only the hex, N-number and type are kept; **owner names and addresses are never copied.** The FAA refuses scripted downloads (HTTP 403). If that happens, download the zip in a browser into the `--work` directory and run again. |
| `types.csv` | FAA Order JO 7360.1, Aircraft Type Designators | Never downloaded; see below. |
| `airlines.dat` | <https://raw.githubusercontent.com/jpatokal/openflights/master/data/airlines.dat> | Rows with a 3-letter ICAO designator. Active airlines win when codes clash. |

### `types.csv`

The FAA publishes JO 7360.1 only as a PDF, so the table has to be extracted
by hand, for example with `pdftotext -layout` and a review in a spreadsheet.
Save it as a UTF-8 CSV with this header:

```
Designator,Manufacturer,Model,WTC
```

An optional `IATA` column is also read. `WTC` holds the ICAO wake letter
(`L`, `M`, `H`, `J`) or the FAA weight class (`Small`, `Small+`, `Large`,
`B757`, `Heavy`, `Super`). It maps to `jetsked::PlaneCategory` (Light,
Medium, Heavy, SuperHeavy). The first row for a designator wins.

The FAA registry has no ICAO type designators. An aircraft gets a `TypeCode`
only when its `ACFTREF.txt` manufacturer and model match a `types.csv` row
(upper case, letters and digits only). Otherwise the code is left empty. The
opt-in tar1090-db download fills in worldwide types on the user's machine.

## Licences and attribution

- **OurAirports**: public domain. Attribution is appreciated:
  "Airport data: OurAirports, https://ourairports.com/".
- **FAA Releasable Aircraft Database** and **JO 7360.1**: works of the US
  Government, public domain.
- **OpenFlights airlines**: ODbL 1.0, with DbCL 1.0 for the contents.
  `airlines.db3` is a derivative database. Ship it under the ODbL with the
  `NOTICE.txt` attribution. If you change it, offer the changed database or
  the build recipe (this script) as well.
- **tar1090-db** is *not* used here. It has no stated licence, so it is
  downloaded only on the user's request, on the user's machine
  (`jetsked-cli aircraft fetch-tar1090db`), and never bundled or mirrored.
