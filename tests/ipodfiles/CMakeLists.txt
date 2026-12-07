# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The file tree without its screens (docs/specs/ipod-files.md section 13), on a temporary folder.
foreach(name checks library run)
    qt_add_executable(tst_ipodfiles_${name} tst_ipodfiles_${name}.cpp fakevolume.h)
    target_link_libraries(tst_ipodfiles_${name} PRIVATE tacet_ipodfiles Qt6::Test)
    add_test(NAME tst_ipodfiles_${name} COMMAND tst_ipodfiles_${name})
endforeach()
