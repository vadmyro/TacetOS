# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# "Reading", "Writing", "Resolving", "Store", "Smart", "Import", "Journal" and the pure part of "Sync" of docs/specs/playlists.md section 12.
foreach(name m3u resolve store import smart forsync)
    qt_add_executable(tst_playlists_${name} tst_playlists_${name}.cpp)
    target_link_libraries(tst_playlists_${name} PRIVATE tacet_playlists Qt6::Test)
    add_test(NAME tst_playlists_${name} COMMAND tst_playlists_${name})
endforeach()
