# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The sync of the library to an iPod (docs/specs/sync.md section 14): the lists of both
# sides, the plan, the space check, the run. Qt Core only, no user interface.
qt_add_library(tacet_sync STATIC
    listing.cpp
    listing.h
    plan.cpp
    plan.h
    runner.cpp
    runner.h
    syncconstants.h
)
target_include_directories(tacet_sync PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(tacet_sync PUBLIC Qt6::Core tacet_library tacet_journal tacet_playlists)
