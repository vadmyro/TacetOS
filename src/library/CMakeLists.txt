# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The music library (docs/specs/library.md): Qt Core, Qt SQL and TagLib, no user
# interface. TagLib is found through pkg-config; the code builds with 1.13 and 2.x.
find_package(PkgConfig REQUIRED)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET "taglib>=1.13")

qt_add_library(tacet_library STATIC
    artistfile.cpp
    artistfile.h
    artisttable.cpp
    artisttable.h
    cache.cpp
    cache.h
    filechange.cpp
    filechange.h
    journalbridge.cpp
    journalbridge.h
    journallevel.h
    jsonwrite.cpp
    jsonwrite.h
    libraryconstants.h
    location.cpp
    location.h
    rulechanges.cpp
    rulechanges.h
    rules.cpp
    rules.h
    rulesjobs.cpp
    rulesjobs.h
    settings.cpp
    settings.h
    skeleton.cpp
    skeleton.h
    placing.cpp
    placing.h
    sorting.cpp
    sorting.h
    sortlayout.h
    tags.cpp
    tags.h
    tagfile.h
    trackplace.cpp
    trackplace.h
    tagwriter.cpp
    tagwriter.h
    walk.cpp
    walk.h
    watcher.cpp
    watcher.h
    worker.cpp
    worker.h
)
target_include_directories(tacet_library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tacet_library PUBLIC Qt6::Core Qt6::Sql PkgConfig::TAGLIB tacet_journal)
