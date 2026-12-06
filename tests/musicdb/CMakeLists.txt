# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The unit tests of docs/specs/music-database.md section 14.1: tracks written in the test, no file.
foreach(name build tracks stats)
    qt_add_executable(tst_musicdb_${name} tst_musicdb_${name}.cpp)
    target_link_libraries(tst_musicdb_${name} PRIVATE tacet_musicdb Qt6::Test)
    add_test(NAME tst_musicdb_${name} COMMAND tst_musicdb_${name})
endforeach()
