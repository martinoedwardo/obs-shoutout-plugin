cmake_minimum_required(VERSION 3.16)

project(obs-shoutout-manager VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# ---------------------------------------------------------------------------
# OBS Studio source/install path
# Set OBS_SOURCE_DIR to wherever you cloned obs-studio, OR
# set OBS_INSTALL_DIR to a pre-built OBS installation.
# The build script sets this automatically.
# ---------------------------------------------------------------------------
if(NOT DEFINED OBS_SOURCE_DIR)
    set(OBS_SOURCE_DIR "C:/obs-source" CACHE PATH
        "Path to obs-studio source directory")
endif()

if(NOT DEFINED OBS_INSTALL_DIR)
    set(OBS_INSTALL_DIR "C:/Program Files/obs-studio" CACHE PATH
        "Path to OBS installation (for copying the built plugin)")
endif()

# ---------------------------------------------------------------------------
# Qt6 — must be installed and on PATH
# ---------------------------------------------------------------------------
find_package(Qt6 REQUIRED COMPONENTS
    Core
    Widgets
    Network
)

# ---------------------------------------------------------------------------
# OBS headers + libraries
# ---------------------------------------------------------------------------
# OBS_SDK_DIR holds the generated import libs + obsconfig.h
# (produced by tools/make-obs-sdk.ps1, invoked from build.bat)
if(NOT DEFINED OBS_SDK_DIR)
    set(OBS_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/obs-sdk")
endif()

set(OBS_INCLUDE_DIRS
    "${OBS_SOURCE_DIR}/libobs"
    "${OBS_SOURCE_DIR}/UI/obs-frontend-api"   # OBS 28-31 layout
    "${OBS_SOURCE_DIR}/frontend/api"          # OBS 32+ layout
    "${OBS_SDK_DIR}/include"                  # our generated obsconfig.h
    "${OBS_SOURCE_DIR}/build_x64/config"      # fallback: real OBS build
    "${OBS_SOURCE_DIR}/build_x64"
)

# OBS libs are in the build directory
find_library(OBS_LIB NAMES obs libobs
    HINTS
        "${OBS_SDK_DIR}/lib"
        "${OBS_SOURCE_DIR}/build_x64/libobs/Release"
        "${OBS_SOURCE_DIR}/build_x64/libobs/RelWithDebInfo"
        "${OBS_SOURCE_DIR}/build_x64/libobs/Debug"
        "${OBS_INSTALL_DIR}/bin/64bit"
    REQUIRED
)

find_library(OBS_FRONTEND_LIB NAMES obs-frontend-api
    HINTS
        "${OBS_SDK_DIR}/lib"
        "${OBS_SOURCE_DIR}/build_x64/frontend/api/Release"
        "${OBS_SOURCE_DIR}/build_x64/frontend/api/RelWithDebInfo"
        "${OBS_SOURCE_DIR}/build_x64/frontend/api/Debug"
        "${OBS_SOURCE_DIR}/build_x64/frontend/api"
        "${OBS_SOURCE_DIR}/build_x64/UI/obs-frontend-api/Release"
        "${OBS_SOURCE_DIR}/build_x64/UI/obs-frontend-api/RelWithDebInfo"
        "${OBS_SOURCE_DIR}/build_x64/UI/obs-frontend-api"
        "${OBS_SOURCE_DIR}/build_x64/frontend-api/RelWithDebInfo"
        "${OBS_SOURCE_DIR}/build_x64/frontend-api"
        "${OBS_INSTALL_DIR}/bin/64bit"
    REQUIRED
)

# ---------------------------------------------------------------------------
# Plugin target
# ---------------------------------------------------------------------------
add_library(obs-shoutout-manager MODULE
    src/plugin-main.cpp
    src/twitch-auth.cpp
    src/twitch-api.cpp
    src/queue-manager.cpp
    src/chat-listener.cpp
    src/shoutout-dock.cpp
)

target_include_directories(obs-shoutout-manager PRIVATE
    ${OBS_INCLUDE_DIRS}
    src
)

# PLUGIN_VERSION is stamped into the OBS log on load. CI passes the release
# tag; local builds fall back to the project version.
if(NOT DEFINED PLUGIN_VERSION)
    set(PLUGIN_VERSION "${PROJECT_VERSION}")
endif()

target_compile_definitions(obs-shoutout-manager PRIVATE
    OBS_LEGACY_PLUGIN
    PLUGIN_VERSION="${PLUGIN_VERSION}"
)

target_link_libraries(obs-shoutout-manager PRIVATE
    ${OBS_LIB}
    ${OBS_FRONTEND_LIB}
    Qt6::Core
    Qt6::Widgets
    Qt6::Network
)

# Ensure obs_module_load etc. are exported from the DLL
set_target_properties(obs-shoutout-manager PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)

# ---------------------------------------------------------------------------
# Install into OBS plugins folder
# ---------------------------------------------------------------------------
# ---------------------------------------------------------------------------
# Install destination
#
# PLUGIN_INSTALL_DIR is set by build.bat. It defaults to the shared plugin
# folder that OBS scans in addition to its own program directory, and which
# OBS updates never overwrite:
#   C:/ProgramData/obs-studio/plugins/obs-shoutout-manager/bin/64bit/
#
# The old system-wide location (Program Files) still works but gets wiped by
# some OBS installer updates.
# ---------------------------------------------------------------------------
if(NOT DEFINED PLUGIN_INSTALL_DIR)
    # OBS scans C:/ProgramData/obs-studio/plugins on Windows
    # (CSIDL_COMMON_APPDATA), not %APPDATA%/Roaming.
    set(PLUGIN_INSTALL_DIR
        "$ENV{ProgramData}/obs-studio/plugins/obs-shoutout-manager/bin/64bit")
endif()

install(TARGETS obs-shoutout-manager
    LIBRARY DESTINATION "${PLUGIN_INSTALL_DIR}"
    RUNTIME DESTINATION "${PLUGIN_INSTALL_DIR}"
)
