<p align="center">
  <img src="assets/jetsked-compass-color.png" alt="JetSked logo" width="128">
</p>

# JetSked

JetSked tells you which aircraft can reflect your VHF, UHF or microwave signal
to another station, and when. Enter your locator and the other station's, pick
a band, and it draws the path on the map, works out how high a plane has to be
for both of you to see it, and scores the planes in the air right now by how
useful they are for a contact.

It is a rewrite of [AirScout](https://github.com/dl2alf/AirScout) by DL2ALF
for Linux. The maths and the network protocols come from AirScout; the code is
new.

![JetSked with a 144 MHz path from KO24 to KO26, live planes on the map and the ON4KST chat](assets/screenshot.png)

## Status

JetSked is young (version 0.1.x) but already useful on the air. It has the
map with Maidenhead locators, the path and its elevation profile, live planes
from your own receiver or online feeds, scoring, a DX history, and the
ON4KST chat, and rotor tracking through hamlib `rotctld`. Radio control
(Doppler correction over hamlib), serial GS-232 rotators and a few of
AirScout's extras (history replay, watch-list mode) are still missing. [`TODO.md`](TODO.md) has the full list.

It runs on Fedora 44 or newer and Debian 13 (trixie). Other distributions may
work with the standalone build, but we don't test them.

## Why a native rewrite?

AirScout is a Windows program written in C# with WinForms. On Linux it can
run under Mono, but WinForms on Mono is a compatibility layer that is no
longer developed, numbers can be misread in locales with a decimal comma,
and the program doesn't quite feel at home on a Linux desktop. We wanted something that
installs from a package and starts like any other program.

We chose a **native desktop application** and not a web app. JetSked has to talk
to things on your desk and your LAN. It speaks the Win-Test UDP protocol to
loggers, will drive rotators over a serial port and radios through hamlib,
reads your local ADS-B receiver, and keeps several gigabytes of elevation data
on disk. A browser can do none of that without a local server behind it, and
then you have two programs instead of one. A native program also works on a
field-day laptop with a poor connection, which is exactly where you need it.

We chose **C++ with Qt 6**, not a port to Rust (or anything else). The port
has to stay faithful to AirScout, because we check our numbers against
AirScout's own output, function by function. AirScout's classes map almost
one to one onto C++ classes, which keeps that comparison honest. Qt also
gives us, from the distribution's own packages, the widgets, charts, serial
ports, networking, SQLite and keyring access a radio program needs. The Rust
equivalents are younger and mostly not packaged by Fedora and Debian, and
being packaged there matters to us more than the language does.

## How it differs from AirScout

1. **It is native Linux software.** No Mono, .NET or Wine. It installs from an
   RPM, a `.deb` or an AppImage and stores its files where Linux expects them.
2. **It respects your privacy.** AirScout was designed around its own
   server: it registers with airscout.eu on every start, sending your call and
   position over plain HTTP, and it can upload other stations' positions. JetSked contacts nothing unless you
   switch it on, never uploads anyone's data, keeps passwords and API keys in
   the desktop keyring, and binds its web server to your own computer by
   default. The rules are in [`docs/privacy.md`](docs/privacy.md).
3. **It uses current data, and corrects known issues.** AirScout's
   elevation and aircraft downloads relied on servers that are now partly
   gone. JetSked uses
   Copernicus GLO-90 and GLO-30 terrain from its own mirror, and current plane
   feeds (your own readsb/dump1090, adsb.lol, OpenSky), with the ON4KST chat
   built in. Where AirScout's results looked incorrect or incomplete, we corrected
   them: locale-dependent number parsing, rounding, indexing, and the squint
   angle in the plane scoring among them. Every change from AirScout's behaviour (46 so far) is written
   down with its reason in
   [`docs/upstream-deviations.md`](docs/upstream-deviations.md).

## Installing

### Fedora

On Fedora 44 or newer (x86_64 or aarch64), install from the
[COPR repository](https://copr.fedorainfracloud.org/coprs/kareiva/jetsked/):

```sh
sudo dnf copr enable kareiva/jetsked
sudo dnf install jetsked
```

Updates then arrive with the rest of your system. These packages are signed
with the COPR project's own key, which dnf asks you to accept on the first
install; the release key below is for the files on GitHub.

### Release downloads

Every [release](https://github.com/kareiva/JetSked/releases) has:

- `jetsked-X.Y.Z-1.fc44.x86_64.rpm` for Fedora,
- `jetsked_X.Y.Z-1+deb13_amd64.deb` for Debian 13,
- `JetSked-X.Y.Z-x86_64.AppImage`: `chmod +x` it and run it,
- `jetsked-X.Y.Z-x86_64.tar.gz`: extract it and run `bin/jetsked` or
  `bin/jetsked-cli`.

The AppImage and the tarball bundle their libraries and need glibc 2.41 or
newer, plus the system's X11 or Wayland, fontconfig and D-Bus.

### Verifying a download

Releases are signed with this key (also in
[`RPM-GPG-KEY-jetsked`](RPM-GPG-KEY-jetsked) and attached to every release):

```
pub   ed25519/EBC04522E482D553 2026-12-13 [SC] [expires: 2029-12-12]
      Key fingerprint = 0CA3 0B4D 2A4A 4127 9B99  241C EBC0 4522 E482 D553
uid   JetSked releases <simonas@5grupe.lt>
```

```
-----BEGIN PGP PUBLIC KEY BLOCK-----

mDMEax6ocxYJKwYBBAHaRw8BAQdA3wiI2Kg0k893OYiUNs4W/Wh+rYnmoyuFGEY6
6wyisEW0JEpldFNrZWQgcmVsZWFzZXMgPHNpbW9uYXNANWdydXBlLmx0PoiZBBMW
CgBBFiEEDKMLTSpKQSebmSQc68BFIuSC1VMFAmseqHMCGwMFCQWjmoAFCwkIBwIC
IgIGFQoJCAsCBBYCAwECHgcCF4AACgkQ68BFIuSC1VPVbAEAglcZBwDWuoFqZcXP
KJPghXXFsfpCu5lCCgL1A3RJ0v4BALwID9O5Mx9Ee9BQb5lLATMTwKmq+d6mNKEB
MExp4o4D
=ZaaT
-----END PGP PUBLIC KEY BLOCK-----
```

Check the fingerprint before you trust the key. The RPM carries its own
signature:

```sh
sudo rpm --import RPM-GPG-KEY-jetsked
rpm -K jetsked-X.Y.Z-1.fc44.x86_64.rpm     # should say "digests signatures OK"
```

For the other files, check the signed checksum list:

```sh
gpg --import RPM-GPG-KEY-jetsked
gpg --verify SHA256SUMS.asc SHA256SUMS
sha256sum -c --ignore-missing SHA256SUMS
```

## Where JetSked keeps its files

| What | Where |
|---|---|
| Settings | `~/.config/jetsked/jetsked.ini` |
| Databases, elevation tiles | `~/.local/share/jetsked/` |
| Map tiles, downloads | `~/.cache/jetsked/` |
| Logs | `~/.local/state/jetsked/log/` |

The `XDG_*_HOME` variables move these. Setting `JETSKED_HOME=DIR` puts
everything under one directory instead. `jetsked-cli --paths` prints the
directories in use.

## Network use

JetSked contacts no server on its own. Map tiles load because the map is the
main view; everything else, from plane feeds to the elevation download, is
something you switch on. Every network feature and its destination is listed
in [`docs/privacy.md`](docs/privacy.md).

The ON4KST chat tab connects to `www.on4kst.org` only when you press Connect.
It sends your ON4KST call, your password and your messages **unencrypted**,
because ON4KST offers no TLS. Don't reuse a password from somewhere else.

## Contributing

Building from source, running the tests and making releases are described in
[`CONTRIBUTING.md`](CONTRIBUTING.md).

## Licence

JetSked is licensed under the **GPL-3.0-only** (see [`COPYING`](COPYING)). It
is a modified, rewritten version of AirScout © DL2ALF (see
[`NOTICE`](NOTICE)). Third-party components and data are listed in
[`THIRD_PARTY.md`](THIRD_PARTY.md).
