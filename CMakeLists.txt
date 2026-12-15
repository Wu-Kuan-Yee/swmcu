cmake_minimum_required(VERSION 3.21)

project(swmcu
    VERSION 1.0.0
    DESCRIPTION "Cross-platform MCU and electronics simulator with a 3D workbench"
    HOMEPAGE_URL "https://swmcu.org"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(SWMCU_ENABLE_3D "Build the 3D workbench with Qt Quick 3D" ON)
option(SWMCU_BUILD_TESTS "Build the unit test suite" ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    QuickDialogs2
)

if(SWMCU_ENABLE_3D)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Quick3D Quick3DHelpers)
endif()

qt_standard_project_setup(REQUIRES 6.8)

# ---------------------------------------------------------------------------
# Simulation and hardware catalog library
# ---------------------------------------------------------------------------
file(GLOB SWMCU_SIM_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/sim/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/model/*.cpp"
)
add_library(swmcu_sim STATIC ${SWMCU_SIM_SOURCES})
target_include_directories(swmcu_sim PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(swmcu_sim PUBLIC Qt6::Core Qt6::Gui)
set_target_properties(swmcu_sim PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
file(GLOB SWMCU_APP_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/*.cpp")
set(SWMCU_SCENE_SOURCES "")
if(SWMCU_ENABLE_3D)
    file(GLOB SWMCU_SCENE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/scene/*.cpp")
endif()

qt_add_executable(swmcu
    src/main.cpp
    ${SWMCU_APP_SOURCES}
    ${SWMCU_SCENE_SOURCES}
)

target_include_directories(swmcu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(swmcu PRIVATE SWMCU_VERSION="${PROJECT_VERSION}")
if(SWMCU_ENABLE_3D)
    target_compile_definitions(swmcu PRIVATE SWMCU_ENABLE_3D)
endif()

target_link_libraries(swmcu PRIVATE
    swmcu_sim
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::QuickDialogs2
)

if(SWMCU_ENABLE_3D)
    target_link_libraries(swmcu PRIVATE Qt6::Quick3D Qt6::Quick3DHelpers)
endif()

# ---------------------------------------------------------------------------
# QML module
# ---------------------------------------------------------------------------
file(GLOB_RECURSE SWMCU_QML_FILES CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/qml/*.js"
)
if(NOT SWMCU_ENABLE_3D)
    list(FILTER SWMCU_QML_FILES EXCLUDE REGEX "^qml/workbench/")
endif()

qt_add_qml_module(swmcu
    URI Swmcu
    VERSION 1.0
    QML_FILES ${SWMCU_QML_FILES}
)

# ---------------------------------------------------------------------------
# Embedded assets: fonts, icons, textures, translations, firmware and projects
# ---------------------------------------------------------------------------
file(GLOB SWMCU_I18N_FILES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/i18n/*.json")
file(GLOB SWMCU_FIRMWARE_FILES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/firmware/demos/*/firmware.hex")
file(GLOB SWMCU_EXAMPLE_FILES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.swmcu")

set(SWMCU_ASSET_FILES
    resources/fonts/SpaceGrotesk.ttf
    resources/fonts/JetBrainsMono.ttf
    resources/fonts/MaterialSymbolsRounded.ttf
    resources/fonts/OFL-SpaceGrotesk.txt
    resources/fonts/OFL-JetBrainsMono.txt
    resources/fonts/LICENSE-MaterialSymbols.txt
    resources/icons/swmcu-256.png
    resources/icons/swmcu-mark.png
    resources/textures/desk-dark.png
    resources/textures/desk-light.png
    resources/textures/pcb-bluepill.png
    resources/textures/pcb-gd32.png
    resources/textures/pcb-pico.png
    resources/textures/pcb-uno.png
    firmware/manifest.json
    examples/manifest.json
    ${SWMCU_I18N_FILES}
    ${SWMCU_FIRMWARE_FILES}
    ${SWMCU_EXAMPLE_FILES}
)

qt_add_resources(swmcu "swmcu_assets"
    PREFIX "/"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES ${SWMCU_ASSET_FILES}
)

# ---------------------------------------------------------------------------
# Platform integration
# ---------------------------------------------------------------------------
set_target_properties(swmcu PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "swmcu"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.swmcu.swmcu"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

if(APPLE AND NOT IOS)
    set_target_properties(swmcu PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
        MACOSX_BUNDLE_ICON_FILE "swmcu.icns"
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/swmcu.icns")
        set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/swmcu.icns"
            PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
        target_sources(swmcu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/swmcu.icns")
    endif()
endif()

if(IOS)
    set_target_properties(swmcu PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Info.plist.in"
        QT_IOS_LAUNCH_SCREEN "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/LaunchScreen.storyboard"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.swmcu.swmcu"
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets")
        target_sources(swmcu PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets")
        set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets"
            PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
    endif()
endif()

if(ANDROID)
    set_target_properties(swmcu PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/android"
        QT_ANDROID_PACKAGE_NAME "org.swmcu.swmcu"
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_VERSION_CODE 1000000
    )
endif()

if(OHOS)
    set_target_properties(swmcu PROPERTIES
        QT_HARMONYOS_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging/harmony"
        QT_HARMONYOS_APP_BUNDLE_NAME "org.swmcu.swmcu"
        QT_HARMONYOS_APP_NAME "swmcu"
        QT_HARMONYOS_APP_LABEL "swmcu"
        QT_HARMONYOS_APP_VENDOR "swmcu"
        QT_HARMONYOS_APP_VERSION_NAME "${PROJECT_VERSION}"
        QT_HARMONYOS_APP_VERSION_CODE 1000000
        QT_HARMONYOS_MODULE_DESCRIPTION "swmcu MCU simulator and firmware workbench"
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/swmcu-512.png")
        set_property(TARGET swmcu APPEND PROPERTY QT_HARMONYOS_APP_ICON
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/swmcu-512.png")
    endif()
endif()

# ---------------------------------------------------------------------------
# Install rules (desktop Linux / Unix; platform packaging scripts handle the
# rest through CPack or native deployment tools).
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS swmcu
    BUNDLE DESTINATION .
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)
if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT IOS)
    install(FILES packaging/linux/swmcu.desktop
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
        RENAME org.swmcu.swmcu.desktop)
    install(FILES packaging/linux/org.swmcu.swmcu.metainfo.xml
        DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo")
    foreach(_swmcu_icon_size 16 32 48 64 128 256 512)
        install(FILES "resources/icons/swmcu-${_swmcu_icon_size}.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_swmcu_icon_size}x${_swmcu_icon_size}/apps"
            RENAME org.swmcu.swmcu.png)
    endforeach()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(SWMCU_BUILD_TESTS)
    enable_testing()
    file(GLOB SWMCU_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp")
    foreach(test_source IN LISTS SWMCU_TEST_SOURCES)
        get_filename_component(test_name "${test_source}" NAME_WE)
        qt_add_executable(${test_name} "${test_source}")
        target_include_directories(${test_name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_link_libraries(${test_name} PRIVATE swmcu_sim Qt6::Core)
        add_test(NAME ${test_name} COMMAND ${test_name})
        set_tests_properties(${test_name} PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endforeach()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_riscv_cpu.cpp" AND
       EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/firmware/demos/gd32-blinky/firmware.hex")
        add_test(NAME test_riscv_firmware
            COMMAND test_riscv_cpu --firmware "${CMAKE_CURRENT_SOURCE_DIR}/firmware/demos/gd32-blinky/firmware.hex")
        set_tests_properties(test_riscv_firmware PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
endif()

# ---------------------------------------------------------------------------
# CPack metadata shared by desktop packaging scripts
# ---------------------------------------------------------------------------
set(CPACK_PACKAGE_NAME "swmcu")
set(CPACK_PACKAGE_VENDOR "swmcu")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Cross-platform MCU and electronics simulator")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "swmcu")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
include(CPack)
