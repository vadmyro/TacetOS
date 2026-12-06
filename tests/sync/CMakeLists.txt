# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# "Differences", "Listing", "Space" and "Copy" of docs/specs/sync.md section 15, and "Sync" of
# docs/specs/playlists.md section 12.
foreach(name differences listing space copy playlists convert_run database)
    qt_add_executable(tst_sync_${name} tst_sync_${name}.cpp)
    target_link_libraries(tst_sync_${name} PRIVATE tacet_sync Qt6::Test)
    add_test(NAME tst_sync_${name} COMMAND tst_sync_${name})
endforeach()

# The conversion (docs/specs/sync.md section 17.9). The converter test makes its files with
# ffmpeg and ends with 77 without it or without its MP3 encoder.
foreach(name convert_rules convert_cache converter)
    qt_add_executable(tst_sync_${name} tst_sync_${name}.cpp)
    target_link_libraries(tst_sync_${name} PRIVATE tacet_sync Qt6::Test)
    add_test(NAME tst_sync_${name} COMMAND tst_sync_${name})
endforeach()
set_tests_properties(tst_sync_converter PROPERTIES SKIP_RETURN_CODE 77)
