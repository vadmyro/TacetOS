# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The music database of the iPod, built on the computer (docs/specs/music-database.md section 12).
# Pure functions on bytes: no file access, no user interface. `tacet_library` gives the track
# record.
qt_add_library(tacet_musicdb STATIC
    dbstats.cpp
    dbstats.h
    dbtracks.cpp
    dbtracks.h
    musicdb.cpp
    musicdb.h
    musicdbconstants.h
)
target_include_directories(tacet_musicdb PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(tacet_musicdb PUBLIC Qt6::Core tacet_library)
