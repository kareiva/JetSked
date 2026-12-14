# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# COPR's make_srpm method runs, from the repository root, as root in a
# Fedora mock chroot with network:
#   make -f .copr/Makefile srpm outdir=<dir> spec=<spec>
# The SRPM is built for the vX.Y.Z tag COPR checked out (see COPR.md).
# spec= is ignored: make-srpm.sh knows the spec's path.

.PHONY: srpm
srpm:
	dnf -y install git-core rpm-build tar gzip
	bash packaging/rpm/make-srpm.sh "$(outdir)"
