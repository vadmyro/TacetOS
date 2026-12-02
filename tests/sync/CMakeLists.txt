# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# "Differences", "Listing", "Space" and "Copy" of docs/specs/sync.md section 15.
foreach(name differences listing space copy)
    qt_add_executable(tst_sync_${name} tst_sync_${name}.cpp)
    target_link_libraries(tst_sync_${name} PRIVATE tacet_sync Qt6::Test)
    add_test(NAME tst_sync_${name} COMMAND tst_sync_${name})
endforeach()
