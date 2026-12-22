cmake_minimum_required(VERSION 3.21)
project(linux-keyboards VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2 Widgets Gui Qml Svg ShaderTools Network)

# Xcode 26 / macOS 26 SDK removed the deprecated AGL framework still referenced by Qt 6.8's WrapOpenGL
if(APPLE)
    foreach(_qt_target WrapOpenGL::WrapOpenGL Qt6::Gui Qt6::OpenGL)
        if(TARGET ${_qt_target})
            get_target_property(_libs ${_qt_target} INTERFACE_LINK_LIBRARIES)
            if(_libs)
                string(REPLACE "-framework;AGL" "" _libs "${_libs}")
                list(FILTER _libs EXCLUDE REGEX "^-framework AGL$|^AGL$|^.*/AGL\\.framework$|^$")
                set_target_properties(${_qt_target} PROPERTIES INTERFACE_LINK_LIBRARIES "${_libs}")
            endif()
        endif()
    endforeach()
endif()

# Cross-platform HIDAPI discovery (hidapi-hidraw on Linux, standard hidapi on Windows/macOS)
find_package(hidapi QUIET)
if(TARGET hidapi::hidapi)
    set(LK_HIDAPI_TARGET hidapi::hidapi)
else()
    find_package(PkgConfig REQUIRED)
    if(UNIX AND NOT APPLE)
        pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)
    else()
        pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi)
    endif()
    set(LK_HIDAPI_TARGET PkgConfig::HIDAPI)
endif()

set(BACKEND_SOURCES
    src/bridge.h src/bridge.cpp
    src/theme_manager.h src/theme_manager.cpp
    src/system_palette.h src/system_palette.cpp
    src/hid_lock.h src/hid_lock.cpp
    src/device_discovery.h src/device_discovery.cpp
    src/cli.h src/cli.cpp
    src/keyboard_device.h
    src/preset_loader.h src/preset_loader.cpp
    src/definition_fetcher.h src/definition_fetcher.cpp
    src/backend_process.h src/backend_process.cpp
    src/backend_via.h src/backend_via.cpp
    src/art_pack.h src/art_pack.cpp
    src/profile_store.h src/profile_store.cpp
    src/effect_preview.h src/effect_preview.cpp
    src/preset_lab.h src/preset_lab.cpp
)
set(CORE_SOURCES src/main.cpp ${BACKEND_SOURCES})

# files that go into the binary: QML, data, art textures
set(APP_QML
    qml/Main.qml
    qml/ArtKeyboard.qml
    qml/GenericKeyboard.qml
    qml/PresetLabDialog.qml
    qml/dialogs/SaveProfileDialog.qml
    qml/dialogs/SpecsDialog.qml
    qml/dialogs/SettingsDialog.qml
    qml/dialogs/DriverInstallDialog.qml
    qml/dialogs/RequestSupportDialog.qml
    qml/tabs/ActuationTab.qml
    qml/tabs/DeviceTab.qml
    qml/tabs/KeymapTab.qml
)
set(APP_DATA
    resources/icons/org.linuxkeyboards.LinuxKeyboards.svg
    resources/build_art.py
    resources/themes/win9x.json
    resources/themes/win10-dark.json
    resources/themes/win10-light.json
    resources/themes/win11-light.json
    resources/themes/win11-dark.json
    resources/themes/catppuccin-mocha.json
    resources/themes/catppuccin-latte.json
    resources/themes/dracula.json
    resources/themes/nord.json
    resources/themes/kuroi.json
    resources/themes/gruvbox-dark.json
)

# shared helper: add the qrc resources and the compiled keyboard shader to a target
function(lk_add_resources target)
    qt_add_resources(${target} "${target}_qml" PREFIX "/"
        BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${APP_QML})
    qt_add_resources(${target} "${target}_data" PREFIX "/"
        BASE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${APP_DATA})
    qt_add_shaders(${target} "${target}_shaders" PREFIX "/"
        GLSL "100 es,120,150,330" HLSL 50 MSL 12
        BASE "${CMAKE_CURRENT_SOURCE_DIR}"
        FILES shaders/art.frag)
