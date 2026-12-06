# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# Tests that run a reference tool beside our own code. The tool is built outside
# the tree by tests/reference/build-reference-tools.sh. Without
# TACETOS_REFERENCE_TOOLS_DIR the tests are skipped, never failed.
set(TACETOS_REFERENCE_TOOLS_DIR "$ENV{TACETOS_REFERENCE_TOOLS_DIR}" CACHE PATH
    "Directory that holds the reference tools (partition-tool). Empty: the comparison tests are skipped.")

qt_add_executable(tst_reference_partition tst_reference_partition.cpp)
target_link_libraries(tst_reference_partition PRIVATE tacet_fakepod Qt6::Test)
target_compile_definitions(tst_reference_partition PRIVATE
    TACETOS_REFERENCE_TOOLS_DIR="${TACETOS_REFERENCE_TOOLS_DIR}")

add_test(NAME tst_reference_partition COMMAND tst_reference_partition)

qt_add_executable(tst_installer_reference tst_installer_reference.cpp)
target_link_libraries(tst_installer_reference PRIVATE tacet_installer tacet_fakepod Qt6::Test)
target_compile_definitions(tst_installer_reference PRIVATE
    TACETOS_REFERENCE_TOOLS_DIR="${TACETOS_REFERENCE_TOOLS_DIR}")

add_test(NAME tst_installer_reference COMMAND tst_installer_reference)

# Both go through loop disks with sudo on the CI: never at the same time under ctest --parallel.
set_tests_properties(tst_reference_partition tst_installer_reference PROPERTIES
    RESOURCE_LOCK loop_disk)

# The generated parts of the Classic DFU image and the reference tool that builds
# images from the same programs (tests/reference/build-dfu-parts.sh). The same
# variable as src/installer. Without it the Classic comparison is skipped.
qt_add_executable(tst_dfu_reference tst_dfu_reference.cpp)
target_link_libraries(tst_dfu_reference PRIVATE tacet_installer Qt6::Test)
target_compile_definitions(tst_dfu_reference PRIVATE
    TACETOS_DFU_PARTS_DIR="${TACETOS_DFU_PARTS_DIR}")

add_test(NAME tst_dfu_reference COMMAND tst_dfu_reference)

# The music database written by our code against the one the reference tool writes, byte for
# byte (docs/specs/music-database.md section 14.2). The folder the tool writes into is read from
# firmware/base.lock here, so the name of the base is in no test file. Exit code 77 (no tool, no
# ffmpeg, not Linux) is reported by CTest as "skipped".
file(STRINGS "${PROJECT_SOURCE_DIR}/firmware/base.lock" TACETOS_REF_DATABASE_FOLDER_LINE
     REGEX "^REF_DATABASE_FOLDER=")
string(REGEX REPLACE "^REF_DATABASE_FOLDER=\"?([^\"]*)\"?$" "\\1" TACETOS_REF_DATABASE_FOLDER
       "${TACETOS_REF_DATABASE_FOLDER_LINE}")

qt_add_executable(tst_musicdb_reference tst_musicdb_reference.cpp)
target_link_libraries(tst_musicdb_reference PRIVATE tacet_musicdb tacet_library Qt6::Test)
target_compile_definitions(tst_musicdb_reference PRIVATE
    TACETOS_REFERENCE_TOOLS_DIR="${TACETOS_REFERENCE_TOOLS_DIR}"
    TACETOS_REF_DATABASE_FOLDER="${TACETOS_REF_DATABASE_FOLDER}")

add_test(NAME tst_musicdb_reference COMMAND tst_musicdb_reference)
set_tests_properties(tst_musicdb_reference PROPERTIES SKIP_RETURN_CODE 77)
