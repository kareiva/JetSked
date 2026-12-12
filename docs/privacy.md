# Privacy review: station data and upstream registration

**Status: rules approved by the maintainer on 2026-12-12.** This is an
engineering review, not legal advice.

## What the data is

The station database (`ScoutBase.Stations`, table `Location`) maps an amateur
radio **callsign** to a **latitude/longitude** (to ~10 m precision when the
`Source` is the user), plus a hit counter. The `QRV` table adds per-band
**antenna height, gain and power**.

A callsign is issued to a named natural person and is publicly searchable in
licensing registries. Callsign plus precise position is therefore
**personal data under the GDPR** (Art. 4(1)): it often amounts to a home
address. A 6-character locator (~5 × 2.5 km) is coarser but still personal
data when linked to a callsign.

## What upstream AirScout does

Source: `AirScout/AirScout/MapDlg.cs:~750` and `AirScout/AirScout/OptionsDlg.cs:~984` and `~3300`,
and `ScoutBase.Stations/StationDatabaseUpdater.cs`.

1. **Automatic registration on every start, without consent.**
   `InitializeSession` sends `id` (an instance GUID), `mycall`, `mylat`,
   `mylon` and `myversion` to `http://www.airscout.eu/usr/register.php`, as a
   **plain-HTTP query string**. A device fingerprint (machine name; on Windows
   also MAC, CPU and motherboard IDs) decides when a new instance ID is made.
2. **Uploads of the user's own station.** "Update" on the My-station tab
   uploads its location and QRV data to `upload_location.php` and
   `upload_qrv.php`. The payload is encrypted with a key derived by MD5 from
   the session key, using AES with an all-zero IV, and sent over HTTP.
3. **Uploads of other people's data.** "Update" on the **DX-station** tab
   uploads the *other* operator's callsign and position in the same way.
4. **Station database download.** The data is a password-protected zip from
   airscout.eu, so other users' callsigns and positions are cached locally,
   optionally restricted to an area of interest.
5. **Instance ID shared with a third party.** The instance ID is also sent
   to some plane-feed backends (for example `ADSBSupport`).

## Findings

| # | Issue | Severity |
|---|---|---|
| F1 | Callsign and position are sent on every start with no consent and no opt-out | High |
| F2 | All transfers use plain HTTP; airscout.eu has no working HTTPS | High |
| F3 | DX uploads publish a third party's personal data without that person's knowledge | High |
| F4 | The "encryption" (MD5-derived key, zero IV) is not real protection | Medium |
| F5 | The device fingerprint and a persistent instance ID make users trackable across feeds | Medium |
| F6 | Other operators' callsigns and positions are cached and redistributed | Medium; needs a lawful basis and a clear source |

## Proposed rules for JetSked

1. **No automatic network calls carrying personal data.** JetSked never
   registers, phones home or sends a callsign or position unless the user
   explicitly starts that action.
2. **No device fingerprinting.** No machine, MAC or hardware IDs. If an
   instance ID is ever needed, it is a random UUID the user can reset, and it
   is sent only to services the user enabled.
3. **Uploads are opt-in and limited to the user's own station.**
   - Off by default.
   - Before the first upload, a dialog explains exactly what is sent and to
     whom.
   - **There is no DX upload at all.**
   - Uploads are allowed only over HTTPS. Because airscout.eu has no HTTPS
     today, **the upload feature is not implemented** until that changes and
     DL2ALF agrees.
4. **Station database.**
   - Only use sources whose provider allows redistribution.
   - The local cache stays on the user's machine. JetSked never re-uploads
     other people's entries.
   - Users can delete the cache.
   - Locations the user types in for DX stations stay local.
5. **Test fixtures and samples** never contain real callsigns paired with
   positions. Use fake calls (for example `XX0AAA` / `XX9ZZZ` style) or the
   locator only.
6. **Logs** never contain the user's position at better than 6-character
   locator precision, and never contain keys.
7. **Documentation:** the README states what data JetSked sends over the
   network, per feature.

## Decisions and open points

- Rules 1–7: approved.
- **Station database source:** the default is no shipped station database;
  users build their own. Researching **public amateur-radio station
  databases** as an optional source is a backlog item in `TODO.md`. Any such
  source must pass rule 4.
- **Upload or registration**, if DL2ALF ever provides HTTPS: not decided.
  Rule 3 applies until then, so it is not implemented.
