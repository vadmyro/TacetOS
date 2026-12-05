# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The playlists of the library (docs/specs/playlists.md section 11). Qt Core only, no user
# interface; `tacet_library` gives the rows of the cache.
qt_add_library(tacet_playlists STATIC
    forsync.cpp
    forsync.h
    import.cpp
    import.h
    m3u.cpp
    m3u.h
    playlistconstants.h
    resolve.cpp
    resolve.h
    smart.cpp
    smart.h
    store.cpp
    store.h
)
target_include_directories(tacet_playlists PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(tacet_playlists PUBLIC Qt6::Core tacet_library)
