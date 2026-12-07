# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro

# The window code lives in a library so the tests can link against it.
qt_add_library(tacetos_ui STATIC
    mainwindow.cpp
    mainwindow.h
    import/dropframe.cpp
    import/dropframe.h
    import/findpage.cpp
    import/findpage.h
    import/importsettingsview.cpp
    import/importsettingsview.h
    import/importsummary.cpp
    import/importsummary.h
    library/librarycontroller.cpp
    library/librarycontroller.h
    library/libraryempty.cpp
    library/libraryempty.h
    library/libraryframe.cpp
    library/libraryframe.h
    library/artisttablemodel.cpp
    library/artisttablemodel.h
    library/rulespage.cpp
    library/tosortpage.cpp
    library/tosortpage.h
    library/rulespage.h
    library/tageditor.cpp
    library/tageditor.h
    library/thumbnails.cpp
    library/thumbnails.h
    library/trackmodel.cpp
    library/trackmodel.h
    library/librarypage.cpp
    library/librarypage.h
    library/librarysidebar.cpp
    library/librarysidebar.h
    playlists/importdialog.cpp
    playlists/importdialog.h
    playlists/playlistpage.cpp
    playlists/playlistpage.h
    playlists/playlistsection.cpp
    playlists/playlistsection.h
    playlists/ruleseditor.cpp
    playlists/ruleseditor.h
    home/bootlogodialog.cpp
    home/bootlogodialog.h
    home/drawingcolour.cpp
    home/drawingcolour.h
    home/healthwatcher.cpp
    home/healthwatcher.h
    home/healthwindow.cpp
    home/healthwindow.h
    home/homeaction.h
    home/homescreen.cpp
    home/homescreen.h
    home/ipodcard.cpp
    home/ipodcard.h
    home/spacebar.cpp
    home/spacebar.h
    home/updatewatcher.cpp
    home/updatewatcher.h
    ipodfiles/filesmanager.cpp
    ipodfiles/filesmanager.h
    ipodfiles/filesmodel.cpp
    ipodfiles/filesmodel.h
    ipodfiles/fileswindow.cpp
    ipodfiles/fileswindow.h
    sync/syncmanager.cpp
    sync/syncmanager.h
    sync/syncoffer.h
    sync/syncwindow.cpp
    sync/syncwindow.h
    wizard/backuppage.cpp
    wizard/backuppage.h
    wizard/bigprogresspage.cpp
    wizard/bigprogresspage.h
    wizard/diagnosepage.cpp
    wizard/diagnosepage.h
    wizard/dfututorial.cpp
    wizard/dfututorial.h
    wizard/donepage.cpp
    wizard/donepage.h
    wizard/formatpage.cpp
    wizard/formatpage.h
    wizard/installpage.cpp
    wizard/installpage.h
    wizard/reportpage.cpp
    wizard/reportpage.h
    wizard/restorepage.cpp
    wizard/restorepage.h
    wizard/uninstallpage.cpp
    wizard/uninstallpage.h
    wizard/wizardlauncher.cpp
    wizard/wizardlauncher.h
    wizard/wizardmanager.cpp
    wizard/wizardmanager.h
    wizard/wizardwindow.cpp
    wizard/wizardwindow.h
    style/appfont.cpp
    style/appfont.h
    style/appicon.cpp
    style/appicon.h
    style/palette.cpp
    style/palette.h
    style/stylecontroller.cpp
    style/stylecontroller.h
)
target_include_directories(tacetos_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(tacetos_ui PUBLIC TACETOS_VERSION="${PROJECT_VERSION}")
target_link_libraries(tacetos_ui PUBLIC Qt6::Widgets Qt6::Svg tacet_device tacet_journal tacet_wizard
    tacet_update tacet_bootlogo tacet_health tacet_library tacet_sync
    tacet_playlists tacet_import tacet_ipodfiles)

# The drawings of the models, read as :/models/<id>.svg (resources/models/README.md).
qt_add_resources(tacetos_ui drawings
    PREFIX /models
    BASE resources/models
    FILES
        resources/models/classic-6g.svg
        resources/models/generic.svg
        resources/models/ipod-1g2g.svg
        resources/models/ipod-3g.svg
        resources/models/ipod-4g.svg
        resources/models/ipod-color.svg
        resources/models/ipod-video.svg
        resources/models/mini-1g.svg
        resources/models/mini-2g.svg
        resources/models/nano-1g.svg
        resources/models/nano-2g.svg
)

# The drawing of the wheel for the DFU guide, read as :/dfu/wheel.svg (screens section 6.1).
qt_add_resources(tacetos_ui dfudrawing
    PREFIX /dfu
    BASE resources/dfu
    FILES resources/dfu/wheel.svg
)

# The banners of the TacetOS logo, read as :/logo/banner-dark.png and :/logo/banner-light.png
# for the preview of the boot logo and the big progress page (boot screen sections 8.2 and 10.2).
set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/docs/assets/logo/banner-dark.png" PROPERTIES QT_RESOURCE_ALIAS banner-dark.png)
set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/docs/assets/logo/banner-light.png" PROPERTIES QT_RESOURCE_ALIAS banner-light.png)
qt_add_resources(tacetos_ui logobanners
    PREFIX /logo
    FILES
        "${PROJECT_SOURCE_DIR}/docs/assets/logo/banner-dark.png"
        "${PROJECT_SOURCE_DIR}/docs/assets/logo/banner-light.png"
)

# The list of the models, read as :/data/models.toml: the app never looks in the source tree.
set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/models/models.toml" PROPERTIES QT_RESOURCE_ALIAS models.toml)
qt_add_resources(tacetos_ui modellist
    PREFIX /data
    FILES "${PROJECT_SOURCE_DIR}/models/models.toml"
)

# The marks of the logo for the header and the empty state, read as :/logo/<name>.svg. They
# stay in docs/assets/logo; the alias gives them a short name in the resources.
set(TACETOS_LOGO_DIR "${PROJECT_SOURCE_DIR}/docs/assets/logo")
set_source_files_properties(
    "${TACETOS_LOGO_DIR}/mark.svg" PROPERTIES QT_RESOURCE_ALIAS mark.svg)
set_source_files_properties(
    "${TACETOS_LOGO_DIR}/mark-white.svg" PROPERTIES QT_RESOURCE_ALIAS mark-white.svg)
# The icon of the app (window, task bar): the drawing, and a picture as a fallback.
set_source_files_properties(
    "${TACETOS_LOGO_DIR}/icon.svg" PROPERTIES QT_RESOURCE_ALIAS icon.svg)
set_source_files_properties(
    "${TACETOS_LOGO_DIR}/icon-512.png" PROPERTIES QT_RESOURCE_ALIAS icon-512.png)
qt_add_resources(tacetos_ui logo
    PREFIX /logo
    FILES
        "${TACETOS_LOGO_DIR}/mark.svg"
        "${TACETOS_LOGO_DIR}/mark-white.svg"
        "${TACETOS_LOGO_DIR}/icon.svg"
        "${TACETOS_LOGO_DIR}/icon-512.png"
)

# The font of the app (docs/specs/home-screen.md section 8). The file never enters the
# repository: it comes from the system, or from a download of a fixed version when asked to.
option(TACETOS_FETCH_FONT "Download Adwaita Sans at configure time when the system has none" OFF)
set(TACETOS_FONT_NAME AdwaitaSans-Regular.ttf)
find_file(TACETOS_FONT_FILE ${TACETOS_FONT_NAME}
    PATHS
        /usr/share/fonts/adwaita-sans-fonts
        /usr/share/fonts/adwaita-sans
        /usr/share/fonts/truetype/adwaita-sans
        /usr/share/fonts/truetype
        /usr/share/fonts/opentype
        /usr/local/share/fonts
        /Library/Fonts
        "$ENV{HOME}/.local/share/fonts"
        "$ENV{HOME}/Library/Fonts"
    NO_DEFAULT_PATH)
if(NOT TACETOS_FONT_FILE AND TACETOS_FETCH_FONT)
    set(TACETOS_FONT_DOWNLOAD "${CMAKE_BINARY_DIR}/fonts/${TACETOS_FONT_NAME}")
    # The network of a CI machine fails now and then: three tries, then the app builds with the
    # font of the system, as it does when the option is off.
    set(TACETOS_FONT_SHA256 8381c33b9a44f066f2b99dba3d416a2342891e28c956a35dfd8d16ee2987e6d4)
    foreach(try RANGE 1 3)
        if(EXISTS "${TACETOS_FONT_DOWNLOAD}")
            break()
        endif()
        file(DOWNLOAD
            https://raw.githubusercontent.com/GNOME/adwaita-fonts/50.0/sans/${TACETOS_FONT_NAME}
            "${TACETOS_FONT_DOWNLOAD}.part"
            STATUS TACETOS_FONT_STATUS)
        list(GET TACETOS_FONT_STATUS 0 TACETOS_FONT_CODE)
        if(TACETOS_FONT_CODE EQUAL 0)
            file(SHA256 "${TACETOS_FONT_DOWNLOAD}.part" TACETOS_FONT_SUM)
            if(TACETOS_FONT_SUM STREQUAL TACETOS_FONT_SHA256)
                file(RENAME "${TACETOS_FONT_DOWNLOAD}.part" "${TACETOS_FONT_DOWNLOAD}")
                break()
            endif()
            set(TACETOS_FONT_STATUS "wrong sha256 ${TACETOS_FONT_SUM}")
        endif()
        file(REMOVE "${TACETOS_FONT_DOWNLOAD}.part")
        message(WARNING "Font download, try ${try} of 3: ${TACETOS_FONT_STATUS}")
        if(try LESS 3)
            execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 5)
        endif()
    endforeach()
    if(EXISTS "${TACETOS_FONT_DOWNLOAD}")
        set(TACETOS_FONT_FILE "${TACETOS_FONT_DOWNLOAD}")
    endif()
