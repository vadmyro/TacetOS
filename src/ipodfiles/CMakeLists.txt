# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The file tree of an iPod without its screens (docs/specs/ipod-files.md section 12): what each
# entry is, the check of an operation, its run. No user interface.
qt_add_library(tacet_ipodfiles STATIC
    entries.cpp
    entries.h
    filesconstants.h
    libraryside.cpp
    libraryside.h
    operation.cpp
    operation.h
    worker.cpp
    worker.h
)
target_include_directories(tacet_ipodfiles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tacet_ipodfiles PUBLIC Qt6::Core tacet_sync tacet_library tacet_device tacet_journal)
