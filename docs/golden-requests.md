# Golden-value requests

Inputs for the human to run through upstream AirScout V1.4.5.1 under Mono
(`AGENTS.md` §6). A small harness calling the static `ScoutBase.Core`
functions is enough for G1–G3. Output one JSON file per set into
`tests/data/golden/`, in the shape that `tests/support/golden.h` documents:
`{"source", "function", "cases": [{"in": {...}, "out": {...}}]}`. Write
doubles with the `"R"` round-trip format and the invariant culture.

## G1 — `ScoutBase.Core/Propagation.cs` → `core_propagation.json`

- R ∈ {6371, 8494.6667, 9556.5, 10193.6} km; h ∈ {0, 10, 150, 1500} m;
  dist ∈ {0.05, 0.1, 1, 10, 50, 100, 300, 600, 900} km;
  H ∈ {0, 1000, 5000, 9000, 12200} m.
- Over that grid: `EpsilonFromHeights`, `ThetaFromHeights`,
  `SlantRangeFromHeights(h, dist, H, R)`.
- `HeightFromEpsilon(h, dist, eps, R)` and `DistanceFromEpsilon(h, H, eps, R)`
  with eps ∈ {−0.02, −0.005, 0, 0.001, 0.005, 0.01, 0.05, 0.1} rad.
- `F1Radius(q, d1, d2)`: q ∈ {0.05, 0.144, 0.432, 1.296, 10.368} GHz ×
  (d1, d2) ∈ {(0,500), (1,499), (10,490), (250,250), (0.1,0.1)} km.
- `VisibilityDistance(h1, h2, R)`: h1 ∈ {0, 10, 150}, h2 ∈ {1000, 12200}.
- `DopplerShift(f, v)`: f ∈ {144e6, 432e6, 1296e6, 10368e6} Hz,
  v ∈ {−250, −50, 0, 50, 250} m/s.

## G2 — Maidenhead → `core_maidenhead.json`

- `Check`, then `LatFromLoc`/`LonFromLoc` for all nine `PositionInRectangle`
  values and `BoundsFromLoc`, for: JO50, JN59, KO24, IO91, AA00, RR99, KO24pq,
  JO62qm, FN31pr, QF56od, GF15vc, jo50vs, KO24pq05, JO50vs48ax, RR99xx99xx,
  AA00aa00aa.
- `Check` on invalid inputs: "", J, JO5, JO50v, ZZ00, JO50yy, JO5O, JO50vs4,
  KO24pq05zz.
- `LocFromLatLon(lat, lon, small ∈ {false, true}, precision ∈ {4, 6, 8, 10},
  autolength ∈ {false, true})` for (0, 0), (54.6872, 25.2797), (52.52, 13.405),
  (−33.8688, 151.2093), (40.7128, −74.006), (−90, −180),
  (89.99999, 179.99999), (90, 180), (51.5, −0.125),
  (−0.0000001, −0.0000001).
- `GetSubGrids(KO24, <each filter>, false, false)`.

## G3 — `LatLon.cs` → `core_latlon.json`

- `Distance`, `Bearing`, `MidPoint` for: JO50 ↔ JN59 centres;
  (54.6872, 25.2797) ↔ (52.52, 13.405); (0, 0) ↔ (0, 179.9);
  (−17, 178) ↔ (−18, −178); (89, 0) ↔ (89, 180); identical points.
- `DestinationPoint` from (54.6872, 25.2797), bearings
  {0, 45, 90, 180, 270, 359.9}° × distances {0, 1, 100, 1000, 5000} km.
- `IntersectionPoint`: path (54.6872, 25.2797) → (52.52, 13.405) against planes
  at (53.5, 19) with track {0, 90, 180, 270}, at (55, 20) track 180 and at
  (51, 20) track 0; parallel tracks; identical points.

## Later

- **G4/G5 (Stage 4):** path and horizon for KO24pq ↔ JO62qm (144 MHz),
  JO50 ↔ JN59 (144, 432), IO91wm ↔ JO01 (1296), FN31pr ↔ FN42 (10368), each
  with a 10 m antenna, on SRTM3 and on GLOBE. Export the sampled elevation
  profile, eps1/eps2 min, and min_H every 1 km. Horizon for KO24pq and JO50vs
  at 144 and 432 MHz, 100 km.
