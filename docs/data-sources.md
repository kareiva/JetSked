# Data sources

Checked on 2026-12-12. This covers the status of upstream's download URLs,
the elevation sources, and the aircraft and airport reference data. Plane
feeds are in `plane-feeds.md`; map tiles are in `map-providers.md`.

## 1. Upstream download URLs

These are the URLs in `AirScout/AirScout/Properties/Settings.settings`. Each
was probed with one request, using the UA `JetSked-dev-check/0.1`.

| URL | Result | Notes |
|---|---|---|
| `http://www.airscout.eu/` and `/index.php/news` | 200 over HTTP | **No HTTPS:** connections to `https://www.airscout.eu` and `https://airscout.eu` fail. |
| `http://www.airscout.eu/downloads/ScoutBase/1/ElevationData/{GLOBE,SRTM3,SRTM1,ASTER3,ASTER1}/` | 403 on the directory | Directory listing is off, but the files are there: `.../GLOBE/JO/JO50.zip` and `.../SRTM3/JO/JO50.zip` return 200 `application/zip`. |
| `http://www.airscout.eu/downloads/ScoutBase/1/{StationData,RigData,MapData/OpenStreetMaps}/` | 403 on the directory | Listing is off; files not probed. **The station-data zips are password-protected** (see §4). |
| `http://www.airscout.eu/downloads/AirScout/1/AircraftData/`, `/downloads/AirScoutPlugins/` | 403 on the directory | Listing is off. |
| `http://www.airscout.eu/downloads/database/` | 404 | Dead. |
| `http://www.airscout.eu/usr/{register,getkey,upload_location,upload_qrv}.php` | 200 over HTTP | Alive, HTTP only. See `privacy.md`. |
| `http://www.airscout.eu/UpdateURL.txt`, `http://www.airscout.de/UpdateURL.txt` | 404 | Dead. |
| `https://dds.cr.usgs.gov/srtm/version2_1/SRTM{1,3}/...` (14 URLs) | Redirect to the USGS ERS login | **Dead for anonymous use.** |
| `https://lpdaac.usgs.gov/...` (4 URLs) | Moved to `earthdata.nasa.gov` | Info links only; the new pages refuse scripted clients (403). |
| `http://opentopo.sdsc.edu/raster?opentopoID=OTSRTM.*` | No connection | Dead. OpenTopography now needs an API key. |
| `https://www.ngdc.noaa.gov/mgg/topo/DATATILES/elev/` and `globe.html` | 200 | GLOBE is alive and anonymous. |
| `http://history.adsbexchange.com/Aircraftlist.json/` | 404 | Dead. |
| `http://www.qrz.com/db/` | 200 (redirects to HTTPS) | Web lookup link only. |
| `http://localhost:10080/` | — | Local default for the AirScout server feed; not a remote service. |

## 2. Elevation models

| Source | Resolution / coverage | Access | Licence | Runtime download / our mirror / bundle |
|---|---|---|---|---|
| **GLOBE** (NOAA NCEI) | 30″ (~1 km), global | Anonymous: `ngdc.noaa.gov/mgg/topo/DATATILES/elev/{a..p}10g` | US Gov (no licence stated; public domain by convention) | yes / yes / yes |
| **Copernicus GLO-90** | 3″, global | Anonymous: AWS `s3://copernicus-dem-90m` over HTTPS, COG, 1°×1° | Copernicus DEM licence: free; reproduce, modify and distribute allowed with notices | yes / yes / yes |
| **Copernicus GLO-30 Public** | 1″, nearly global (a few tiles withheld) | Anonymous: AWS `s3://copernicus-dem-30m` | Same | yes / yes / yes |
| SRTMGL1 / SRTMGL3 v003 | 1″ / 3″, 60N–56S | **Earthdata Login** | NASA open data | needs a user account / yes / yes |
| ASTER GDEM v3 | 1″, 83N–83S | **Earthdata Login** | Open; v3 has no redistribution requirement | needs a user account / yes / yes |
| NASADEM | 1″, 60N–56S | Earthdata Login or OpenTopography key | NASA open | needs an account / yes / yes |
| FABDEM | 1″ bare-earth | Academic download | **CC BY-NC-SA 4.0** | **Do not use**; the non-commercial term conflicts with GPL freedom 0 |

**Copernicus notices.** Article 6 of the licence requires these to be shown
verbatim, in a data-licence file and in the About dialog:

- Modified or resampled data: "produced using Copernicus WorldDEM-30 © DLR
  e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under
  COPERNICUS by the European Union and ESA; all rights reserved". GLO-90 may
  read "WorldDEM-90"; check that before shipping.
- "The organisations in charge of the Copernicus programme by law or by
  delegation do not incur any liability for any use of the Copernicus
  WorldDEM-30".
- Never imply endorsement by Copernicus. Recipients are bound by the same
  terms.

**Citations for NASA and NOAA data:**

- SRTMGL1: doi:10.5067/MEaSUREs/SRTM/SRTMGL1.003
- ASTER: doi:10.5067/ASTER/ASTGTM.003
- GLOBE: Hastings, Dunbar et al., 1999, NOAA NGDC

