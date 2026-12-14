# Publishing JetSked on Fedora COPR

How to publish the JetSked RPM through [Fedora COPR](https://copr.fedorainfracloud.org/)
as the project **`kareiva/jetsked`**, and the release steps for each version.

Checked on 2026-12-13 against the repository (`packaging/rpm/jetsked.spec`,
`.github/workflows/release.yml`, `cmake/`), the Fedora package indexes and the
COPR documentation. Items marked **(unverified)** could not be confirmed and
must be checked on the first real build.

COPR only covers the Fedora side. Debian 13 keeps its `.deb` from the GitHub
release. EPEL/CentOS chroots are **not** used: the supported distributions are
Fedora 44+ and Debian 13 only (`AGENTS.md`).

**Who does what.** Everything that touches accounts, tokens, git tags, pushes
or GitHub secrets is **human-only** and is marked **[human]** below. Agents may
only prepare files in the working tree and run local read-only checks.

---

## 1. Current state and blockers

### 1.1 How the version gets into the RPM today

Since `bdb1502 build: version based on git tags` and `1879c0b build: change
JETSKED_VERSION_FULL`, no file holds the version:

- `cmake/JetSkedResolveVersion.cmake` takes `-DJETSKED_VERSION=X.Y.Z[-<id>]`,
  else `git describe --tags --abbrev=0 --match 'v[0-9]*'`, else `0.0.0`.
- `packaging/rpm/jetsked.spec` has
  `%{!?jetsked_version:%global jetsked_version 0.0.0}` and
  `Version: %{jetsked_version}`. A pre-release adds `%{prerelease}`, giving
  `Release: 0.1.<id>`.
- `.github/workflows/release.yml` parses the `vX.Y.Z[-<id>]` tag, tars the
  checkout as `JetSked-X.Y.Z.tar.gz`, and runs
  `rpmbuild -ba --define "jetsked_version X.Y.Z" [--define "prerelease <id>"]`.

**Blocker: the SRPM cannot be rebuilt.** `rpmbuild -bs` stores the spec file
verbatim; `--define` options are not stored in it. Checked locally:

```
$ rpmbuild -bs --define "jetsked_version 0.1.0" packaging/rpm/jetsked.spec
Wrote: .../jetsked-0.1.0-1.fc45.src.rpm
# then, on the spec inside that SRPM:
$ rpmspec -q --srpm --qf '%{version} %{source}\n' jetsked.spec
0.0.0 JetSked-0.0.0.tar.gz
```

COPR (and anyone running `rpmbuild --rebuild` on the `.src.rpm` attached to a
GitHub release) re-parses that spec, gets version `0.0.0`, looks for
`JetSked-0.0.0.tar.gz`, which is not in the SRPM, and fails. Whatever build
method is used, **the SRPM must carry the version inside its spec**
(proposal P1 in §7).

Two smaller version issues:

- For a pre-release tag `v0.2.0-rc1`, `Source0` points at
  `.../archive/v0.2.0/JetSked-0.2.0.tar.gz`, a tag that does not exist.
  It works today only because the tarball is made locally. Harmless for COPR
  if the tarball is also made locally (§3), but `spectool -g` would fail.
- `Release` is always `1` for a final tag. Rebuilding the same version in COPR
  after a spec-only fix needs a higher Release, so the spec needs an override
  (proposal P3).

### 1.2 Build-time downloads

COPR RPM builds run in mock **without network by default**.

Searched `CMakeLists.txt`, `cmake/*.cmake`, `src/`, `tests/` and `tools/` for
`FetchContent`, `ExternalProject` and `file(DOWNLOAD`: **none found.** Every
dependency comes from `find_package`/`pkg_check_modules`
(`cmake/JetSkedDependencies.cmake`), so no vendoring (`Source1:`) is needed and
**project networking should stay off**.

Things to watch on the first build:

- The tests use a local mock HTTP server (`tests/support/mock_http_server.h`)
  on loopback. The mock chroot keeps `lo` with networking off, so this should
  work **(unverified until the first COPR build)**.
- `cli.server.badfeed` passes `https://example.invalid/`; the test expects
  "unsupported feed", so the URL is rejected before any connection.
- `AirScout/` is a submodule. GitHub archives and `git archive` leave it empty,
  and the build never uses it, so nothing is fetched.

If a future change adds a download, prefer, in order: a Fedora package; a
`SourceN:` tarball with a pinned hash, unpacked in `%prep`; and only as a last
resort, the per-project "enable networking" option (`copr-cli create/modify
--enable-net on`). Networking makes builds non-reproducible, lets a
compromised upstream change the RPM without a spec change, and is against
Fedora practice.

### 1.3 BuildRequires in Fedora

Every BuildRequires in the spec exists in Fedora 44, 45 and rawhide on
x86_64, and in Fedora 44 on aarch64. Checked with `dnf repoquery` against the
Fedora mirrors (latest versions shown):

| BuildRequires | F44 | F45 | rawhide | Notes |
|---|---|---|---|---|
| `cmake >= 3.24` | 4.3.0 | 4.3.0 | 4.4.3 | |
| `ninja-build` | 1.13.2 | 1.13.2 | 1.13.2 | |
| `gcc-c++` | 16.2.1 | 16.2.1 | 16.2.1 | GCC 16; `-Werror` is off by default (`JETSKED_WERROR`), so new warnings will not break rawhide. |
| `pkgconf-pkg-config` | 2.5.1 | 2.5.1 | 2.5.1 | |
| `qt6-qtbase-devel` | 6.11.3 | 6.12.1 | 6.12.1 | Also provides Network, Sql, Widgets. The QSQLITE driver (`libqsqlite.so`) is in `qt6-qtbase`, so no extra runtime Requires. |
| `qt6-qthttpserver-devel` | 6.11.3 | 6.12.1 | 6.12.1 | |
| `qt6-qtcharts-devel` | 6.11.3 | 6.12.1 | 6.12.1 | |
| `qt6-qtserialport-devel` | 6.11.3 | 6.12.1 | 6.12.1 | |
| `qtkeychain-qt6-devel` | 0.16.0 | 0.17.0 | 0.17.0 | |
| `hamlib-devel` (>= 4.5) | 4.6.5 | 4.7.2 | 4.7.2 | |
| `libzip-devel` | 1.11.4 | 1.12.1 | 1.12.1 | |
| `libzstd-devel` | 1.6.0 | 1.6.0 | 1.6.0 | |
| `sqlite-devel` | 3.51.2 | 3.54.1 | 3.55.0 | |
| `catch-devel` | 3.13.0 | 3.16.0 | 3.16.1 | Catch2 v3. `catch2-devel` is still v2: do not use it. |
| `desktop-file-utils` | 0.28 | 0.28 | 0.29 | |
| `libappstream-glib` | 0.8.4 | 0.8.4 | 0.8.4 | Provides `appstream-util`. |
| *(missing)* `zlib-ng-compat-devel` | 2.3.3 | 2.3.3 | 2.3.3 | `find_package(ZLIB)` is required, but the spec does not list it; it arrives only through `libzip-devel`. Add it (P4). |

Nothing is missing from Fedora. The aarch64 check covered Fedora 44 (its
release tree); F45 and rawhide on aarch64 are assumed to match x86_64
**(unverified)**.

---

## 2. One-time setup  [human]

### 2.1 Account and API token

1. Create or use the Fedora Account (FAS) **`kareiva`** at
   <https://accounts.fedoraproject.org/>. No group membership or packager
   status is needed for COPR.
2. Log in at <https://copr.fedorainfracloud.org/> with that account.
3. Open <https://copr.fedorainfracloud.org/api/> and copy the generated
   config into `~/.config/copr`:

   ```ini
   [copr-cli]
   login = <generated>
   username = kareiva
   token = <generated>
   copr_url = https://copr.fedorainfracloud.org
   # expiration date: YYYY-MM-DD
   ```

   ```sh
   chmod 600 ~/.config/copr
   sudo dnf install copr-cli
   copr-cli whoami        # should print kareiva
   ```

   The token is valid for **180 days**, according to the COPR API page.
   Put a reminder in the calendar; a GitHub secret holding it (§3.3) must be
   renewed at the same time.

### 2.2 Create the project

```sh
copr-cli create jetsked \
  --chroot fedora-44-x86_64 --chroot fedora-44-aarch64 \
  --chroot fedora-45-x86_64 --chroot fedora-45-aarch64 \
  --chroot fedora-rawhide-x86_64 --chroot fedora-rawhide-aarch64 \
  --description "$(cat <<'EOF'
JetSked shows which aircraft can reflect a VHF, UHF or microwave signal
between two amateur radio stations, and when. It is a native Linux rewrite
of AirScout by DL2ALF. Licence: GPL-3.0-only.
Source and issues: https://github.com/kareiva/JetSked
EOF
)" \
  --instructions "$(cat <<'EOF'
sudo dnf copr enable kareiva/jetsked
sudo dnf install jetsked
Run `jetsked` (GUI) or `jetsked-cli`. Fedora 44 and newer only.
Packages are built from the vX.Y.Z tags of https://github.com/kareiva/JetSked
and signed with this COPR project's key.
EOF
)" \
  --enable-net off
```

Then, in the web UI (*Settings* of the project):

- **Follow Fedora branching: on**, so a new `fedora-NN` chroot is added when
  rawhide branches. (The CLI flag `--follow-fedora-branching on` exists in
  recent copr-cli versions **(unverified)**; the web UI setting is certain.)
  When Fedora 44 goes end-of-life, COPR disables the chroot; nothing to do.
- **Networking during builds: off** (set above). See §1.2.
- Leave *Create repositories manually* off.
- Optionally fill *Homepage* (`https://github.com/kareiva/JetSked`) and
  *Contact* (the GitHub issues URL), so no personal e-mail is published.

Why no EPEL/CentOS chroots: they are not supported targets, and EPEL lacks
C++23-capable compilers and some Qt 6 modules for this code.

Pre-releases (`vX.Y.Z-<id>`) get `Release: 0.1.<id>`, which sorts before the
final release, but anyone who enabled the repo would still receive them. If
pre-releases are to be published, use a second project, e.g.
`kareiva/jetsked-testing`, created the same way.

### 2.3 Add the package (for the recommended SCM method)

After proposals P1 and P2 (§7) are merged and pushed:

```sh
copr-cli add-package-scm jetsked \
  --name jetsked \
  --clone-url https://github.com/kareiva/JetSked.git \
  --commit v0.1.0 \
  --spec packaging/rpm/jetsked.spec \
  --type git \
  --method make_srpm \
  --webhook-rebuild off
```

---

## 3. Build source options

### (a) Upload an SRPM: `copr-cli build`

Build the SRPM locally or in CI, then upload it:

```sh
copr-cli build kareiva/jetsked jetsked-0.1.0-1.fc45.src.rpm
```

- **Version:** whoever builds the SRPM reads the tag, exactly like
  `release.yml` does now. The release workflow already produces a `.src.rpm`,
  so it could be uploaded as is, **but only after P1**: today's SRPM rebuilds
  as `0.0.0` and fails (§1.1).
- **Pros:** simple; the SRPM is identical to the one on the GitHub release.
- **Cons:** needs a COPR token wherever the upload runs; the SRPM must be built
  on a machine with the right tools.

### (b) SCM build from GitHub

COPR clones the repository at a *committish* (here: the tag) and makes the
SRPM itself.

- **rpkg** (COPR's default): needs `{{{ git_dir_version }}}`-style templates
  in the spec (rpkg-util v3). It would add a second spec dialect next to the
  one `release.yml` uses. **Not recommended.**
- **make_srpm**: COPR runs
  `make -f .copr/Makefile srpm outdir=<dir> spec=<spec>` **as root inside a
  mock chroot of the latest Fedora, with network**, after checking out the
  committish. The Makefile can `dnf install` what it needs and must write the
  `.src.rpm` into `$(outdir)`.
  **Version:** the script reads the tag pointing at the checked-out commit
  (`git describe --tags --exact-match --match 'v[0-9]*'`), parses it with the
  same regex as `release.yml`, writes `%global jetsked_version X.Y.Z` (and
  `prerelease`) into the spec copy, and builds the SRPM. This assumes COPR
  clones with tags; it clones the full repository and checks out the given
  committish, so the tag is present **(unverified; check on the first build)**.
- **custom** (`copr-cli add-package-custom --script ... --script-chroot
  fedora-latest-x86_64 --script-builddeps "git rpm-build"`): same idea as
  make_srpm, but the script is stored in COPR instead of the repository. Less
  transparent; no advantage here.

### (c) Automatic builds on tag

- **COPR webhook** (GitHub → *Settings → Webhooks*, URL
  `https://copr.fedorainfracloud.org/webhooks/github/<ID>/<UUID>/jetsked/`,
  event "Branch or tag creation"). COPR expects tags named
  `PKGNAME-VERSION`; our tags are `vX.Y.Z`, and plain pushes to `master` can
  also trigger builds of untagged commits. **Not recommended.**
- **GitHub Action** calling copr-cli with the COPR config stored in a
  repository secret (e.g. `COPR_CONFIG`). A job after `release` in
  `release.yml` would run, in a `fedora:44` container:

  ```sh
  dnf -y install copr-cli
  printf '%s\n' "$COPR_CONFIG" > "$RUNNER_TEMP/copr"
  copr-cli --config "$RUNNER_TEMP/copr" edit-package-scm kareiva/jetsked \
    --name jetsked --commit "$TAG"
  copr-cli --config "$RUNNER_TEMP/copr" build-package kareiva/jetsked \
    --name jetsked --nowait
  rm -f "$RUNNER_TEMP/copr"
  ```

  The version comes from the tag through make_srpm (option b). The token
  expires every 180 days, so this job fails until the secret is renewed.
  A tag push can be made only by maintainers, so the secret is not exposed to
  forks or pull requests.

### Recommendation

**Use (b) make_srpm, driven by the tag, and start it by hand with one
copr-cli command per release** (§5, step 5). Add the GitHub Action from (c)
later, once the manual flow has worked for a release or two.

Why:

- The RPM is built from the public tag by COPR, not from a file uploaded from
  a personal machine. Anyone can see which commit was built.
- No long-lived COPR token is needed in GitHub at first, and nothing breaks
  every 180 days.
- The same `packaging/rpm/make-srpm.sh` (P1) serves COPR, `release.yml` and
  local builds, so the GitHub-release SRPM and the COPR SRPM are made the
  same way, and the version logic stays in one place.
- No rpkg templates, so the spec stays plain and `rpmbuild` still works on it.

---

## 4. Signing

COPR signs every RPM and the repository metadata with a **per-project key**
that it generates and holds; the maintainer cannot supply their own. The
public key is at:

```
https://download.copr.fedorainfracloud.org/results/kareiva/jetsked/pubkey.gpg
```

- `sudo dnf copr enable kareiva/jetsked` writes a `.repo` file with
  `gpgcheck=1` and that `gpgkey=` URL. dnf asks the user to import the key on
  the first install. Users need nothing else.
- The maintainer's own GPG signature from `release.yml` (secrets
  `JETSKED_GPG_PRIVATE_KEY`, `JETSKED_GPG_PASSPHRASE`, public key
  `RPM-GPG-KEY-jetsked`) applies **only to the RPMs attached to the GitHub
  release**. COPR rebuilds from source, so its RPMs carry the COPR key and
  never the maintainer's. An SRPM signed by the maintainer can be uploaded
  (option a), but COPR ignores that signature.
- Two keys for two channels is normal. State it in the README: COPR users
  trust the COPR key; users downloading from GitHub import
  `RPM-GPG-KEY-jetsked`.
- To check which key signed an installed package:
  `rpm -qi jetsked | grep -i signature`.

---

## 5. Release checklist (per version)

Steps marked **[human]** are done by the maintainer only. Agents never create
tags, push, or touch COPR or GitHub accounts and secrets.

1. **Prepare** (agent or human). On `master`, `ctest --test-dir build` passes;
   the CI and lint workflows are green; `TODO.md` and the release notes are
   up to date. Optional local check of the RPM, without network, in mock:

   ```sh
   packaging/rpm/make-srpm.sh /tmp/jetsked-srpm     # after P1
   mock -r fedora-44-x86_64 --rebuild /tmp/jetsked-srpm/jetsked-*.src.rpm
   mock -r fedora-rawhide-x86_64 --rebuild /tmp/jetsked-srpm/jetsked-*.src.rpm
   ```

   mock disables networking by default, like COPR, so this catches
   build-time downloads early. (`make-srpm.sh` here only reads git, it does
   not change git state.)
2. **Tag** **[human]**: `git tag -s vX.Y.Z -m "JetSked X.Y.Z"` and
   `git push origin vX.Y.Z` (or create the release on GitHub's web page,
   which creates the tag).
3. **GitHub release** (automatic): `release.yml` builds the signed RPM,
   `.deb`, tarball and AppImage and attaches them. Wait until it is green.
4. **Point COPR at the tag** **[human]**:

   ```sh
   copr-cli edit-package-scm kareiva/jetsked --name jetsked --commit vX.Y.Z
   ```

5. **Build in COPR** **[human]**:

   ```sh
   copr-cli build-package kareiva/jetsked --name jetsked
   ```

   copr-cli waits and prints each chroot's state. Builds can be watched at
   <https://copr.fedorainfracloud.org/coprs/kareiva/jetsked/builds/>. On a
   failure, open the chroot's `builder-live.log`. For a pre-release, build in
   `kareiva/jetsked-testing` instead.
6. **Verify on clean Fedora** (agent or human; it needs no account). For each
   supported release:

   ```sh
   for rel in 44 45; do
     podman run --rm registry.fedoraproject.org/fedora:$rel bash -euxc '
       dnf -y install dnf5-plugins
       dnf -y copr enable kareiva/jetsked
       dnf -y install jetsked
       rpm -q jetsked
       rpm -qi jetsked | grep -i signature
       jetsked-cli --version
       test -x /usr/bin/jetsked
       desktop-file-validate /usr/share/applications/io.github.kareiva.JetSked.desktop || true
     '
   done
   ```

   Expect `jetsked-cli X.Y.Z`, a signature from the COPR key, and a version
   matching the tag. (`dnf copr` is in `dnf5-plugins` on Fedora 41+; the
   container image may already have it.) On aarch64, repeat with
   `--arch aarch64` if qemu-user-static is installed.
7. **Announce** **[human]**: add the COPR line to the GitHub release notes,
   and post wherever the project announces releases.

For a **spec-only fix** of an already released version (no new tag): bump the
Release through P3, then repeat steps 4 to 6 against the commit with the fix.

---

## 6. Checks inside the build and packaging guidelines

The spec already does most of this. Points that apply:

- **`%check`**: runs `desktop-file-validate`, `appstream-util validate-relax
  --nonet` and `%ctest`. The tests force the offscreen platform themselves
  (`catch_discover_tests(... ENVIRONMENT "QT_QPA_PLATFORM=offscreen")` and
  `tests/gui/gui_main.cpp` sets it when unset), so `%ctest` works in COPR
  without a display. `release.yml` also exports `QT_QPA_PLATFORM=offscreen`
  around `rpmbuild`; COPR does not, so adding
  `export QT_QPA_PLATFORM=offscreen` at the top of `%check` keeps the two the
  same (P5).
- **Licence**: `License: GPL-3.0-only` is already the SPDX form Fedora
  requires. `%license COPYING` is present, plus the Copernicus
  `ELEVATION-DATA-NOTICE.txt`.
- **AppStream**: Fedora's guidelines have long used
  `appstream-util validate-relax --nonet`; newer guidance may prefer
  `appstreamcli validate --no-net` (package `appstream`, available in all
  three releases) **(unverified: the Fedora guidelines page could not be
  fetched)**. Either works for COPR; COPR does not enforce Fedora review
  rules.
- **rpmlint**: not installed on this machine and not run. Run it on the spec,
  the SRPM and the built RPMs:

  ```sh
  sudo dnf install rpmlint
  rpmlint packaging/rpm/jetsked.spec
  rpmlint /path/to/results/*.rpm
  ```

  Likely findings **(unverified)**: the `%changelog` entry has no
  `<e-mail>` and its date comes from `%(date)` at build time, so it changes on
  every rebuild and does not match the release date. A missing-manpage warning
  for `jetsked` and `jetsked-cli` is also likely; it is a warning only.
- **Compiler flags**: `%cmake` applies Fedora's hardening flags and LTO.
  LTO is new compared with the CI builds; if it causes trouble, use
  `%global _lto_cflags %{nil}` and file an issue rather than leave it silent.
- **No bundled libraries, no network, no prebuilt binaries**: all satisfied
  (§1.2).
- **`%{?dist}`** is in `Release`, so each chroot gets its own `.fcNN` build.

---

## 7. Repository changes needed before the first COPR build (proposals)

**Status (2026-12-14):** P1–P5 are made (`packaging/rpm/make-srpm.sh`,
`.copr/Makefile`, `packaging/rpm/jetsked.spec`). P6–P9 are still proposals.

`make-srpm.sh` builds from the tag itself (`git archive <tag>` and the spec as
it is in that tag), so a checkout's uncommitted changes never reach a release
SRPM. For testing uncommitted changes in mock, `JETSKED_WORKTREE=1` packs the
working tree instead, and `JETSKED_TAG=vX.Y.Z` names the version to use.

**P1. `packaging/rpm/make-srpm.sh` (new): one SRPM builder for CI, COPR and
local use. Required.** Outline:

```sh
#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Build the JetSked SRPM for the vX.Y.Z[-<id>] tag at HEAD into $1.
# Reads git only; changes no git state.
set -eu
outdir=$(realpath -m "${1:?usage: make-srpm.sh OUTDIR}")
top=$(git -c safe.directory='*' rev-parse --show-toplevel)
cd "$top"
tag=${JETSKED_TAG:-$(git -c safe.directory='*' describe --tags --exact-match --match 'v[0-9]*' HEAD)}
case $tag in v*) ;; *) echo "not a v* tag: $tag" >&2; exit 1 ;; esac
ver=${tag#v}; version=${ver%%-*}; pre=
[ "$ver" != "$version" ] && pre=${ver#*-}
# same validation as release.yml: X.Y.Z, <id> of [0-9A-Za-z.]
echo "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' || exit 1
[ -z "$pre" ] || echo "$pre" | grep -Eq '^[0-9A-Za-z.]+$' || exit 1

work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
mkdir -p "$work/SOURCES" "$work/SPECS" "$outdir"
git -c safe.directory='*' archive --format=tar.gz --prefix="JetSked-$version/" \
  -o "$work/SOURCES/JetSked-$version.tar.gz" HEAD
{ echo "%global jetsked_version $version"
  [ -z "$pre" ] || echo "%global prerelease $pre"
  cat packaging/rpm/jetsked.spec; } > "$work/SPECS/jetsked.spec"
rpmbuild -bs --define "_topdir $work" "$work/SPECS/jetsked.spec"
cp "$work"/SRPMS/*.src.rpm "$outdir/"
```

- The version lines are baked into the spec inside the SRPM, so
  `rpmbuild --rebuild` and COPR get the right version. The existing
  `%{!?jetsked_version:...}` guard in the spec keeps working.
- `git -c safe.directory='*'` is a per-command option (no config change); it
  is needed because COPR runs make_srpm as root on a checkout that may be
  owned by another user **(unverified whether COPR triggers git's ownership
  check)**.
- `JETSKED_TAG` lets CI pass the tag explicitly.
- `git archive` replaces the `tar --exclude-vcs --exclude=./AirScout` of the
  working tree in `release.yml`; it gives the same tree for a clean checkout
  and never includes the submodule. Note that `.gitignore` covers `*.gz`, so a
  tarball written inside the tree would not be committed by accident, but the
  script writes to a temp directory anyway.

**P2. `.copr/Makefile` (new): the make_srpm entry point. Required for the
recommended method.**

```make
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# COPR make_srpm: make -f .copr/Makefile srpm outdir=<dir> spec=<spec>
# Runs as root in a Fedora mock chroot with network.

.PHONY: srpm
srpm:
	dnf -y install git-core rpm-build tar gzip
	sh packaging/rpm/make-srpm.sh "$(outdir)"
```

COPR runs it from the repository root; `spec=` is ignored because the script
knows the spec path.

**P3. `packaging/rpm/jetsked.spec`: Release override for respins.**
Replace the fixed `1` with a macro, e.g.
`%{!?jetsked_release:%global jetsked_release 1}` and
`Release: %{?prerelease:0.1.%{prerelease}}%{!?prerelease:%{jetsked_release}}%{?dist}`;
`make-srpm.sh` takes an optional `JETSKED_RELEASE` and writes it into the
spec copy like the version.

**P4. `packaging/rpm/jetsked.spec`: add `BuildRequires: zlib-ng-compat-devel`**
(or `pkgconfig(zlib)`), because `cmake/JetSkedDependencies.cmake` requires
zlib directly. Also add it to the `dnf install` line in `release.yml` and
`CONTRIBUTING.md`.

**P5. `packaging/rpm/jetsked.spec` `%check`: `export QT_QPA_PLATFORM=offscreen`**
before `%ctest`, so COPR and `release.yml` test the same way.

**P6. `packaging/rpm/jetsked.spec` `Source0` for pre-releases (optional).**
Use `v%{version}%{?prerelease:-%{prerelease}}` in the URL so `spectool`
resolves pre-release tags. The tarball file name and `%autosetup -n` can stay
`JetSked-%{version}` as both `make-srpm.sh` and `release.yml` produce that
name.

**P7. `packaging/rpm/jetsked.spec` `%changelog` (optional).** Write a fixed
entry (date of the tag, a project contact address instead of a personal one)
from `make-srpm.sh` instead of `%(date)`, so rebuilds are reproducible and
rpmlint is quiet. Whether to publish any e-mail address is the maintainer's
decision (`docs/privacy.md`).

**P8. `.github/workflows/release.yml`: build the SRPM with `make-srpm.sh`.**
Replace the `tar` + `rpmbuild -ba` step with `make-srpm.sh` (with
`JETSKED_TAG`) followed by `rpmbuild --rebuild` of that SRPM, so the SRPM
attached to the GitHub release is rebuildable and identical in method to
COPR's. Optionally add the `copr` job from §3 (c) later, with a
`COPR_CONFIG` secret **[human]**.

**P9. `README.md`: an "Install on Fedora" section** with
`sudo dnf copr enable kareiva/jetsked && sudo dnf install jetsked`, and a note
that COPR RPMs are signed with the COPR project key while the GitHub release
RPMs are signed with `RPM-GPG-KEY-jetsked`.

---

## Sources

- COPR user documentation (SCM methods, make_srpm, webhooks):
  <https://docs.copr.fedorainfracloud.org/user_documentation.html>
- copr-cli man page: <https://man.archlinux.org/man/copr-cli.1.en.raw>
- COPR API token page (180-day validity): <https://copr.fedorainfracloud.org/api/>
- COPR project key URL pattern:
  <https://discussion.fedoraproject.org/t/copr-gpg-key-changed/81215>
- Fedora package versions: `dnf repoquery` against the Fedora 44, 45 and
  rawhide repositories, 2026-12-13.
