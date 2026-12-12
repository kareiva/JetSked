# Deviations from upstream AirScout

Every place where JetSked deliberately behaves differently from AirScout
V1.4.5.1 is listed here, with the reason and the test that pins it down
(`AGENTS.md` §8). Add an entry in the same change as the code.

Each entry has a stable number. Never reuse a number; mark withdrawn entries as such.

| # | Upstream | JetSked | Why | Test |
|---|---|---|---|---|
| D1 | Elevation data from airscout.eu in the upstream tile DB (GLOBE, SRTM3, SRTM1, ASTER3, ASTER1) | Own `.jskt` tiles from GLOBE and Copernicus GLO-90/GLO-30, hosted at qrz.lt; ASTER dropped for now | No dependency on airscout.eu; open, redistributable sources. See `docs/data-sources.md` §2 | — (Milestone 2) |
| D2 | Settings in a global `Properties.Settings.Default` (XML / Mono JSON) | Typed `jetsked::Settings` in an INI file, passed explicitly; upstream files imported once | `AGENTS.md` §5 | `tests/unit/test_settings.cpp` |
| D3 | Numbers formatted in the user's locale (decimal-comma bugs) | Always the C locale, except an opt-in CSV export | `AGENTS.md` §2 | — (each parser/formatter) |
| D4 | Web server bound to all interfaces (`+`) | Binds to `127.0.0.1` by default | Privacy, `docs/privacy.md` | — (Milestone 5) |
| D5 | `AircraftDatabase.GetNearestPlanes`, "far" branch: Squint is computed from `imin`, which can be null (crash) | Uses `i1`, the intersection the branch is actually about | Upstream bug, `AGENTS.md` §4.3 | — (Milestone 4; keep a null-case test) |
| D6 | `/settings.json` and `/planefeedsettings.json` return every setting, credentials included | Same JSON shape, every secret field blanked | `AGENTS.md` §4.5 and §5, `docs/privacy.md` | — (Milestone 5) |
| D7 | Existing `.db3` files (elevation, propagation caches) reused | Not imported: JetSked builds its own caches, one propagation DB per elevation model | Upstream caches rest on different terrain data | — |
| D8 | Built-in updaters download elevation, station, rig, map and aircraft data from airscout.eu | No airscout.eu updaters; reference data updates through RPM, `.deb` and Flatpak | `AGENTS.md` §4.6 | — |
| D9 | `PlaneInfoChecker.Check_Call` drops a plane unless its callsign prefix matches an airline in the database (hides private, military and cargo flights, and airlines missing from stale data) | Any plausible callsign passes; the airline lookup is used for display only | Relaxed for now by maintainer decision, 2026-12-12 | — (Stage 6, `PlaneInfoChecker`) |
| D10 | Users' existing map tile cache (`MapData` .db3, partly pre-seeded from airscout.eu) reused | Not imported; JetSked starts with an empty cache | Only a cache; pre-seeding conflicts with the OSM tile policy (`docs/map-providers.md`) | — |
| D11 | `LatLon.IsPrecise(loc, lat, lon)` passes the locator's character count where a pair count is expected and lacks an `Abs`, so it never returns true | Not ported (it has no callers); `maidenhead::isPrecise` ports the working `MaidenheadLocator.IsPrecise` | Dead, broken code | — |
| D12 | `MaidenheadLocator.Check` accepts S–X in the first pair (e.g. `SS00`), which `LatLonFromLoc` then rejects | `isValid` requires A–R in the first pair | Consistent validation | `tests/unit/test_maidenhead.cpp` "deviation D12" |
| D13 | `LocFromLatLon` turns latitude +90 or longitude +180 into an invalid 19th field (`SS00AA` for 90N 180E) | Clamped to the last zone (`RR99xx`), as upstream's own documentation describes | Upstream bug | `tests/unit/test_maidenhead.cpp` "deviation D13" |
| D14 | `Callsign.Cut` throws internally and returns "" for inputs such as `DL/AB`; `Callsign.Prefix` (with an inverted Russia range) and `WCCheck.cs` exist but have no callers | `cut` returns the remaining call (`DL`); `Prefix` and `WCCheck` are not ported | Upstream bug; dead code | `tests/unit/test_callsign.cpp` "deviation D14" |
| D15 | `ElevationTile.GetElevation` returns the integer value of the grid cell the point falls in (index truncated toward zero) | Bilinear interpolation between the four surrounding samples, across tile edges (`TileStore::elevationAt`) | Smoother profiles; the terrain data differs from upstream anyway (D1), so golden path tests feed upstream's exported profile instead | `tests/unit/test_elevation_tile.cpp` "bilinear sampling across tile edges" |
