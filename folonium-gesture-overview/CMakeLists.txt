cmake_minimum_required(VERSION 3.20)
project(folonium_gesture_overview VERSION 0.4 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(QT_MAJOR_VERSION 6)
set(QT_DEFAULT_MAJOR_VERSION 6)

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${ECM_MODULE_PATH} ${ECM_KDE_MODULE_DIR})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Quick Qml DBus)
find_package(KF6 REQUIRED COMPONENTS Config CoreAddons KCMUtils)
find_package(PlasmaActivities REQUIRED)
find_package(KWin REQUIRED COMPONENTS kwineffects)
find_package(epoxy REQUIRED)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

kcoreaddons_add_plugin(foloniumgestureoverview
    SOURCES OverviewEffect.h OverviewEffect.cpp main.cpp
    INSTALL_NAMESPACE "kwin/effects/plugins")

qt_add_resources(foloniumgestureoverview folonium_gesture_overview_qml
    PREFIX "/folonium/overview"
    FILES qml/Overview.qml)

target_link_libraries(foloniumgestureoverview PRIVATE
    KWin::kwin
    KF6::ConfigCore
    KF6::CoreAddons
    Plasma::Activities
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    epoxy::epoxy)

kcoreaddons_add_plugin(kcm_foloniumgestureoverview
    SOURCES config/kcm_foloniumgestureoverview.cpp
    INSTALL_NAMESPACE "kwin/effects/configs")

target_link_libraries(kcm_foloniumgestureoverview PRIVATE
    KF6::KCMUtils
    KF6::ConfigCore
    KF6::ConfigGui
    Qt6::Widgets
    Qt6::DBus)
