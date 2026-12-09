cmake_minimum_required(VERSION 3.24)

set(OBS_AUD_IO_VERSION "0.1.0" CACHE STRING "Plugin semantic version (major.minor.patch)")
project(obs-aud-io VERSION ${OBS_AUD_IO_VERSION} LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "obs-aud-io requires Windows (x86 or x64) because aud-io 0.2.0 is Windows-only.")
endif()

option(ENABLE_FRONTEND_UI "Build Qt6 Tools menu dialog for Track 1-6 routing" ON)

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/aud-io/src/aud_io.cpp")
    message(FATAL_ERROR
        "third_party/aud-io submodule is missing or uninitialized. "
        "Run: git submodule update --init --recursive")
endif()

# ---------------------------------------------------------------------------
# Embedded aud-io static library from git submodule (uses OBS plugin's /MD CRT)
# ---------------------------------------------------------------------------
add_library(aud_io_static STATIC
    third_party/aud-io/src/aud_io.cpp
)
target_compile_features(aud_io_static PUBLIC cxx_std_20)
target_compile_definitions(aud_io_static PUBLIC AUD_IO_STATIC)
target_include_directories(aud_io_static PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/aud-io/include"
)
target_link_libraries(aud_io_static PUBLIC
    bcrypt
    advapi32
    shell32
    ole32
)

# ---------------------------------------------------------------------------
# OBS Studio plugin module
# ---------------------------------------------------------------------------
find_package(libobs REQUIRED)

add_library(obs-aud-io MODULE
    src/plugin-main.cpp
    src/aud-io-common.hpp
    src/aud-io-source.cpp
    src/aud-io-filter.cpp
    src/aud-io-track-router.hpp
    src/aud-io-track-router.cpp
)

target_compile_features(obs-aud-io PRIVATE cxx_std_20)
target_compile_definitions(obs-aud-io PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    OBS_AUD_IO_VERSION_STR="${PROJECT_VERSION}"
)
target_link_libraries(obs-aud-io PRIVATE
    OBS::libobs
    aud_io_static
)

if(ENABLE_FRONTEND_UI)
    find_package(obs-frontend-api REQUIRED)
    find_package(Qt6 REQUIRED COMPONENTS Core Widgets)

    set_target_properties(obs-aud-io PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
    )
    target_sources(obs-aud-io PRIVATE
        src/aud-io-track-dialog.hpp
        src/aud-io-track-dialog.cpp
    )
    target_link_libraries(obs-aud-io PRIVATE
        OBS::obs-frontend-api
        Qt6::Core
        Qt6::Widgets
    )
    target_compile_definitions(obs-aud-io PRIVATE OBS_AUD_IO_HAS_UI=1)
endif()

if(MSVC)
    target_compile_options(obs-aud-io PRIVATE /W4 /Zc:__cplusplus /utf-8)
    target_compile_options(aud_io_static PRIVATE /W3 /Zc:__cplusplus /utf-8)
endif()

set_target_properties(obs-aud-io PROPERTIES
    PREFIX ""
    OUTPUT_NAME "obs-aud-io"
)

# ---------------------------------------------------------------------------
# Install layout matching OBS Studio's plugin directory structure
# ---------------------------------------------------------------------------
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(OBS_PLUGIN_ARCH_DIR "64bit")
else()
    set(OBS_PLUGIN_ARCH_DIR "32bit")
endif()

install(TARGETS obs-aud-io
    RUNTIME DESTINATION "obs-plugins/${OBS_PLUGIN_ARCH_DIR}"
    LIBRARY DESTINATION "obs-plugins/${OBS_PLUGIN_ARCH_DIR}"
)
install(DIRECTORY data/
    DESTINATION "data/obs-plugins/obs-aud-io"
)
