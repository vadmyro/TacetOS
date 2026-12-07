# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

qt_add_executable(tst_mainwindow tst_mainwindow.cpp)
target_link_libraries(tst_mainwindow PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_mainwindow COMMAND tst_mainwindow)
# No display needed: the tests also run on CI machines without a screen.
set_tests_properties(tst_mainwindow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The drawings are checked against the model list, read from the source tree.
qt_add_executable(tst_drawings tst_drawings.cpp)
target_link_libraries(tst_drawings PRIVATE tacetos_ui tacet_device Qt6::Svg Qt6::Test)
target_compile_definitions(tst_drawings PRIVATE
    TACETOS_MODELS_TOML="${PROJECT_SOURCE_DIR}/models/models.toml")

add_test(NAME tst_drawings COMMAND tst_drawings)

# The palettes and the style controller.
qt_add_executable(tst_style tst_style.cpp)
target_link_libraries(tst_style PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_style COMMAND tst_style)
set_tests_properties(tst_style PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The home screen and the card of an iPod, with entries written by hand.
qt_add_executable(tst_home tst_home.cpp)
target_link_libraries(tst_home PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_home COMMAND tst_home)
set_tests_properties(tst_home PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The colour of the drawing on the card, with the models of models.toml and fake serial numbers.
qt_add_executable(tst_cardcolour tst_cardcolour.cpp)
target_link_libraries(tst_cardcolour PRIVATE tacetos_ui Qt6::Test)
target_compile_definitions(tst_cardcolour PRIVATE
    TACETOS_MODELS_TOML="${PROJECT_SOURCE_DIR}/models/models.toml")

add_test(NAME tst_cardcolour COMMAND tst_cardcolour)
set_tests_properties(tst_cardcolour PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The home screen wired to the device code, with a fake source, clock and disk actions.
qt_add_executable(tst_home_wiring tst_home_wiring.cpp)
target_link_libraries(tst_home_wiring PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_home_wiring COMMAND tst_home_wiring)
set_tests_properties(tst_home_wiring PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The sync manager and the card, with a fake source, fake disk actions and a folder as the volume.
qt_add_executable(tst_syncmanager tst_syncmanager.cpp)
target_link_libraries(tst_syncmanager PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_syncmanager COMMAND tst_syncmanager)
set_tests_properties(tst_syncmanager PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The file tree of an iPod and its card, with a folder as the volume.
qt_add_executable(tst_files tst_files.cpp)
target_link_libraries(tst_files PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_files COMMAND tst_files)
set_tests_properties(tst_files PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The window of the install wizard, with a runner whose steps are made by the test.
qt_add_executable(tst_wizardwindow tst_wizardwindow.cpp)
target_link_libraries(tst_wizardwindow PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_wizardwindow COMMAND tst_wizardwindow)
# Alone: its waits of a few seconds on the pages fail on the Windows runners when the other
# window tests share the 4 cores with it.
set_tests_properties(tst_wizardwindow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    RUN_SERIAL TRUE)

# The page of the checks, with a runner whose step reads fake sources.
qt_add_executable(tst_diagnosepage tst_diagnosepage.cpp)
target_link_libraries(tst_diagnosepage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_diagnosepage COMMAND tst_diagnosepage)
set_tests_properties(tst_diagnosepage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The pages of the backup and of the restore, with a runner whose steps are made by the test.
qt_add_executable(tst_backuppage tst_backuppage.cpp)
target_link_libraries(tst_backuppage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_backuppage COMMAND tst_backuppage)
set_tests_properties(tst_backuppage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The page of the erase, with a runner whose steps are made by the test.
qt_add_executable(tst_formatpage tst_formatpage.cpp)
target_link_libraries(tst_formatpage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_formatpage COMMAND tst_formatpage)
set_tests_properties(tst_formatpage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The DFU guide, with a runner whose step plays recorded events and a fake clock.
qt_add_executable(tst_dfututorial tst_dfututorial.cpp)
target_link_libraries(tst_dfututorial PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_dfututorial COMMAND tst_dfututorial)
set_tests_properties(tst_dfututorial PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The install pages and the end page, with a runner whose steps are made by the test.
qt_add_executable(tst_installpage tst_installpage.cpp)
target_link_libraries(tst_installpage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_installpage COMMAND tst_installpage)
set_tests_properties(tst_installpage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The uninstall pages, with a runner whose steps are made by the test.
qt_add_executable(tst_uninstallpage tst_uninstallpage.cpp)
target_link_libraries(tst_uninstallpage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_uninstallpage COMMAND tst_uninstallpage)
set_tests_properties(tst_uninstallpage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The report page: the summary, Copy, Save and the journal, with a clipboard and a dialog made by the test.
qt_add_executable(tst_reportpage tst_reportpage.cpp)
target_link_libraries(tst_reportpage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_reportpage COMMAND tst_reportpage)
set_tests_properties(tst_reportpage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The window of the wizard over the real factory of steps: the Classic on the fake system layer
# and the fake iPod in DFU mode, the user is a test that clicks the pages.
qt_add_executable(tst_wizardwindow_e2e tst_wizardwindow_e2e.cpp
    ../wizard/testpackage.h ../wizard/testzip.h)
target_link_libraries(tst_wizardwindow_e2e PRIVATE
    tacetos_ui tacet_helper_core tacet_installer_testing Qt6::Test)
target_include_directories(tst_wizardwindow_e2e PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../device)

add_test(NAME tst_wizardwindow_e2e COMMAND tst_wizardwindow_e2e)
set_tests_properties(tst_wizardwindow_e2e PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Boot logo button of the card and its dialog, on a temporary folder as the iPod volume.
qt_add_executable(tst_bootlogodialog tst_bootlogodialog.cpp)
target_link_libraries(tst_bootlogodialog PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_bootlogodialog COMMAND tst_bootlogodialog)
set_tests_properties(tst_bootlogodialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Health window and the health part of the card, on the health fixtures and a temporary folder
# as the iPod volume.
qt_add_executable(tst_health tst_health.cpp)
target_link_libraries(tst_health PRIVATE tacetos_ui Qt6::Test)
target_compile_definitions(tst_health PRIVATE
    TACETOS_HEALTH_FIXTURES="${PROJECT_SOURCE_DIR}/tests/fixtures/health")

add_test(NAME tst_health COMMAND tst_health)
set_tests_properties(tst_health PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The main window with its sidebar and the pages of the library, on a data folder of the test.
qt_add_executable(tst_librarywindow tst_librarywindow.cpp)
target_link_libraries(tst_librarywindow PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_librarywindow COMMAND tst_librarywindow)
set_tests_properties(tst_librarywindow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The Rules page of the library, on a data folder and a library folder of the test.
qt_add_executable(tst_rulespage tst_rulespage.cpp)
target_link_libraries(tst_rulespage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_rulespage COMMAND tst_rulespage)
set_tests_properties(tst_rulespage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The list of the library: columns, order, search, filters, footer and the menu of a right click.
qt_add_executable(tst_librarylist tst_librarylist.cpp)
target_link_libraries(tst_librarylist PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_librarylist COMMAND tst_librarylist)
set_tests_properties(tst_librarylist PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The cover art of the library: pictures, thumbnails on disk and in memory, threads, the list.
qt_add_executable(tst_thumbnails tst_thumbnails.cpp)
target_link_libraries(tst_thumbnails PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_thumbnails COMMAND tst_thumbnails)
set_tests_properties(tst_thumbnails PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tag editor of the library (screens section 7), on copies of the extra set of the fake library.
qt_add_executable(tst_tageditor tst_tageditor.cpp)
target_link_libraries(tst_tageditor PRIVATE tacetos_ui Qt6::Test)
target_compile_definitions(tst_tageditor PRIVATE
    TACETOS_FIXTURES_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")

add_test(NAME tst_tageditor COMMAND tst_tageditor)
set_tests_properties(tst_tageditor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The To sort page of the library (screens section 8), on files the test writes itself.
qt_add_executable(tst_tosortpage tst_tosortpage.cpp)
target_link_libraries(tst_tosortpage PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_tosortpage COMMAND tst_tosortpage)
set_tests_properties(tst_tosortpage PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The playlists of the library: the section of the sidebar, the page, the menus, the import.
qt_add_executable(tst_playlistscreens tst_playlistscreens.cpp)
target_link_libraries(tst_playlistscreens PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_playlistscreens COMMAND tst_playlistscreens)
set_tests_properties(tst_playlistscreens PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The screens of the import (docs/specs/import.md section 21): the drop, the summary, Rules.
qt_add_executable(tst_importscreens tst_importscreens.cpp)
target_link_libraries(tst_importscreens PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_importscreens COMMAND tst_importscreens)
set_tests_properties(tst_importscreens PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The To find page (docs/specs/import.md section 21).
qt_add_executable(tst_findscreens tst_findscreens.cpp)
target_link_libraries(tst_findscreens PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_findscreens COMMAND tst_findscreens)
set_tests_properties(tst_findscreens PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The summary line, the space by type and the order of the buttons of the card (home-screen.md 11.2).
qt_add_executable(tst_cardspace tst_cardspace.cpp)
target_link_libraries(tst_cardspace PRIVATE tacetos_ui Qt6::Test)

add_test(NAME tst_cardspace COMMAND tst_cardspace)
set_tests_properties(tst_cardspace PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
