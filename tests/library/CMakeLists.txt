# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

qt_add_executable(tst_library_build tst_library_build.cpp)
target_link_libraries(tst_library_build PRIVATE tacet_library Qt6::Test)

add_test(NAME tst_library_build COMMAND tst_library_build)

# "Tags read" of docs/specs/library.md section 12, on the extra set of the fake library.
# The generator needs python3 and ffmpeg: without them the test is skipped.
qt_add_executable(tst_library_tags tst_library_tags.cpp)
target_link_libraries(tst_library_tags PRIVATE tacet_library Qt6::Test)
target_compile_definitions(tst_library_tags PRIVATE
    TACETOS_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")

add_test(NAME tst_library_tags COMMAND tst_library_tags)

# "Walk" and "Cache" of docs/specs/library.md section 12, on files made in a QTemporaryDir.
qt_add_executable(tst_library_walk tst_library_walk.cpp)
target_link_libraries(tst_library_walk PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_walk COMMAND tst_library_walk)

qt_add_executable(tst_library_cache tst_library_cache.cpp)
target_link_libraries(tst_library_cache PRIVATE tacet_library Qt6::Test Qt6::Sql)
add_test(NAME tst_library_cache COMMAND tst_library_cache)

# "Worker", "Watcher" and "Journal" of docs/specs/library.md section 12, on files made in a
# QTemporaryDir with a reader and short delays given by the test.
qt_add_executable(tst_library_worker tst_library_worker.cpp)
target_link_libraries(tst_library_worker PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_worker COMMAND tst_library_worker)

qt_add_executable(tst_library_watcher tst_library_watcher.cpp)
target_link_libraries(tst_library_watcher PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_watcher COMMAND tst_library_watcher)

qt_add_executable(tst_library_journal tst_library_journal.cpp)
target_link_libraries(tst_library_journal PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_journal COMMAND tst_library_journal)

# "Tags written" of docs/specs/library.md section 12, on copies of the extra set of the fake
# library. Skipped when python3 or ffmpeg is missing.
qt_add_executable(tst_library_tagwriter tst_library_tagwriter.cpp)
target_link_libraries(tst_library_tagwriter PRIVATE tacet_library Qt6::Test)
target_compile_definitions(tst_library_tagwriter PRIVATE
    TACETOS_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")
add_test(NAME tst_library_tagwriter COMMAND tst_library_tagwriter)

# "Folder" and "Settings" of docs/specs/library.md section 12, on folders made in a QTemporaryDir.
qt_add_executable(tst_library_folder tst_library_folder.cpp)
target_link_libraries(tst_library_folder PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_folder COMMAND tst_library_folder)

qt_add_executable(tst_library_settings tst_library_settings.cpp)
target_link_libraries(tst_library_settings PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_settings COMMAND tst_library_settings)

# "Rules" and "Artist table" of docs/specs/library-rules.md sections 5 to 9: pure functions.
qt_add_executable(tst_library_rules tst_library_rules.cpp)
target_link_libraries(tst_library_rules PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_rules COMMAND tst_library_rules)

qt_add_executable(tst_library_artisttable tst_library_artisttable.cpp)
target_link_libraries(tst_library_artisttable PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_artisttable COMMAND tst_library_artisttable)

# "Artist file" and "Rule changes" of docs/specs/library-screens.md section 15: bytes and
# folders made in a QTemporaryDir.
qt_add_executable(tst_library_artistfile tst_library_artistfile.cpp)
target_link_libraries(tst_library_artistfile PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_artistfile COMMAND tst_library_artistfile)

qt_add_executable(tst_library_rulechanges tst_library_rulechanges.cpp)
target_link_libraries(tst_library_rulechanges PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_rulechanges COMMAND tst_library_rulechanges)

# "Sorting" of docs/specs/library-rules.md sections 2, 6.1, 8, 10 and 11: the plan and the
# sort itself, on files made in a QTemporaryDir.
qt_add_executable(tst_library_sorting tst_library_sorting.cpp)
target_link_libraries(tst_library_sorting PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_sorting COMMAND tst_library_sorting)

# The reference test of docs/specs/library-rules.md section 13: the sort of the 30 files of the
# fake library against the tree the reference script left, but for tests/fixtures/reference-fixes.tsv.
# The exit code 77 (python3 or ffmpeg missing) is reported by CTest as "skipped".
qt_add_executable(tst_library_reference tst_library_reference.cpp)
target_link_libraries(tst_library_reference PRIVATE tacet_library Qt6::Test)
target_compile_definitions(tst_library_reference PRIVATE
    TACETOS_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures"
    TACETOS_SPECS_DIR="${PROJECT_SOURCE_DIR}/docs/specs")
add_test(NAME library_reference COMMAND tst_library_reference)
set_tests_properties(library_reference PROPERTIES SKIP_RETURN_CODE 77)

# "Placing" and "Sort of some paths" of docs/specs/library-screens.md sections 8 and 9.
qt_add_executable(tst_library_placing tst_library_placing.cpp)
target_link_libraries(tst_library_placing PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_placing COMMAND tst_library_placing)

# "Rules jobs" of docs/specs/library-screens.md sections 10.1, 10.3 and 10.4.
qt_add_executable(tst_library_rulesjobs tst_library_rulesjobs.cpp)
target_link_libraries(tst_library_rulesjobs PRIVATE tacet_library Qt6::Test)
add_test(NAME tst_library_rulesjobs COMMAND tst_library_rulesjobs)
