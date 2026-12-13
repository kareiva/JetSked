# Third-party components

JetSked is GPL-3.0-only (see `COPYING` and `NOTICE`). Every component below
must stay GPL-3.0-compatible (`AGENTS.md` §1 rule 3). Data sources are listed
separately: data licences do not need to be GPL-compatible, but their terms
apply.

## Libraries (planned; versions are the distro minimums from `docs/toolchain.md`)

| Component | Use | Licence (as used) | Min. version (Debian 13 / Fedora 44) |
|---|---|---|---|
| Qt 6 Core, Gui, Widgets, Network, Sql, SerialPort | Application framework | LGPL-3.0 (or GPL-2.0/3.0) | 6.8.2 / 6.11.3 |
| Qt 6 HttpServer | Built-in web server | GPL-3.0 (open-source edition) | 6.8.2 / 6.11.3 |
| Qt 6 Charts | Elevation and propagation plots | GPL-3.0 (open-source edition) | 6.8.2 / 6.11.3 |
| QtKeychain | Secret storage (libsecret) | BSD-3-Clause | 0.15.0 / 0.16.0 |
| hamlib | CAT and rotator control | LGPL-2.1-or-later (library) | 4.6.2 / 4.6.5 |
| libzip | Elevation tile zips | BSD-3-Clause | 1.11.3 / 1.11.4 |
| zstd | binCraft feeds | BSD-3-Clause (dual BSD/GPL-2.0) | 1.5.7 / 1.6.0 |
| zlib (zlib-ng compat on Fedora) | gunzip of the opt-in tar1090-db download | Zlib | 1.3.1 / 2.3.3 (zlib-ng) |
| SQLite | Databases | Public domain | 3.46.1 / 3.51.2 |
| Catch2 v3 (tests only, not shipped) | Unit tests | BSL-1.0 | 3.7.1 / 3.13.0 |

Qt HttpServer and Qt Charts are GPL-3.0 only in their open-source edition,
which is compatible with JetSked's GPL-3.0-only licence. They would block any
future move to a more permissive licence.

## Standalone package (`.github/workflows/standalone.yml`)

The standalone tarball and AppImage redistribute the Debian 13 builds of the
libraries above (Qt 6 under LGPL-3.0, hamlib under LGPL-2.1+, QtKeychain,
libzip, zstd, SQLite, zlib) as shared libraries, so they can be replaced or
relinked. Their corresponding source is the Debian 13 source packages of the
same versions. The bundling tools (linuxdeploy, linuxdeploy-plugin-qt,
linuxdeploy-plugin-appimage; MIT) are not shipped, only the AppImage runtime
that appimagetool embeds (MIT).

## Web UI assets (upstream `AirScout/AirScout/wwwroot/`), audited 2026-12-12

The upstream web UI is DL2ALF's code on top of the CoreUI free admin template.
`dist/index.html` is the only page the built-in server uses. Licences are taken
from the file headers, or from the component's upstream repository
(checked 2026-12-12) when the file has no header.

