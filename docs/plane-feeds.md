# Plane feeds: terms of use and status

Checked on 2026-12-12. For each public service, the terms or docs page was
fetched once and the root got one HEAD request; no aircraft data was fetched.
Upstream polls every 60 s (`Planes_Interval=60`) and has no per-feed interval.

| Feed (upstream plugin) | Endpoint | Auth | Rate limit | Third-party use | May store / record a fixture | Attribution | Status |
|---|---|---|---|---|---|---|---|
| **adsb.lol REST** (new; replaces ADSBOne) | `https://api.adsb.lol/v2/point/{lat}/{lon}/{radius}` | Optional `x-api-key` | No key: 500/day per IP. Free key: 1,000/day. Feeder key: 7,200/day. 429 + `Retry-After` when over. | Allowed | **Yes, under ODbL 1.0** | ODbL credit to adsb.lol | Live |
| Dump1090 / Readsb / tar1090 | `localhost:8080/data/aircraft.json`, `localhost/tar1090/data/aircraft.json` | — | — | The user's own receiver | Yes | — | Documented (readsb `README-json.md`) |
| VRSWebServer | `localhost:7780/VirtualRadar/AircraftList.json` | Optional | — | The user's own receiver | Yes | — | Documented |
| RTL1090 / Beast | TCP, Beast binary or AVR raw (ports 31001/30005/47806) | — | — | The user's own receiver | Yes | — | Documented (Jetvision wiki) |
| AirScoutServer | `http://localhost:9880/planes.json` | — | — | Local upstream server | Own data | — | Format only in upstream source |
| FlexJSON | User-defined | Optional header | — | Up to the user | — | — | Generic. Upstream fakes a Firefox UA. |
| PublicBinCraft → adsb.lol re-api | `/re-api/?binCraft&zstd&box=` | Feeders only, from the station's own IP | 7,200/day | Feeders only | ODbL | ODbL | Live, not public |
| OpenSky | `https://opensky-network.org/api/states/all`; OAuth2 token at `auth.opensky-network.org/.../token` | Anonymous, or OAuth2 client-credentials (30-min token). **Basic auth is discontinued.** | Credits per day: anonymous 400, account 4,000, feeder 8,000. A bbox costs 1–4 credits. | **Non-profit research or education only** | Store only for the user's own use. **Fixture: no.** | "The OpenSky Network, https://opensky-network.org" | Live. A 60 s anonymous poll would exceed the limit. |
| airplanes.live | `https://api.airplanes.live/v2/point/...` | **API key required**; plans from $25/month | Per plan | Personal or non-commercial; **bans scrapers and bots** | **No** | — | Live, paid |
| PublicBinCraft → airplanes.live globe | `globe.airplanes.live/re-api/…` | — | — | **Banned** (automated access). Upstream fakes a Chrome UA and Referer. | No | — | **Do not ship** |
| ADSBOne | `https://api.adsb.one/v2/point/...` | — | 1 req/s | Personal non-commercial; bans downloading and transmitting the data | **No** | — | Docs archived 2026-04, API returns 403. **Likely dead.** |
| ADSBSupport | `https://airscout.hamradio4.me/planes` | Basic auth plus a password from the airscout.eu key server | — | **Only under the ADSB SUPPORT–DARC agreement, only for AirScout** | No | — | Returns 401 |
| BinCraft (hard-coded default) | `http://44.149.131.185/tar1090/...` | — | — | Unknown operator (AMPRNet/HAMNET) | Unknown | — | Times out from the internet |

## Feed policy for JetSked (decided 2026-12-12)

**Default-on candidates:**
- the user's local readsb, dump1090 or tar1090 (`aircraft.json`);
- VRS;
- Beast/AVR over TCP;
- adsb.lol REST, with ODbL attribution in the UI. Keyless, poll at most once
  every ~3 min (500 requests/day); with a user key, poll faster.

**Opt-in only:**
- **OpenSky:** OAuth2 only. Poll every ≥ 5 min with a small bbox when
  anonymous. Show the citation. No fixtures.
- **airplanes.live:** only with the user's own paid key, and no history
  storage.
- **FlexJSON:** no default URL; the disclaimer must be acknowledged.
- **Generic readsb re-api / binCraft:** only for self-hosted servers or
  adsb.lol feeders. No hard-coded third-party host.

**Dropped:**
- ADSBSupport (contract-bound to AirScout/DARC);
- ADSBOne (dead, and its terms forbid our use);
- the airplanes.live globe preset (automated access banned);
- the hard-coded `44.149.131.185` BinCraft default.

**Always:**
- **User-Agent:** feeds may identify as the HTTP library JetSked uses (for
  example `Qt/6.8`, or `curl/8.x` if libcurl is ever included). They need not
  name JetSked.
  - Set this string explicitly. Qt's default User-Agent is the bare
    `Mozilla/5.0`, which imitates a browser.
  - Never imitate a browser UA, and never send a fake Referer. Upstream did
    both.
  - Map tiles are different: see `map-providers.md`.
- Honour `429` and `Retry-After`.
- Show each feed's disclaimer or terms before first use (`AGENTS.md` §1
  rule 4).
- Test fixtures come only from the user's own receiver output or adsb.lol
  (ODbL), or are hand-made. **Never use OpenSky, ADSBOne or airplanes.live
  data.**

## Format notes

- **binCraft:** the binary layout is not formally documented; it exists only
  in readsb `net_io.c` and the tar1090 decoder. Prefer the JSON `re-api` or
  `aircraft.json`.

## Not verified

- Whether api.adsb.one was merged into airplanes.live (a third-party claim).
- The current OpenSky terms page refused scripted fetches. The clauses above
  come from a 2022 copy of the OpenSky terms (Zenodo).
- Who operates 44.149.131.185, and the terms behind airscout.hamradio4.me.

## Sources

- https://api.adsb.lol/api/openapi.json, https://www.adsb.lol/docs/privacy-license, https://www.adsb.lol/docs/feeders-only/re-api/
- https://openskynetwork.github.io/opensky-api/rest.html, https://zenodo.org/records/6325961/files/LICENSE.txt
- https://airplanes.live/terms-of-use/, https://airplanes.live/openapi.yaml, https://airplanes.live/api-plans/
- https://adsb.one/data-tou, https://github.com/ADSB-One/api
- https://github.com/wiedehopf/readsb/blob/dev/README-json.md, https://github.com/wiedehopf/readsb/blob/dev/README-api.md
- https://github.com/flightaware/dump1090/blob/master/README-json.md
- https://www.virtualradarserver.co.uk/Documentation/Formats/AircraftList.aspx
- https://wiki.jetvision.de/wiki/Mode-S_Beast:Data_Output_Formats
