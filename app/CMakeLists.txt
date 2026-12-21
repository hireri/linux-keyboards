cmake_minimum_required(VERSION 3.21)
project(linux-keyboards VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 Widgets Gui Qml Svg ShaderTools)
find_package(PkgConfig REQUIRED)
pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)

set(BACKEND_SOURCES
    src/bridge.h src/bridge.cpp
    src/driver.h src/driver.cpp
    src/keyboard_device.h
    src/backend_galaxy70.h src/backend_galaxy70.cpp
    src/backend_via.h src/backend_via.cpp
    src/art_pack.h src/art_pack.cpp
)
set(CORE_SOURCES src/main.cpp ${BACKEND_SOURCES})

# files that go into the binary: QML, data, art textures
set(APP_QML qml/Main.qml qml/ArtKeyboard.qml qml/GenericKeyboard.qml qml/PresetLabDialog.qml)
set(APP_DATA resources/galaxy70_perkey_backup.json resources/icons/org.linuxkeyboards.LinuxKeyboards.svg resources/build_art.py)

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
    Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg
    PkgConfig::HIDAPI
)
lk_add_resources(linux-keyboards)

include(GNUInstallDirs)

install(TARGETS linux-keyboards RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/packaging/org.linuxkeyboards.LinuxKeyboards.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/packaging/org.linuxkeyboards.LinuxKeyboards.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
install(FILES resources/icons/org.linuxkeyboards.LinuxKeyboards.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES resources/packaging/70-linux-keyboards.rules
        DESTINATION ${CMAKE_INSTALL_DATADIR}/udev/rules.d)

# dev tools: ui-shot renders the UI offscreen into PNGs, bench measures startup (not installed)
option(LINUX_KEYBOARDS_BUILD_TESTS "Build test/dev helpers" OFF)
if(LINUX_KEYBOARDS_BUILD_TESTS)
    add_executable(ui-shot tests/ui_shot.cpp ${BACKEND_SOURCES})
    target_include_directories(ui-shot PRIVATE src)
    target_link_libraries(ui-shot PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg PkgConfig::HIDAPI)
    lk_add_resources(ui-shot)

    add_executable(bench tests/bench.cpp ${BACKEND_SOURCES})
    target_include_directories(bench PRIVATE src)
    target_link_libraries(bench PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Gui Qt6::Qml Qt6::Svg PkgConfig::HIDAPI)
    lk_add_resources(bench)
endif()
