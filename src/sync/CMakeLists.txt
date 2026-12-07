# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The sync of the library to an iPod (docs/specs/sync.md section 14): the lists of both
# sides, the plan, the space check, the run. No user interface (Qt Gui only for
# the covers of the conversion, section 17.5).
qt_add_library(tacet_sync STATIC
    convertcache.cpp
    convertcache.h
    converter.cpp
    converter.h
    convertrule.cpp
    sources.cpp
    convertrule.h
    database.cpp
    database.h
    fatnames.cpp
    fatnames.h
    filecopy.cpp
    filecopy.h
    listing.cpp
    listing.h
    plan.cpp
    plan.h
    runner.cpp
    runner.h
    syncconstants.h
)
target_include_directories(tacet_sync PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(tacet_sync PUBLIC Qt6::Core Qt6::Gui tacet_library tacet_musicdb tacet_journal tacet_playlists)
