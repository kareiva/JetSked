# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors
#
# CPack: .deb for Debian 13. RPM packages use packaging/rpm/jetsked.spec,
# Flatpak uses packaging/flatpak/.

set(CPACK_PACKAGE_NAME "jetsked")
set(CPACK_PACKAGE_VENDOR "The JetSked contributors")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
set(CPACK_PACKAGE_HOMEPAGE_URL "${PROJECT_HOMEPAGE_URL}")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/COPYING")
set(CPACK_GENERATOR "DEB")

set(CPACK_DEBIAN_PACKAGE_SECTION "hamradio")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Simonas Kareiva <simonas@5grupe.lt>")

include(CPack)
