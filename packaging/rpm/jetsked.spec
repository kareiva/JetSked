# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

# The version comes from the release tag, never from this file.
# packaging/rpm/make-srpm.sh (COPR, local builds) writes jetsked_version,
# prerelease and jetsked_release into the copy of this spec inside the SRPM;
# `rpmbuild --define "jetsked_version X.Y.Z"` works as well. A pre-release tag
# vX.Y.Z-<id> gives Release 0.1.<id>, which sorts before the final release.
# jetsked_release (default 1) is raised to rebuild a version after a
# packaging-only fix.
%{!?jetsked_version:%global jetsked_version 0.0.0}
%{!?jetsked_release:%global jetsked_release 1}

Name:           jetsked
Version:        %{jetsked_version}
Release:        %{?prerelease:0.1.%{prerelease}}%{!?prerelease:%{jetsked_release}}%{?dist}
Summary:        Aircraft-scatter propagation prediction for amateur radio
License:        GPL-3.0-only
URL:            https://github.com/kareiva/JetSked
Source0:        %{url}/archive/v%{version}/JetSked-%{version}.tar.gz

BuildRequires:  cmake >= 3.24
BuildRequires:  ninja-build
BuildRequires:  gcc-c++
BuildRequires:  pkgconf-pkg-config
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qthttpserver-devel
BuildRequires:  qt6-qtcharts-devel
BuildRequires:  qt6-qtserialport-devel
BuildRequires:  qtkeychain-qt6-devel
BuildRequires:  hamlib-devel
BuildRequires:  libzip-devel
BuildRequires:  zlib-ng-compat-devel
BuildRequires:  libzstd-devel
BuildRequires:  sqlite-devel
BuildRequires:  catch-devel
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib

%description
JetSked shows which aircraft can reflect a VHF, UHF or microwave signal
between two amateur radio stations, and when. It is a native Linux rewrite
of AirScout by DL2ALF.

%prep
%autosetup -n JetSked-%{version}

%build
%cmake -G Ninja -DJETSKED_VERSION=%{version}%{?prerelease:-%{prerelease}}
%cmake_build

%install
%cmake_install

%check
# no display in mock or COPR; the release workflow sets the same
export QT_QPA_PLATFORM=offscreen
desktop-file-validate %{buildroot}%{_datadir}/applications/io.github.kareiva.JetSked.desktop
appstream-util validate-relax --nonet %{buildroot}%{_metainfodir}/io.github.kareiva.JetSked.metainfo.xml
%ctest

%files
%license COPYING
%license %{_defaultlicensedir}/%{name}/ELEVATION-DATA-NOTICE.txt
%doc README.md NOTICE THIRD_PARTY.md
%{_bindir}/jetsked
%{_bindir}/jetsked-cli
%{_datadir}/applications/io.github.kareiva.JetSked.desktop
%{_metainfodir}/io.github.kareiva.JetSked.metainfo.xml
%{_datadir}/icons/hicolor/scalable/apps/io.github.kareiva.JetSked.svg
%{_datadir}/icons/hicolor/*x*/apps/io.github.kareiva.JetSked.png
%{_datadir}/%{name}/
%exclude %{_docdir}/JetSked

%changelog
# Release notes are on GitHub: https://github.com/kareiva/JetSked/releases
* %(LC_ALL=C date -u +"%a %b %d %Y") The JetSked contributors - %{version}-%{release}
- Release %{version}%{?prerelease:-%{prerelease}}.
