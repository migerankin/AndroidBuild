cmake_minimum_required(VERSION 3.24)
project(WindowOpacity VERSION 1.0.0 LANGUAGES CXX)

# Allow third-party dependencies whose cmake_minimum_required is older than 3.5
# to configure on CMake 4.x.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)

if(NOT WIN32)
    message(FATAL_ERROR "WindowOpacity 仅支持 Windows 平台。")
endif()

enable_language(RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# nlohmann/json
include(FetchContent)
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

set(PROJECT_SOURCES
    src/main.cpp
    src/Utils.cpp
    src/WindowEnumerator.cpp
    src/WindowStateManager.cpp
    src/OpacityController.cpp
    src/ConfigManager.cpp
    src/Theme.cpp
    src/TaskbarMonitor.cpp
    src/TaskbarAppResolver.cpp
    src/OpacityPopup.cpp
    src/Controls/FlatButton.cpp
    src/Controls/WindowRow.cpp
    src/Controls/WindowListView.cpp
    src/SettingsDialog.cpp
    src/MainWindow.cpp
)

set(PROJECT_HEADERS
    src/Resource.h
    src/Utils.h
    src/WindowEnumerator.h
    src/WindowStateManager.h
    src/OpacityController.h
    src/ConfigManager.h
    src/Theme.h
    src/TaskbarMonitor.h
    src/TaskbarAppResolver.h
    src/OpacityPopup.h
    src/Controls/FlatButton.h
    src/Controls/WindowRow.h
    src/Controls/WindowListView.h
    src/SettingsDialog.h
    src/MainWindow.h
)

add_executable(WindowOpacity WIN32
    ${PROJECT_SOURCES}
    ${PROJECT_HEADERS}
    resources.rc
)

target_include_directories(WindowOpacity PRIVATE
    src
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(WindowOpacity PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
)

target_link_libraries(WindowOpacity PRIVATE
    nlohmann_json::nlohmann_json
    comctl32
    gdi32
    user32
    shell32
    ole32
    oleaut32
    uuid
    dwmapi
    shlwapi
    version
    advapi32
)

if(MSVC)
    target_compile_options(WindowOpacity PRIVATE /W4 /utf-8 /permissive- /EHsc /MP)
    # Merge our manifest (common controls v6 + PerMonitorV2 DPI) into the linker-generated manifest.
    target_link_options(WindowOpacity PRIVATE
        "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/res/app.manifest"
    )
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT WindowOpacity)
endif()