- **G6 (Stage 6):** `GetNearestPlanes` on a hand-made list of 12 planes around
  the KO24pq ↔ JO62qm path (all with `Time = at`, plus 2 at `at − 60 s`),
  maxradius 0, maxdist 30, maxalt 12200, maxdelta 1000.

## G7 — Web server JSON shapes → `tests/data/web/upstream/*.json`

For comparing JetSked's built-in web server with upstream (`AirScout/Webserver.cs`,
Stage 7). Run AirScout V1.4.5.1 under Mono with the web server on port 9880,
the band set to 144M, best-case elevation off, the elevation model SRTM3,
plane feed 1 set to any feed, and two stations in the station database:
`XX1AA` at JO50VS (432M QRV: antenna 25 m) and `XX2BB` at JN59. Save each
response body verbatim (it is indented Newtonsoft.Json; keep it as is) as
`<endpoint>[-<case>].json`, and note the HTTP status and `Content-Type`:

- `/version.json`, `/bands.json`, `/bandvalues.json`,
  `/aircraftcategories.json`, `/airports.json` (first 3 entries are enough).
- `/settings.json` — **blank every password, API key and the Thunderforest
  key before committing** (JetSked never serves them, D6); the comparison is of
  key names and value types only.
- `/planefeedsettings.json` (blank secrets as above).
- `/location.json?call=XX1AA`, `?call=XX1AA&loc=ALL`,
  `?call=XX9ZZ&loc=JN59`, `?call=XX9ZZ` (upstream sends nothing: record that),
  `?call=X`, `?call=XX1AA&bestcaseelevation=maybe`.
- `/qrv.json?call=XX1AA&loc=JO50VS&band=432M`, `&band=ALL`, `&band=144M`, `&band=7M`.
- `/elevationpath.json?mycall=XX1AA&mylat=50.77&mylon=11.79&dxcall=XX2BB&dxloc=JN59`
  and `?mycall=XX1AA&myloc=JO50VS&dxcall=XX2BB&dxloc=JN59`.
- `/propagationpath.json?mycall=XX1AA&myloc=JO50VS&dxcall=XX2BB&dxloc=JN59`
  (with and without `&band=432M`; upstream ignores it, D42).
- `/nearestplanes.json?mycall=XX1AA&myloc=JO50VS&dxcall=XX2BB&dxloc=JN59&band=144M`
  while at least one plane is near the path (one element is enough).
- `/planes.json` and, with the VRS feed running, `/AircraftList.json` (one or
  two planes are enough; shorten the lists).

JetSked differs on purpose where D40–D43 say so. Known representational
differences that the comparison should ignore: Newtonsoft writes whole doubles
as `10.0` and Qt as `10`, the key order and indentation differ, and
`LastUpdated` of a computed path is the time of the request.

## G8 — Tracking values (`MapDlg.cs:bw_Track_DoWork`) → `core_track.json`

For `src/core/track.h`. A harness that calls `LatLon.Bearing`,
`LatLon.Distance`, `Propagation.SlantRangeFromHeights(h, mylat, mylon, lat,
lon, H, radius)`, `Propagation.EpsilonFromHeights` (× 180/π, as the tracking
loop does) and `Propagation.DopplerShift` is enough; no GUI needed.

- Station: (50.937067, 10.68327), h = 350 m; radius 6371 × {1.33, 1.5} km.
- Planes: (50.2, 13.0), (51.5, 10.7), (50.937067, 10.68327), (52.0, 1.3),
  (−33.9, 151.2) × H ∈ {0, 5000, 11000} m. Record MyAzimuth, MyDistance,
  MySlantRange and MyElevation for each.
- Doppler, upstream's two-cycle formula: for the first two planes at
  H = 11000 m, a second position 2 s later moved 0.46 km along track 90°
  (`LatLon.DestinationPoint`); record both slant ranges, the speed
  `(old − new) · 1000 / 2` and `DopplerShift(Bands.ToHz(B144M), speed)` and
  `…(B432M)`. JetSked's own closing speed differs on purpose (D50); the golden
  test checks `closingSpeedFromSlantRanges` and `dopplerShiftHz` with these.