endif()
if(TACETOS_FONT_FILE)
    message(STATUS "Font: ${TACETOS_FONT_FILE}")
    get_filename_component(TACETOS_FONT_DIR "${TACETOS_FONT_FILE}" DIRECTORY)
    qt_add_resources(tacetos_ui font
        PREFIX /fonts
        BASE "${TACETOS_FONT_DIR}"
        FILES "${TACETOS_FONT_FILE}"
    )
    target_compile_definitions(tacetos_ui PUBLIC TACETOS_HAS_FONT)
else()
    message(STATUS "Font: ${TACETOS_FONT_NAME} not found, the app will use the font of the system")
endif()

qt_add_executable(tacetos
    main.cpp
)
target_link_libraries(tacetos PRIVATE tacetos_ui)
set_target_properties(tacetos PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME "TacetOS"
)

# The app looks for the helper next to its own executable only (helper.md
# section 2.3), so every build puts the helper of the same build there.
add_dependencies(tacetos tacet-helper)
add_custom_command(TARGET tacetos POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:tacet-helper>
        $<TARGET_FILE_DIR:tacetos>/$<TARGET_FILE_NAME:tacet-helper>
    COMMENT "Copying tacet-helper next to tacetos"
)

# The launcher entry and the icon for the desktop of Linux. Nothing is installed by the build:
# only `cmake --install` puts them in place.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(GNUInstallDirs)
    install(FILES io.github.vadmyro.TacetOS.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES "${TACETOS_LOGO_DIR}/icon.svg"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME io.github.vadmyro.TacetOS.svg)
endif()