| Path | Component | Version | Licence | Ship? |
|---|---|---|---|---|
| `resources/js/airscout.*.js`, `resources/js/scoutbase.*.js` | AirScout web UI logic, © DL2ALF | — | GPL-3.0-or-later (headers); shipped under JetSked's GPL-3.0-only | Yes, after porting or renaming |
| `resources/css/airscout.css` | AirScout styles, © DL2ALF | — | GPL-3.0 (upstream project licence) | Yes |
| `resources/icons/aircrafts/`, `resources/icons/markers/` | Upstream artwork | — | No explicit licence | **No.** Replace them (artwork rule) |
| `dist/` template (`index.html`, `css/style*.css`, `js/*.js`) | CoreUI Free Bootstrap Admin Template | 4.x | MIT | Only what `index.html` uses |
| `dist/vendors/@coreui/coreui/` | CoreUI | 4.2.3 | MIT | Yes |
| `dist/vendors/@coreui/utils/` | CoreUI utils | — | MIT (github.com/coreui/coreui-utils) | Yes |
| `dist/vendors/@coreui/chartjs/` | CoreUI Chart.js plugin | 3.0.0 | MIT | Yes |
| `dist/vendors/@coreui/icons/` free set (`free.*`, `svg/free.svg`, `fonts/CoreUI-Icons-Free.*`) | CoreUI Icons Free | 2.1.0 | Icons (SVG/JS): CC-BY-4.0. Fonts: OFL-1.1. Code/CSS: MIT (github.com/coreui/coreui-icons LICENSE) | Yes; keep the embedded attribution comments |
| `dist/vendors/@coreui/icons/` brand set (`brand.*`, `fonts/CoreUI-Icons-Brand.*`) | CoreUI brand icons | 2.1.0 | CC0-1.0 (but third-party **trademarks**) | **No** |
| `dist/vendors/@coreui/icons/` flags (`flag.*`, `svg/flag/`) | CoreUI flag icons | 2.1.0 | CC0-1.0 | Only if used |
| `dist/assets/icons/brands/` (~430 files) | Brand logos | — | Trademarks | **No** |
| `dist/assets/img/avatars/` | Template sample photos | — | Unknown | **No** |
| `dist/assets/brand/`, `dist/assets/favicon/` | CoreUI logo and favicons | — | CoreUI trademark | **No.** Use JetSked artwork |
| `dist/{base,buttons,forms,icons,notifications}/`, `404.html`, `500.html`, `blank.html`, `charts.html`, `colors.html`, `docs.html`, `login.html`, `register.html`, `typography.html`, `widgets.html`, `css/examples*` | Template demo pages | — | MIT | **No** (unused) |
| `dist/vendors/chart.js/` | Chart.js | 3.9.1 | MIT | Yes |
| `dist/vendors/jquery/` | jQuery | 3.6.1 | MIT | Yes |
| `dist/vendors/leaflet/` (`leaflet*.js`, `css/`, `css/images/`) | Leaflet | 1.8.0 | BSD-2-Clause | Yes |
| `dist/vendors/leaflet/js/leaflet.rotatedMarker.js` | Leaflet.RotatedMarker (bbecquet) | — | MIT | Yes |
| `dist/vendors/leaflet/js/leaflet-tooltip-layout.js` | leaflet-tooltip-layout (ZijingPeng) | — | MIT | Yes |
| `dist/vendors/reconnecting-websocket/` | ReconnectingWebSocket (joewalnes) | — | MIT | Yes. Used only by the wtKST client. |
| `dist/vendors/simplebar/` | SimpleBar | 5.3.9 | MIT | Yes |
| `dist/vendors/tablesorter/` | tablesorter (Mottie fork) and widgets, input-select parser | 2.31.3 / 2.30.7 | MIT or GPL-2.0 (dual, "pick one") | Yes, under MIT |

Before shipping:

- Copy each MIT, BSD or CC BY notice into the installed
  `share/jetsked/wwwroot/LICENSES/`.
- Prefer Debian- or Fedora-packaged copies of jQuery, Leaflet and Chart.js
  where they exist.

Shipped in `share/jetsked/wwwroot/` (2026-12-13), versions checked against the
file headers: only the files `dist/index.html` loads (no source maps, no
demo pages, no `css/examples*`, no favicons or CoreUI logo, no brand or flag
icons, no CoreUI icon fonts or CSS: only `svg/free.svg`), Leaflet's own
images (`layers*.png`, `marker-icon*.png`, `marker-shadow.png`; the coloured
`marker-icon-*-<colour>.png` variants are not Leaflet's, are unused and are
not shipped). Upstream's aircraft and marker PNGs are replaced by JetSked SVGs
(`resources/icons/`). The vendor files are byte-identical copies; DL2ALF's
`airscout.*` files are renamed `jetsked.*` and marked as modified.
Licence texts: `share/jetsked/wwwroot/LICENSES/` (MIT, BSD-2-Clause,
CC-BY-4.0 notice, GPL-3.0). Still to check: the copyright lines of
leaflet-tooltip-layout (no year in the file) and SimpleBar (the file names
Adrien Denat and Jonathan Nicol, no year) against their repositories.

## Data

See `docs/data-sources.md` (elevation, aircraft, airports),
`docs/plane-feeds.md` and `docs/map-providers.md`. Test fixtures that carry
their own data licence:

| Path | Source | Licence |
|---|---|---|
| `tests/data/feeds/adsblol/` | adsb.lol API response | ODbL-1.0 |

Aircraft reference data (`tools/aircraftdata/`, `docs/data-sources.md` §3):

| Data | Source | Licence | Shipped? |
|---|---|---|---|
| `aircraft.db3`: airports | OurAirports | Public domain | Yes |
| `aircraft.db3`: US aircraft, type designators | FAA Releasable Aircraft Database, FAA JO 7360.1 | US Government work, public domain | Yes |
| `airlines.db3` | OpenFlights `airlines.dat` | ODbL-1.0 (contents DbCL-1.0); ship `NOTICE.txt` | Yes, as a separate ODbL database |
| tar1090-db `aircraft.csv.gz` | github.com/wiedehopf/tar1090-db (csv branch), based on the Mictronics aircraft database | **No licence stated** (repository checked 2026-12-13: no LICENSE file, no terms in the README) | **No.** Downloaded only on the user's request, on the user's machine (`jetsked::aircraft::Tar1090Db`, `jetsked-cli aircraft fetch-tar1090db`), with the attribution "tar1090-db by wiedehopf, based on the aircraft database maintained by Mictronics" |
