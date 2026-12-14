# UX.md — JetSked user-interface rules

Binding rules for every window, dialog and menu. They come from the
maintainer's feedback while testing the app. Read this before changing UI
code; when a new rule is agreed, add it here.

## Settings and dialogs

1. **An incomplete option set is switched off; it never blocks the dialog.**
   When a feature needs a value the user has not entered (the receiver URL,
   the OpenSky client ID, an API key), OK stays enabled. The dialog saves
   that feature as *off* and shows a note next to it saying what is missing.
   Example: OpenSky ticked without a client ID → saved with OpenSky off,
   and a note says "OpenSky stays off until you enter a client ID".
2. **Only malformed values block OK.** A value that is present but invalid
   (`ftp://` as a receiver URL, a web address that is not an IP address)
   keeps OK disabled, with the reason shown in red under the tabs.
3. **One switch, two places, same state.** A feature that can be switched
   from a menu and from Options (the plane feeds) shows the same state in
   both, and switching it in one updates the other.
4. **Switching on something that needs input opens the place to enter it.**
   E.g. Planes ▸ OpenSky without a client ID opens Options on the Plane
   Feeds page with OpenSky ticked.
5. **Terms before first use.** A feed with terms (adsb.lol ODbL, OpenSky
   non-profit) shows them before it first starts, wherever it was switched
   on: menu, Options or the first-run wizard. Declining leaves it off.
6. **Secrets live in the desktop keyring**, never in `jetsked.ini`, and are
   never shown in logs, errors or tooltips.

## Persistence

7. **The last entered values survive a restart.** Calls, locators and band
   in the tool bar are saved when edited, not only when the window closes.
8. **Linked fields move together.** Clearing the DX call clears the DX
   locator.
9. **Remember what the user worked with.** DX stations the user entered are
   kept in a history table (like AirScout's), restorable with one click.

## Background work and status

10. **Long work never blocks the window.** Downloads and calculations run in
    the background, with progress and a Stop button in the status bar.
11. **Interrupted work resumes.** A download that was stopped or cut short
    continues on the next start, skipping what is already on disk; the area
    around the user's station comes first.
12. **Show what is active.** The status bar lists each switched-on plane
    feed with its plane count or its error; its tooltip has the details and
    the data credits; clicking it opens the feed settings.
13. **Switching a source off removes its data at once** (e.g. a feed's
    planes), instead of letting it expire.

## Network and privacy

14. **Nothing goes online by default.** Every network source (plane feeds,
    elevation download) is something the user switched on. Map tiles are
    the exception, as the map is the main view.
15. **Be gentle with free services.** Poll intervals respect each service's
    limits (adsb.lol ≥ 3 min without a key, OpenSky ≥ 90 s) and only ask
    for the area around the user's station.

## Map

16. **Attribution is always visible**, bottom-right, drawn above every layer.
17. **Click actions:** a click on the map sets the DX locator, Shift+click
    sets mine; a click on a plane tracks it and opens its details popup
    instead. **One tracked plane, two places:** picking a plane on the map
    or in the plane list tracks it in both (the list selects its row, the
    map rings it), and the path tool bar shows its azimuth, elevation and
    distance from my station after Show path. A second click on it, Esc (on
    the map or in the list, once the details popup is closed), the Stop
    button next to the read-out or Planes ▸ Stop tracking stop it; a plane no longer reported is announced
    as lost.
18. **Planes are drawn as aircraft silhouettes pointing where they fly**
    (from their last two positions). Until a path is shown they are plain
    grey without labels (still clickable for their details); with a path
    they are coloured by altitude, labelled, and a halo marks the scatter
    potential. Every plane on the map is also in the plane list.

## Units

19. Metric first, with the aviation unit second where pilots use it:
    altitude in m (ft), speed in km/h (kt).

## Controls

20. **Every button looks like a button**: a visible frame or background in
    every state, not only on hover. Flat (auto-raise) tool buttons, plain
    clickable text and link-styled buttons are not used for actions; this
    includes buttons in the tool bar and the status bar.

## Rotator

21. **Rotor tracking points at what the user looks at.** One switch ("Rotor
    tracking", path tool bar and Planes menu, rule 3), off at every start:
    turning an antenna is never done unasked. While on, the antenna points
    at the tracked plane while one is tracked, else at the DX station of
    the shown path; when plane tracking stops it goes back to the DX
    station. A connection problem is reported once in the status bar; the
    switch turns red and its tooltip says why.

## Dialogs

22. **No description blocks in dialogs.** A dialog shows inputs, check
    boxes and radio buttons with their labels, and nothing else. What a
    field means goes in its tooltip. Text appears only to say what is
    missing or invalid (rules 1 and 2) or to warn, and only while it applies.
