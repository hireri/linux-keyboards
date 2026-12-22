cmake_minimum_required(VERSION 3.21)
project(linux-keyboards VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 Widgets Gui Qml Svg ShaderTools Network)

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
    src/driver.h src/driver.cpp
    src/keyboard_device.h
    src/preset_loader.h src/preset_loader.cpp
    src/definition_fetcher.h src/definition_fetcher.cpp
    src/backend_galaxy70.h src/backend_galaxy70.cpp
    src/backend_bytetech_he.h src/backend_bytetech_he.cpp
    src/backend_via.h src/backend_via.cpp
    src/art_pack.h src/art_pack.cpp
)
set(CORE_SOURCES src/main.cpp ${BACKEND_SOURCES})

# files that go into the binary: QML, data, art textures
set(APP_QML qml/Main.qml qml/ArtKeyboard.qml qml/GenericKeyboard.qml qml/PresetLabDialog.qml)
set(APP_DATA
    resources/galaxy70_perkey_backup.json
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
target_link_libraries(linux-keyboards PRIVATE
    Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg Qt6::Network
    ${LK_HIDAPI_TARGET}
)
lk_add_resources(linux-keyboards)

include(GNUInstallDirs)

install(TARGETS linux-keyboards RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES resources/packaging/org.linuxkeyboards.LinuxKeyboards.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/packaging/org.linuxkeyboards.LinuxKeyboards.metainfo.xml
            DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES resources/icons/org.linuxkeyboards.LinuxKeyboards.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(FILES resources/packaging/70-linux-keyboards.rules
            DESTINATION ${CMAKE_INSTALL_DATADIR}/udev/rules.d)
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
