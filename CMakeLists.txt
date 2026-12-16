cmake_minimum_required(VERSION 3.20)
project(ffextraoptions VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# The FH2 Mod Platform's source (fh2mod_api): 2.10.0 or later (API 13, Fast & Furious).
set(FFEO_PLATFORM "${CMAKE_SOURCE_DIR}/external/fh2-mod-platform" CACHE PATH "The FH2 Mod Platform's source")
if(NOT EXISTS "${FFEO_PLATFORM}/CMakeLists.txt")
    message(FATAL_ERROR "FH2 Mod Platform not found at ${FFEO_PLATFORM}. Run: git submodule update --init")
endif()
add_subdirectory(${FFEO_PLATFORM} platform EXCLUDE_FROM_ALL)

file(GLOB FFEO_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
add_library(ffextraoptions SHARED ${FFEO_SOURCES})
target_link_libraries(ffextraoptions PRIVATE fh2mod_api user32)
set_target_properties(ffextraoptions PROPERTIES OUTPUT_NAME FFExtraOptions PREFIX "")
target_compile_definitions(ffextraoptions PRIVATE FFEO_VERSION="${PROJECT_VERSION}"
                           _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
if(MSVC)
    target_compile_options(ffextraoptions PRIVATE /W4 /utf-8)
else()
    # -fms-extensions: __try/__except around the reads of the game's objects.
    target_compile_options(ffextraoptions PRIVATE -Wall -Wextra -Wno-missing-field-initializers -fms-extensions -O2)
    target_link_options(ffextraoptions PRIVATE -static -s)
endif()

# FF Weather Control: a separate mod (FFWeatherControl.dll) under GPL-3.0, as the Set Time & Weather FH2 code it's
# adapted from (weather/LICENSE, weather/CREDITS.md).
add_library(ffweathercontrol SHARED weather/weather_control.cpp)
target_link_libraries(ffweathercontrol PRIVATE fh2mod_api)
set_target_properties(ffweathercontrol PROPERTIES OUTPUT_NAME FFWeatherControl PREFIX "")
target_compile_definitions(ffweathercontrol PRIVATE FFWC_VERSION="1.0.0" _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
if(NOT MSVC)
    target_compile_options(ffweathercontrol PRIVATE -Wall -Wextra -Wno-missing-field-initializers -fms-extensions -O2)
    target_link_options(ffweathercontrol PRIVATE -static -s)
endif()
