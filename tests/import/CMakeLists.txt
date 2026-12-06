# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# docs/specs/import.md section 21.
foreach(name sources zip duplicates settings run watched)
    qt_add_executable(tst_import_${name} tst_import_${name}.cpp zipmaker.h)
    target_link_libraries(tst_import_${name} PRIVATE tacet_import Qt6::Test)
    add_test(NAME tst_import_${name} COMMAND tst_import_${name})
endforeach()

foreach(name lists finding listskept)
    qt_add_executable(tst_import_${name} tst_import_${name}.cpp)
    target_link_libraries(tst_import_${name} PRIVATE tacet_import Qt6::Test)
    add_test(NAME tst_import_${name} COMMAND tst_import_${name})
endforeach()
