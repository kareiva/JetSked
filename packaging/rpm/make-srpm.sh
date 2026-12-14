#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# Build the JetSked source RPM for a vX.Y.Z[-<id>] tag into OUTDIR.
#
#   packaging/rpm/make-srpm.sh OUTDIR
#
# The version is written into the spec inside the SRPM, so `rpmbuild
# --rebuild` and COPR build the right version without any --define (an SRPM
# does not keep the --define options it was made with).
#
# Used by COPR (.copr/Makefile), the release workflow and local builds. It
# only reads git; it changes no git state.
#
# Environment:
#   JETSKED_TAG       the tag to build (default: the v* tag pointing at HEAD)
#   JETSKED_RELEASE   the RPM Release of a final version (default 1); raise it
#                     to rebuild the same version after a packaging-only fix
#   JETSKED_WORKTREE  1: pack the working tree with its uncommitted changes
#                     instead of HEAD (local testing only; never for releases)
set -eu

outdir=${1:?usage: make-srpm.sh OUTDIR}
mkdir -p "$outdir"
outdir=$(cd "$outdir" && pwd)

# safe.directory per command: COPR runs this as root on a checkout owned by
# another user, which git otherwise refuses (no config is changed)
g() { git -c safe.directory='*' "$@"; }

top=$(g rev-parse --show-toplevel)
cd "$top"

tag=${JETSKED_TAG:-$(g describe --tags --exact-match --match 'v[0-9]*' HEAD 2>/dev/null || true)}
if [ -z "$tag" ]; then
    echo "make-srpm.sh: HEAD has no vX.Y.Z tag; set JETSKED_TAG" >&2
    exit 1
fi
# same rules as .github/workflows/release.yml: vX.Y.Z or vX.Y.Z-<id>
ver=${tag#v}
version=${ver%%-*}
pre=
[ "$ver" = "$version" ] || pre=${ver#*-}
if [ "$tag" = "$ver" ] || ! echo "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "make-srpm.sh: tag '$tag' is not vX.Y.Z[-<id>]" >&2
    exit 1
fi
if [ -n "$pre" ] && ! echo "$pre" | grep -Eq '^[0-9A-Za-z.]+$'; then
    echo "make-srpm.sh: pre-release id '$pre' may only use 0-9, A-Z, a-z and '.'" >&2
    exit 1
fi
release=${JETSKED_RELEASE:-1}
if ! echo "$release" | grep -Eq '^[1-9][0-9]*$'; then
    echo "make-srpm.sh: JETSKED_RELEASE '$release' is not a positive number" >&2
    exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/SOURCES" "$work/SPECS"
tarball="$work/SOURCES/JetSked-$version.tar.gz"
prefix="JetSked-$version"

if [ "${JETSKED_WORKTREE:-0}" = 1 ]; then
    # tracked and new files, as in the working tree, without ignored ones
    # (build/) or the AirScout submodule, which the build never uses
    echo "make-srpm.sh: packing the working tree, not $tag (testing only)" >&2
    g ls-files -z --cached --others --exclude-standard |
        grep -zv '^AirScout\(/\|$\)' |
        while IFS= read -r -d '' f; do [ -e "$f" ] && printf '%s\0' "$f"; done |
        tar --null -T - --transform "s,^,$prefix/," -czf "$tarball"
else
    g archive --format=tar.gz --prefix="$prefix/" -o "$tarball" "$tag"
fi

{
    echo "# Written by packaging/rpm/make-srpm.sh for $tag."
    echo "%global jetsked_version $version"
    [ -z "$pre" ] || echo "%global prerelease $pre"
    echo "%global jetsked_release $release"
    if [ "${JETSKED_WORKTREE:-0}" = 1 ]; then
        cat packaging/rpm/jetsked.spec
    else
        g show "$tag:packaging/rpm/jetsked.spec" # the spec of the tag being built
    fi
} > "$work/SPECS/jetsked.spec"

rpmbuild -bs --define "_topdir $work" "$work/SPECS/jetsked.spec" >&2
cp "$work"/SRPMS/*.src.rpm "$outdir/"
ls "$outdir"/jetsked-*.src.rpm
