# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

Name:           jetsked
Version:        0.1.0
# A pre-release tag vX.Y.Z-<id> builds with `--define "prerelease <id>"`,
# giving Release 0.1.<id>, which sorts before the final release's 1.
Release:        %{?prerelease:0.1.%{prerelease}}%{!?prerelease:1}%{?dist}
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
%cmake -G Ninja
%cmake_build

%install
%cmake_install

%check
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
%{_datadir}/%{name}/
%exclude %{_docdir}/JetSked

%changelog
* Sat Dec 12 2026 The JetSked contributors - 0.1.0-1
- Project scaffolding.
