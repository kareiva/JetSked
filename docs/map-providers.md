# Map tile providers

Usage policies checked on 2026-12-12. Sources are listed at the end.

## Summary

| Provider | Default without a key? | Key | Caching | Prefetch / bulk / offline | User-Agent | Attribution |
|---|---|---|---|---|---|---|
| **OSM Standard** `https://tile.openstreetmap.org/{z}/{x}/{y}.png` | **Yes**, if the client follows the policy | No | Honour `Cache-Control`/`Expires`/`ETag`. If those can't be read, keep each tile ≥ 7 days. Revalidate with `If-None-Match`/`If-Modified-Since`. | **Prohibited.** Only the viewed area plus a small look-ahead may be fetched. No pre-seeding, no tile archives, no offline use. | A unique, stable app UA with a contact. Default library UAs get blocked. | "© OpenStreetMap contributors", linked to openstreetmap.org/copyright, always visible |
| **OpenTopoMap** `https://{a,b,c}.tile.opentopomap.org/{z}/{x}/{y}.png` | Yes; apps are allowed and the operators ask to be told | No | No stated rule | Allowed if it doesn't overload the server. No mass downloads. No published limit and no uptime guarantee. | Same UA as for OSM | "Map data: © OpenStreetMap contributors, SRTM \| Map style: © OpenTopoMap (CC-BY-SA)" |
| **Thunderforest** | Only with the user's own key | Yes | Device cache allowed; caching proxies and redistribution are not | No bulk download or pre-caching without a paid plan | Honest UA/Referer | "Maps © www.thunderforest.com, Data © www.osm.org/copyright" |
| **CARTO** | Only with the user's own key | Yes, now required | ≤ 30 days on the device | Prohibited | — | OSM + CARTO, per carto.com/attributions |
| **Stadia (incl. Stamen)** | Only with the user's own key | Yes, for non-browser use | Not checked | Not checked | — | Not checked. The free plan is non-commercial. |
| **Esri imagery/topo** | No | ArcGIS key | Esri's terms | Esri's terms | — | "Source: Esri, Maxar, Earthstar Geographics, and the GIS User Community". `World_Topo_Map` is being sunset. |
| **OpenFreeMap** | Yes | No | Limited offline use allowed | Self-hosting planet files is offered | Unique UA | "OpenFreeMap © OpenMapTiles Data from OpenStreetMap". **Vector tiles only.** |

## Policy for JetSked (decided 2026-12-12)

1. **Default:** OSM Standard over HTTPS. **Second built-in choice:**
   OpenTopoMap, which suits terrain work.
2. **User-Agent:** `JetSked/<version> (+https://github.com/kareiva/JetSked)`.
   It is fixed; never spoof a browser. This is **required** for tiles: the OSM
   policy demands a unique app UA and blocks generic library UAs. That is why
   tiles differ from plane feeds, which may use the library UA.
3. **Tile cache:** store `Expires` and `ETag` for every tile and revalidate
   with conditional requests. Use a 7-day minimum when no headers are
   available.
4. **Fetching:** only the visible viewport plus a small look-ahead. No
   background area prefetch and no "download region" feature for OSM or
   OpenTopoMap.
5. **Attribution:** always visible, bottom-right, and never hidden by a
   setting.
6. **Key-based providers:** Thunderforest, Stadia, CARTO and Esri are optional.
   Each needs the user's own key, stored in the keyring (`AGENTS.md` §5). **No
   project-wide key is ever shipped.**
7. **No pre-seeded tile cache.** Upstream's
   `airscout.eu/downloads/ScoutBase/1/MapData/OpenStreetMaps/` cache does not
   fit the current OSM tile usage policy, so drop it. For offline use, the user can point
   JetSked at their own tile server, or a vector or offline mode can be added
   later.
8. **Configurable URL template:** the OSM policy recommends it, and it also
   covers self-hosted servers.

## Not verified

- OpenTopoMap's numeric rate limits; none are published.
- Stadia's attribution string and caching rules.
- Esri's 2026 free tier, and whether `World_Topo_Map` is already retired.

## Sources

- https://operations.osmfoundation.org/policies/tiles/
- https://opentopomap.org/about
- https://www.thunderforest.com/terms/ and https://www.thunderforest.com/pricing/
- https://carto.com/legal/basemap-terms/ and https://github.com/CartoDB/basemap-styles
- https://docs.stadiamaps.com/authentication/ and https://stadiamaps.com/pricing
- https://openfreemap.org/
- https://www.esri.com/arcgis-blog/products/arcgis-living-atlas/announcements/sunsetting-legacy-basemaps
