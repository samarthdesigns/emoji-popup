cmake_minimum_required(VERSION 3.21)
project(emoji-popup VERSION 1.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
if(APPLE)
    enable_language(OBJCXX)
endif()

find_package(Qt6 6.9 REQUIRED COMPONENTS Gui Quick QuickControls2 Network)

# ---- shared Rust core (AI, keys, history, word list) ----
set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/core)
if(WIN32)
    set(_core_name emoji_core.lib)
else()
    set(_core_name libemoji_core.a)
endif()
# CI builds the core itself (macOS: a universal arm64 + x86_64 library) and passes EMOJI_CORE_LIB.
set(EMOJI_CORE_LIB "" CACHE FILEPATH "Prebuilt Rust core library")
if(EMOJI_CORE_LIB)
    set(CORE_LIB ${EMOJI_CORE_LIB})
    add_custom_target(emoji_core)
else()
    find_program(CARGO cargo HINTS $ENV{HOME}/.cargo/bin REQUIRED)
    set(CORE_LIB ${CORE_DIR}/target/release/${_core_name})
    file(GLOB CORE_SRC ${CORE_DIR}/src/*.rs)
    add_custom_command(OUTPUT ${CORE_LIB}
        COMMAND ${CARGO} build --release
        WORKING_DIRECTORY ${CORE_DIR}
        DEPENDS ${CORE_SRC} ${CORE_DIR}/Cargo.toml ${CORE_DIR}/data/words.tsv
        COMMENT "Building Rust core")
    add_custom_target(emoji_core DEPENDS ${CORE_LIB})
endif()

set(APP_SRC app/main.cpp app/platform.h app/core.h platform/common/instance.h platform/common/clipcopy.h)

if(WIN32)
    set(ICON_ICO ${CMAKE_CURRENT_SOURCE_DIR}/packaging/emoji-popup.ico)
    configure_file(platform/windows/emoji-popup.rc.in ${CMAKE_CURRENT_BINARY_DIR}/emoji-popup.rc @ONLY)
    qt_add_executable(emoji-popup WIN32 ${APP_SRC} platform/windows/windows.cpp ${CMAKE_CURRENT_BINARY_DIR}/emoji-popup.rc)
    target_link_libraries(emoji-popup PRIVATE ${CORE_LIB}
        user32 ws2_32 userenv ntdll bcrypt advapi32 crypt32 secur32 ncrypt ole32 oleaut32 shell32 dwmapi synchronization)
    set_target_properties(emoji-popup PROPERTIES OUTPUT_NAME "EmojiPopup")
    target_link_libraries(emoji-popup PRIVATE Qt6::Network)
    target_compile_definitions(emoji-popup PRIVATE UNICODE _UNICODE)
elseif(APPLE)
    set(ICON ${CMAKE_CURRENT_SOURCE_DIR}/packaging/emoji-popup.icns)
    set_source_files_properties(${ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    qt_add_executable(emoji-popup MACOSX_BUNDLE ${APP_SRC} platform/macos/macos.mm ${ICON})
    set_source_files_properties(platform/macos/macos.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(emoji-popup PRIVATE Qt6::Network)
    set_target_properties(emoji-popup PROPERTIES
        OUTPUT_NAME "Emoji Popup"
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/platform/macos/Info.plist.in
        MACOSX_BUNDLE_GUI_IDENTIFIER dev.emojipopup.app
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})
    target_link_libraries(emoji-popup PRIVATE ${CORE_LIB}
        "-framework AppKit" "-framework Carbon" "-framework ApplicationServices"
        "-framework Security" "-framework CoreFoundation" "-framework SystemConfiguration")
else()
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    find_package(KF6WindowSystem REQUIRED)
    find_package(LayerShellQt REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(ATSPI REQUIRED IMPORTED_TARGET atspi-2 gobject-2.0 glib-2.0)
    pkg_check_modules(DBUS1 REQUIRED IMPORTED_TARGET dbus-1)
    qt_add_executable(emoji-popup ${APP_SRC}
        platform/linux/linux.cpp platform/linux/hotkey.cpp platform/linux/hotkey.h
        platform/linux/paster.cpp platform/linux/paster.h platform/linux/focus.cpp platform/linux/focus.h)
    target_link_libraries(emoji-popup PRIVATE Qt6::DBus KF6::WindowSystem LayerShellQt::Interface
        PkgConfig::ATSPI ${CORE_LIB} PkgConfig::DBUS1 pthread dl m)
    include(GNUInstallDirs)
    install(TARGETS emoji-popup RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/emoji-popup.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/emoji-popup.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
    install(FILES LICENSE THIRD_PARTY.md DESTINATION ${CMAKE_INSTALL_DOCDIR})

    set(CPACK_GENERATOR RPM)
    set(CPACK_PACKAGE_NAME emoji-popup)
    set(CPACK_PACKAGE_VENDOR "Samarth Nayyar")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Three emoji suggestions for whatever you're typing, one shortcut away")
    set(CPACK_RPM_PACKAGE_LICENSE MIT)
    set(CPACK_RPM_PACKAGE_URL "https://github.com/samarthdesigns/emoji-popup")
    set(CPACK_RPM_PACKAGE_REQUIRES "wl-clipboard, qt6-qtdeclarative, layer-shell-qt, kf6-kwindowsystem, at-spi2-core")
    set(CPACK_RPM_PACKAGE_SUGGESTS "qqc2-desktop-style")
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/share/icons /usr/share/icons/hicolor
        /usr/share/icons/hicolor/256x256 /usr/share/icons/hicolor/256x256/apps)
    include(CPack)
endif()

add_dependencies(emoji-popup emoji_core)
target_include_directories(emoji-popup PRIVATE app)
target_link_libraries(emoji-popup PRIVATE Qt6::Gui Qt6::Quick Qt6::QuickControls2)
qt_add_resources(emoji-popup ui
    PREFIX /
    FILES ui/EmojiPopup.qml ui/EmojiTile.qml app/qml/Host.qml app/qml/Settings.qml app/qml/Setup.qml
          packaging/emoji-popup.png)
