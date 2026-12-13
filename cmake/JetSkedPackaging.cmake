# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# CPack: .deb for Debian 13. RPM packages use packaging/rpm/jetsked.spec,
# Flatpak uses packaging/flatpak/. .github/workflows/release.yml builds both
# packages for a `vX.Y.Z` tag.
#
# JETSKED_PRERELEASE  SemVer pre-release identifier from a `vX.Y.Z-<id>` tag
#                     (e.g. rc1). The .deb version becomes X.Y.Z~<id>, which
#                     dpkg sorts before the final X.Y.Z.

set(JETSKED_PRERELEASE "" CACHE STRING "Pre-release identifier (e.g. rc1); empty for a final release")

set(CPACK_PACKAGE_NAME "jetsked")
set(CPACK_PACKAGE_VENDOR "The JetSked contributors")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/COPYING")
set(CPACK_GENERATOR "DEB")

set(CPACK_DEBIAN_PACKAGE_SECTION "hamradio")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
if(JETSKED_PRERELEASE)
    if(NOT JETSKED_PRERELEASE MATCHES "^[0-9A-Za-z.]+$")
        message(FATAL_ERROR "JETSKED_PRERELEASE may only contain [0-9A-Za-z.]: '${JETSKED_PRERELEASE}'")
    endif()
    set(CPACK_DEBIAN_PACKAGE_VERSION "${PROJECT_VERSION}~${JETSKED_PRERELEASE}")
endif()
# Debian revision 1, built for Debian 13: jetsked_<version>-1+deb13_<arch>.deb
set(CPACK_DEBIAN_PACKAGE_RELEASE "1+deb13")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# Loaded at run time as Qt plugins, so dpkg-shlibdeps cannot see them: the
# QSQLITE driver (src/core/database.cpp) and the platform plugins (xcb).
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libqt6sql6-sqlite, qt6-qpa-plugins")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Simonas Kareiva <simonas@5grupe.lt>")

include(CPack)