endfunction()

qt_add_executable(linux-keyboards ${CORE_SOURCES})
if(WIN32)
    set_target_properties(linux-keyboards PROPERTIES WIN32_EXECUTABLE TRUE)
elseif(APPLE)
    set_target_properties(linux-keyboards PROPERTIES MACOSX_BUNDLE TRUE)
endif()
target_link_libraries(linux-keyboards PRIVATE
    Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg Qt6::Network
    ${LK_HIDAPI_TARGET}
)
lk_add_resources(linux-keyboards)

include(GNUInstallDirs)

install(TARGETS linux-keyboards
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    BUNDLE DESTINATION .
)
if(UNIX AND NOT APPLE)
    install(FILES resources/packaging/org.linuxkeyboards.LinuxKeyboards.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/packaging/org.linuxkeyboards.LinuxKeyboards.metainfo.xml
            DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES resources/icons/org.linuxkeyboards.LinuxKeyboards.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(FILES resources/icons/org.linuxkeyboards.LinuxKeyboards.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
    install(FILES resources/packaging/70-linux-keyboards.rules
            DESTINATION lib/udev/rules.d)
endif()

# Native Linux package generation via CPack (DEB / RPM)
if(UNIX AND NOT APPLE)
    set(CPACK_PACKAGE_NAME "linux-keyboards")
    set(CPACK_PACKAGE_VENDOR "Linux Keyboards")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Native Linux keyboard lighting, keymap, and hall-effect studio")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/hireri/linux-keyboards")
    set(CPACK_PACKAGE_CONTACT "hireri <187438434+hireri@users.noreply.github.com>")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_STRIP_FILES ON)

    # Debian / Ubuntu (.deb)
    set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_DEPENDS
        "qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-dialogs, qml6-module-qtquick-window, qt6-svg-plugins")
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-wayland, qt6ct")
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${CMAKE_CURRENT_SOURCE_DIR}/resources/packaging/postinst")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

    # Fedora / openSUSE (.rpm)
    set(CPACK_RPM_PACKAGE_LICENSE "MIT")
    set(CPACK_RPM_PACKAGE_GROUP "Applications/System")
    set(CPACK_RPM_PACKAGE_REQUIRES "qt6-qtdeclarative, qt6-qtsvg, hidapi")
    set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/resources/packaging/postinst")
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
        "/usr/lib"
        "/usr/lib/udev"
        "/usr/lib/udev/rules.d"
        "/usr/share/applications"
        "/usr/share/icons"
        "/usr/share/icons/hicolor"
        "/usr/share/icons/hicolor/scalable"
        "/usr/share/icons/hicolor/scalable/apps"
        "/usr/share/icons/hicolor/256x256"
        "/usr/share/icons/hicolor/256x256/apps"
        "/usr/share/metainfo")
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)

    include(CPack)
endif()

# dev tools: ui-shot renders the UI offscreen into PNGs, bench measures startup (not installed)
option(LINUX_KEYBOARDS_BUILD_TESTS "Build test/dev helpers" OFF)
if(LINUX_KEYBOARDS_BUILD_TESTS)
    add_executable(ui-shot tests/ui_shot.cpp ${BACKEND_SOURCES})
    target_include_directories(ui-shot PRIVATE src)
    target_link_libraries(ui-shot PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg Qt6::Network ${LK_HIDAPI_TARGET})
    lk_add_resources(ui-shot)

    add_executable(bench tests/bench.cpp ${BACKEND_SOURCES})
    target_include_directories(bench PRIVATE src)
    target_link_libraries(bench PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg Qt6::Network ${LK_HIDAPI_TARGET})
    lk_add_resources(bench)
endif()
