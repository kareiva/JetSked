# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 The JetSked contributors

set(JETSKED_APP_ID "io.github.kareiva.JetSked")

install(TARGETS jetsked-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(JETSKED_BUILD_GUI)
    install(TARGETS jetsked RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

install(FILES "${PROJECT_SOURCE_DIR}/packaging/${JETSKED_APP_ID}.desktop"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES "${PROJECT_SOURCE_DIR}/packaging/${JETSKED_APP_ID}.metainfo.xml"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES "${PROJECT_SOURCE_DIR}/packaging/icons/${JETSKED_APP_ID}.svg"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

# Licence and attribution files.
install(FILES "${PROJECT_SOURCE_DIR}/COPYING"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/jetsked)
install(FILES "${PROJECT_SOURCE_DIR}/NOTICE" "${PROJECT_SOURCE_DIR}/THIRD_PARTY.md"
              "${PROJECT_SOURCE_DIR}/README.md"
        DESTINATION ${CMAKE_INSTALL_DOCDIR})

# Application data: the source tree's share/jetsked/ becomes ${datadir}/jetsked/
# (elevation data notices now, the web UI later).
install(DIRECTORY "${PROJECT_SOURCE_DIR}/share/jetsked/"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/jetsked)
# The Copernicus licence asks for its notices in a data-licence file as well.
install(FILES "${PROJECT_SOURCE_DIR}/share/jetsked/elevation/NOTICE.txt"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/jetsked
        RENAME ELEVATION-DATA-NOTICE.txt)
