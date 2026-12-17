cmake_minimum_required(VERSION 3.16)
project(kwin-trackpad-gestures LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(QT_MAJOR_VERSION 6)
find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick DBus Widgets)
find_package(KF6 REQUIRED COMPONENTS Config CoreAddons GlobalAccel I18n)
find_package(KWin REQUIRED)
string(REPLACE "." ";" kwin_version_parts "${KWin_VERSION}")
list(GET kwin_version_parts 0 kwin_major)
list(GET kwin_version_parts 1 kwin_minor)
math(EXPR KWIN_VERSION_NUMBER "(${kwin_major} << 16) | (${kwin_minor} << 8)" OUTPUT_FORMAT HEXADECIMAL)

# API changes detected from the installed headers rather than guessed from the version.
get_target_property(kwin_include_dirs KWin::kwin INTERFACE_INCLUDE_DIRECTORIES)
set(TPX_PAINT_RETURNS_BOOL 0)
set(TPX_SCENEVIEW_RENDERDEVICE 0)
foreach(dir ${kwin_include_dirs})
    if(EXISTS "${dir}/effect/effect.h")
        file(READ "${dir}/effect/effect.h" kwin_effect_h)
        if(kwin_effect_h MATCHES "virtual bool paintWindow\\(")
            set(TPX_PAINT_RETURNS_BOOL 1)
        endif()
    endif()
    if(EXISTS "${dir}/scene/scene.h")
        file(READ "${dir}/scene/scene.h" kwin_scene_h)
        if(kwin_scene_h MATCHES "SceneView\\([^)]*RenderDevice")
            set(TPX_SCENEVIEW_RENDERDEVICE 1)
        endif()
    endif()
endforeach()

function(add_trackpad_effect name dir)
    set(sources ${ARGN})
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${dir}/qml.qrc)
        list(APPEND sources ${dir}/qml.qrc)
    endif()
    kcoreaddons_add_plugin(${name}
        SOURCES ${sources}
        INSTALL_NAMESPACE "kwin/effects/plugins")
    target_include_directories(${name} PRIVATE src)
    target_compile_definitions(${name} PRIVATE -DTRANSLATION_DOMAIN=\"kwin\")
    # KWIN_VERSION_NUMBER for kwincompat.h, from the KWin found at build time.
    target_compile_definitions(${name} PRIVATE KWIN_VERSION_NUMBER=${KWIN_VERSION_NUMBER})
    target_compile_definitions(${name} PRIVATE TPX_PAINT_RETURNS_BOOL=${TPX_PAINT_RETURNS_BOOL} TPX_SCENEVIEW_RENDERDEVICE=${TPX_SCENEVIEW_RENDERDEVICE})
    set_target_properties(${name} PROPERTIES AUTORCC ON)
    target_link_libraries(${name} PRIVATE
        KWin::kwin
        KF6::ConfigCore
        KF6::CoreAddons
        KF6::GlobalAccel
        KF6::I18n
        Qt6::DBus
        Qt6::Quick)
endfunction()

add_trackpad_effect(trackpadexpose src/expose
    src/expose/main.cpp src/expose/trackpadexposeeffect.cpp)
add_trackpad_effect(trackpadshowdesktop src/showdesktop
    src/showdesktop/main.cpp src/showdesktop/trackpadshowdesktopeffect.cpp)
add_trackpad_effect(activityslide src/activityslide
    src/activityslide/main.cpp src/activityslide/activityslideeffect.cpp)
add_trackpad_effect(trackpadactions src/actions
    src/actions/main.cpp src/actions/trackpadactionseffect.cpp)

# The app that sets which swipe does what.
add_executable(trackpad-gestures-config
    tools/config/main.cpp tools/config/backend.cpp tools/config/qml.qrc)
set_target_properties(trackpad-gestures-config PROPERTIES AUTORCC ON AUTOMOC ON)
target_link_libraries(trackpad-gestures-config PRIVATE
    Qt6::Quick Qt6::Widgets Qt6::DBus KF6::ConfigCore)
install(TARGETS trackpad-gestures-config DESTINATION ${KDE_INSTALL_BINDIR})
install(FILES tools/config/trackpad-gestures-config.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(PROGRAMS tools/trackpad-speed DESTINATION ${KDE_INSTALL_BINDIR})