### Slot mapping (decided 2026-12-12)

The table keeps upstream's five-slot model names, so that existing `.db3`
caches stay compatible.

| Upstream slot | Proposed source |
|---|---|
| GLOBE | NOAA GLOBE (anonymous; small enough to mirror) |
| SRTM3 | Copernicus GLO-90 (anonymous) |
| SRTM1 | Copernicus GLO-30 Public, filling withheld tiles from GLO-90 |
| ASTER3 / ASTER1 | **Dropped for now.** It may come back later as an optional model, served from our own preprocessed mirror; fetching it needs an Earthdata account. |

**JetSked hosts its own preprocessed copies** of the GLOBE and Copernicus
tiles at `https://qrz.lt/ly2en/elevation/v1/`, in JetSked's own
`.jskt` format (`docs/elevation-format.md`). They are built on the host by
`tools/elevation/build_tiles.py`. The mirror carries the Copernicus notices
above in `NOTICE.txt`. **airscout.eu elevation data is not used.**

### Not verified

- The LP DAAC and Earthdata pages refused scripted fetches. Their licence
  wording comes from search excerpts.
- The GLOBE raw format: as recalled, headerless signed 16-bit little-endian,
  with −500 meaning no data. Confirm it from the NOAA docs before writing the
  importer.
- The current list of withheld GLO-30 tiles.

## 3. Aircraft and airport reference data

| Need | Source | Licence | Runtime / our mirror / bundle |
|---|---|---|---|
| Airports (ICAO, IATA, name, position, elevation, country) | **OurAirports** `davidmegginson.github.io/ourairports-data/airports.csv`, updated nightly | **Public domain** | yes / yes / yes |
| Airlines (ICAO, IATA, name, country) | **OpenFlights** `airlines.dat` (stale: 2012 snapshot, sporadic updates) | **ODbL + DbCL**; some rows may be GFDL | yes / yes, share-alike / yes, share-alike |
| Hex → registration and type (redistributable base) | **FAA Releasable Aircraft** `registry.faa.gov/database/ReleasableAircraft.zip` | US Gov, public domain. **US aircraft only.** Blocks scripted UAs (403). | yes / yes / yes |
| Hex → registration and type (worldwide) | tar1090-db (wiedehopf/Mictronics) or ADS-B Exchange `basic-ac-db` | tar1090-db: **no licence stated**. ADSBx: **no redistribution without consent.** | Runtime fetch on the user's machine only, opt-in / **no** / **no** |
| Hex → registration and type | OpenSky aircraft DB | General OpenSky data licence: research, non-profit; **no redistribution** | risky / no / no |
| Type → manufacturer, model, wake category | **FAA JO 7360.1K** Aircraft Type Designators (PDF) | US Gov, public domain | yes / yes / yes; needs PDF extraction |
| Type → category (alternative) | ICAO Doc 8643 | © ICAO; bulk access needs an API key | no / no / no |
| Callsign prefix → country | ITU Radio Regulations Appendix 42, transcribed by us into a project-owned file | Facts; the ITU page itself is © ITU | ours / yes / yes |
| ICAO hex block → country | ICAO Annex 10 Vol III address blocks, transcribed by us | Facts | ours / yes / yes |

### Plan (decided 2026-12-12)

1. Bundle and mirror only public-domain or ODbL data: OurAirports, FAA
   registry, FAA type designators, OpenFlights airlines (kept as a separate
   ODbL database with attribution), and our own ITU and ICAO transcriptions.
2. Worldwide hex → registration comes from an **opt-in, client-side**
   download of tar1090-db into the user's data directory, with attribution. Don't mirror
   or bundle it unless its maintainers grant permission.
3. OpenSky and ADSBx data are not redistributed.

### Not verified

- OpenSky's aircraft-database-specific terms (the site refused scripted
  fetches).
- Whether the FAA JO 7360.1K tables include a wake or weight class column.
- tar1090-db and Mictronics licensing: no licence was found anywhere.
  Re-checked 2026-12-13: the tar1090-db repository still has no LICENSE file
  and no terms in its README. The client-side download
  (`src/aircraft/tar1090_db.cpp`) fetches
  `https://raw.githubusercontent.com/wiedehopf/tar1090-db/csv/aircraft.csv.gz`
  into `$XDG_DATA_HOME/jetsked/tar1090-db/` with an `ATTRIBUTION.txt`, and
  imports hex, registration and type into the user's `aircraft.db3`.
  The file format, taken from readsb's parser: gzip, one aircraft per line,
  `icao;registration;typecode;dbflags;description;year;owner/operator`, no
  header. Owner/operator is never stored.

## 4. Upstream server access control (relevant to the human ask)

Upstream gates some data behind its own registration:

- At start-up, `MapDlg.InitializeSession` calls `usr/register.php` and gets a
  session key.
- `usr/getkey.php` then returns per-purpose passwords (`key=zip` for the
  station-data zips, `key=adsbsupport` for that feed). These are decrypted
  with the session key.
- **The station-data zips are password-protected.**

JetSked must not reproduce this handshake to get at protected data without
DL2ALF's explicit permission. The elevation tile zips were reachable without
it.
