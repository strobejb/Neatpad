#
#	Neatpad's portable parts: the TextDocument core and its tests.
#
#	Visual Studio's Neatpad.sln builds the Win32 app. This builds what isn't
#	tied to one platform, on Windows and on Linux:
#
#		cmake -S . -B build/cmake
#		cmake --build build/cmake --config Release
#		ctest --test-dir build/cmake -C Release
#
#	The source lists repeat those in the .vcxproj files.
#
cmake_minimum_required(VERSION 3.16)

# The version is the Win32 app's too (resource.rc), which release.yml stamps
# from the tag
project(Neatpad VERSION 1.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # As the Visual Studio projects build: warning level 3, Unicode
    add_compile_options(/W3)
    add_compile_definitions(UNICODE _UNICODE)
endif()

# Storage and the text model
add_library(TextDocument STATIC
    src/TextDocument/SaveFile.cpp
    src/TextDocument/sequence.cpp
    src/TextDocument/sequence_buf.cpp
    src/TextDocument/sequence_chars.cpp
    src/TextDocument/sequence_diff.cpp
    src/TextDocument/sequence_lines.cpp
    src/TextDocument/sequence_state.cpp
    src/TextDocument/TextDocument.cpp
    src/TextDocument/TextDocumentCoord.cpp
    src/TextDocument/TextDocumentFind.cpp
    src/TextDocument/TextRegex.cpp
    src/TextDocument/Unicode.c
)

target_include_directories(TextDocument PUBLIC src/TextDocument)

# Finding a folder's files by name, and searching them: portable, for the
# apps' Go to File and Find in Files
# How a file says it's laid out: its indentation and line breaks
add_library(TextConfig STATIC
    src/TextConfig/TextConfig.cpp
    src/TextConfig/EditorConfig.cpp
)

target_link_libraries(TextConfig PUBLIC TextDocument)

add_library(FileSearch STATIC
    src/FileSearch/FileFinder.cpp
    src/FileSearch/FileSearch.cpp
)

target_include_directories(FileSearch PUBLIC src/FileSearch)

# The TextView engine: the editor, without its platform's window
add_library(TextViewEngine STATIC
    src/TextView/TextView.cpp
    src/TextView/TextViewClipboard.cpp
    src/TextView/TextViewFile.cpp
    src/TextView/TextViewFilter.cpp
    src/TextView/TextViewFont.cpp
    src/TextView/TextViewKeyInput.cpp
    src/TextView/TextViewKeyNav.cpp
    src/TextView/TextViewMouse.cpp
    src/TextView/TextViewPaint.cpp
    src/TextView/TextViewRecovery.cpp
    src/TextView/TextViewScroll.cpp
    src/TextView/TextViewSyntax.cpp
    src/TextView/BracketMatcher.cpp
    src/TextView/TextFormatter.cpp
    src/TextView/TextViewPaintWhitespace.cpp
    src/TextView/SyntaxLexer.cpp
    src/TextView/SyntaxParser.cpp
    src/TextView/TextPalette.cpp
)

target_link_libraries(TextViewEngine PUBLIC TextDocument TextConfig)

# The GTK view, NeatpadTextView, and a window to try it in: where GTK 4 is
find_package(PkgConfig QUIET)

if(PkgConfig_FOUND)
    pkg_check_modules(GTK4 IMPORTED_TARGET gtk4)
    pkg_check_modules(ADWAITA IMPORTED_TARGET libadwaita-1)
endif()

if(GTK4_FOUND)
    # the built-in palettes, compiled into the view
    find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
    set(NEATPAD_PALETTES ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/palettes)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/palettes-resources.c
        COMMAND ${GLIB_COMPILE_RESOURCES} --generate-source --manual-register --c-name neatpad_palettes
                --sourcedir=${NEATPAD_PALETTES} --target=${CMAKE_CURRENT_BINARY_DIR}/palettes-resources.c
                ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/gtk/palettes.gresource.xml
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/gtk/palettes.gresource.xml ${NEATPAD_PALETTES}/adwaita.palette
                ${NEATPAD_PALETTES}/classic.palette ${NEATPAD_PALETTES}/solarized.palette
                ${NEATPAD_PALETTES}/github.palette ${NEATPAD_PALETTES}/catch22.palette
                ${NEATPAD_PALETTES}/moondial.palette ${NEATPAD_PALETTES}/turbocxx.palette)

    add_library(TextViewGtk STATIC
        src/TextView/gtk/GtkCanvas.cpp
        src/TextView/gtk/NeatpadTextView.cpp
        src/TextView/gtk/PangoTextLayout.cpp
        src/TextView/gtk/TextViewGtk.cpp
        ${CMAKE_CURRENT_BINARY_DIR}/palettes-resources.c
    )

    target_include_directories(TextViewGtk PUBLIC src/TextView/gtk)
    target_link_libraries(TextViewGtk PUBLIC TextViewEngine PkgConfig::GTK4)

    add_executable(textview-demo tests/gtk/textview_demo.c)
    target_link_libraries(textview-demo PRIVATE TextViewGtk)

    # These need a display: without one they're skipped
    add_executable(GtkTests tests/gtk/gtk_tests.cpp tests/test_helpers.cpp src/Neatpad/gtk/recovery.c)
    target_link_libraries(GtkTests PRIVATE TextViewGtk)

    # The app, where libadwaita is too
    if(ADWAITA_FOUND)
        # its icons and Keyboard Shortcuts, compiled in as a GResource
        set(NEATPAD_GTK ${CMAKE_CURRENT_SOURCE_DIR}/src/Neatpad/gtk)
        add_custom_command(
            OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/neatpad-resources.c
            COMMAND ${GLIB_COMPILE_RESOURCES} --generate-source --sourcedir=${NEATPAD_GTK}
                    --sourcedir=${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax
                    --target=${CMAKE_CURRENT_BINARY_DIR}/neatpad-resources.c ${NEATPAD_GTK}/neatpad.gresource.xml
            DEPENDS ${NEATPAD_GTK}/neatpad.gresource.xml ${NEATPAD_GTK}/icons/neatpad-highlight-symbolic.svg
                    ${NEATPAD_GTK}/icons/neatpad-filter-symbolic.svg
                    ${NEATPAD_GTK}/icons/neatpad-both-styles-symbolic.svg
                    ${NEATPAD_GTK}/icons/neatpad-regex-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/help-about-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/text-x-generic-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/folder-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/folder-open-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/sidebar-show-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/document-edit-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/edit-find-replace-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/format-text-bold-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/format-text-italic-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/weather-clear-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/weather-clear-night-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/color-select-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/edit-clear-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/user-trash-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/edit-find-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/emblem-system-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/go-down-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/go-next-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/go-previous-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/go-up-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/list-add-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/list-remove-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/object-select-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/open-menu-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/pan-down-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/pan-end-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/pan-start-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/pan-up-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/system-search-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/value-decrease-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/value-increase-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/view-more-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/window-close-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/window-maximize-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/window-minimize-symbolic.svg
                    ${NEATPAD_GTK}/icons/adwaita/window-restore-symbolic.svg
                    ${NEATPAD_GTK}/icons/neatpad-gnome.svg ${NEATPAD_GTK}/shortcuts-dialog.ui
                    ${NEATPAD_GTK}/macos.css ${NEATPAD_GTK}/macos-base.css
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/c.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/log.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/markdown.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/java.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/javascript.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/html.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/css.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/scss.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/ini.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/toml.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/yaml.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/json.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/typescript.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/wat.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/rust.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/python.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/shell.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/strata.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/csharp.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/diff.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/cmake.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/makefile.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/gitignore.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/asm.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/sql.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/dockerfile.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/go.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/lua.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/plantuml.syntax
                    ${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax/mermaid.syntax)

        add_executable(neatpad src/Neatpad/gtk/neatpad.c src/Neatpad/gtk/window.c src/Neatpad/gtk/files.c
                               src/Neatpad/gtk/banner.c src/Neatpad/gtk/recent.c src/Neatpad/gtk/search.c src/Neatpad/gtk/searchfiles.c
                               src/Neatpad/gtk/format.c
                               src/Neatpad/gtk/statusbar.c src/Neatpad/gtk/info.c
                               src/Neatpad/gtk/appearance.c src/Neatpad/gtk/syntax.c src/Neatpad/gtk/palette.c
                               src/Neatpad/gtk/palette-editor.c
                               src/Neatpad/gtk/preferences.c src/Neatpad/gtk/sidebar.c src/Neatpad/gtk/recovery.c
                               ${CMAKE_CURRENT_BINARY_DIR}/neatpad-resources.c)
        target_link_libraries(neatpad PRIVATE TextViewGtk FileSearch PkgConfig::ADWAITA)
        target_compile_definitions(neatpad PRIVATE NEATPAD_VERSION="${PROJECT_VERSION}")

        # what it needs of AppKit on macOS, and Neatpad.app round it, with its
        # icon (scripts/make-icns.py makes it from the GNOME one):
        #	cmake --install build --prefix /Applications
        if(APPLE)
            enable_language(OBJC)
            target_sources(neatpad PRIVATE src/Neatpad/gtk/macos.m src/Neatpad/gtk/macos/Neatpad.icns)
            target_link_libraries(neatpad PRIVATE "-framework AppKit")
            set_source_files_properties(src/Neatpad/gtk/macos/Neatpad.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
            set_target_properties(neatpad PROPERTIES
                                  MACOSX_BUNDLE TRUE
                                  OUTPUT_NAME Neatpad
                                  MACOSX_BUNDLE_INFO_PLIST ${NEATPAD_GTK}/macos/Info.plist.in)
        endif()

        # Installed as a desktop app, named for its ID as GNOME matches windows by it:
        #	cmake --install build --prefix ~/.local
        include(GNUInstallDirs)
        install(TARGETS neatpad RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)

        # its desktop entry, AppStream data and icon, for the desktops that read them
        if(NOT APPLE)
            install(FILES ${NEATPAD_GTK}/net.catch22.Neatpad.desktop
                    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
            install(FILES ${NEATPAD_GTK}/net.catch22.Neatpad.metainfo.xml
                    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
            install(FILES ${NEATPAD_GTK}/icons/neatpad-gnome.svg
                    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
                    RENAME net.catch22.Neatpad.svg)
        endif()
    endif()
endif()

# The portable tests: the sequence, line and character indexes, TextDocument,
# and the TextView engine with a fake host
add_executable(CoreTests
    tests/main.cpp
    tests/test_helpers.cpp
    tests/sequence_tests.cpp
    tests/line_tests.cpp
    tests/char_tests.cpp
    tests/document_tests.cpp
    tests/engine_tests.cpp
    tests/syntax_tests.cpp
    tests/palette_tests.cpp
    tests/formatter_tests.cpp
    tests/textconfig_tests.cpp
    tests/filefinder_tests.cpp
    tests/filesearch_tests.cpp
)

target_link_libraries(CoreTests PRIVATE TextDocument TextViewEngine FileSearch)
# the syntax definitions and palettes Neatpad has, for the tests to read
target_compile_definitions(CoreTests PRIVATE NEATPAD_SYNTAX_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/syntax"
                                             NEATPAD_PALETTE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/TextView/palettes")

enable_testing()
add_test(NAME CoreTests COMMAND CoreTests)

if(GTK4_FOUND)
    add_test(NAME GtkTests COMMAND GtkTests)
    set_tests_properties(GtkTests PROPERTIES SKIP_RETURN_CODE 77)
endif()

# The desktop entry and the AppStream data, where the tools to check them are
if(ADWAITA_FOUND)
    find_program(DESKTOP_FILE_VALIDATE desktop-file-validate)
    find_program(APPSTREAMCLI appstreamcli)

    if(DESKTOP_FILE_VALIDATE)
        add_test(NAME DesktopFile COMMAND ${DESKTOP_FILE_VALIDATE} ${NEATPAD_GTK}/net.catch22.Neatpad.desktop)
    endif()

    if(APPSTREAMCLI)
        add_test(NAME AppStream COMMAND ${APPSTREAMCLI} validate --no-net ${NEATPAD_GTK}/net.catch22.Neatpad.metainfo.xml)
    endif()
endif()
