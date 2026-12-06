# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# Music from outside and the lists of tracks to find (docs/specs/import.md section 20). No
# user interface.
qt_add_library(tacet_import STATIC
    duplicates.cpp
    duplicates.h
    findjob.cpp
    findjob.h
    findmatch.cpp
    findmatch.h
    findplaylist.cpp
    findplaylist.h
    findstore.cpp
    findstore.h
    importconstants.h
    importjob.cpp
    importjob.h
    importsettings.cpp
    importsettings.h
    importsources.cpp
    importsources.h
    listreader.cpp
    listreader.h
    watchedfolder.cpp
    watchedfolder.h
)
target_include_directories(tacet_import PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(tacet_import PUBLIC Qt6::Core tacet_library tacet_archive tacet_sync tacet_playlists tacet_journal)
