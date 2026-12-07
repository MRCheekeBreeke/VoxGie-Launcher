cmake_minimum_required(VERSION 3.24)
project(VoxGieLauncher VERSION 0.1.12 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options($<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Widgets Test Concurrent)

# miniz is used only for ZIP parsing/decompression; the caller validates every
# entry and writes files itself. Pin both the upstream tag and archive digest.
include(FetchContent)
FetchContent_Declare(miniz_source
    URL https://codeload.github.com/richgel999/miniz/tar.gz/refs/tags/3.1.2
    URL_HASH SHA256=98468f8924934b723276680f85238b6c78bf1f8b49b4459cc9b7214a20e2e9fb
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR deliberately-not-a-cmake-project)
FetchContent_MakeAvailable(miniz_source)
if(NOT EXISTS "${CMAKE_CURRENT_BINARY_DIR}/miniz_export.h")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/miniz_export.h" "#pragma once\n#define MINIZ_EXPORT\n")
endif()
add_library(miniz_static STATIC
    ${miniz_source_SOURCE_DIR}/miniz.c ${miniz_source_SOURCE_DIR}/miniz_zip.c
    ${miniz_source_SOURCE_DIR}/miniz_tdef.c ${miniz_source_SOURCE_DIR}/miniz_tinfl.c)
target_include_directories(miniz_static PUBLIC ${miniz_source_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})

add_library(launcher_core src/releases.cpp src/githubclient.cpp src/cache.cpp src/assetselection.cpp src/zipstage.cpp src/downloader.cpp src/updatecheck.cpp src/installstore.cpp src/gameprocess.cpp src/gamepath.cpp src/dataconfig.cpp src/worldbackup.cpp src/selfupdate.cpp)
target_link_libraries(launcher_core PUBLIC Qt6::Core Qt6::Network PRIVATE miniz_static)
target_include_directories(launcher_core PUBLIC src)
target_compile_definitions(launcher_core PRIVATE $<$<PLATFORM_ID:Windows>:NOMINMAX> $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN>)
set(VOXGIE_LAUNCHER_REPOSITORY "MRCheekeBreeke/VoxGie-Launcher" CACHE STRING "GitHub repository for launcher updates (empty disables)")
if(NOT VOXGIE_LAUNCHER_REPOSITORY STREQUAL "" AND NOT VOXGIE_LAUNCHER_REPOSITORY MATCHES "^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")
    message(FATAL_ERROR "Invalid VOXGIE_LAUNCHER_REPOSITORY")
endif()
add_executable(VoxGieLauncher WIN32 src/main.cpp src/window.cpp src/hero.cpp assets/resources.qrc)
if(WIN32)
    # Embed the multi-resolution icon in the exe for Explorer and taskbar.
    configure_file(assets/launcher.rc.in "${CMAKE_CURRENT_BINARY_DIR}/launcher.rc" @ONLY)
    target_sources(VoxGieLauncher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/launcher.rc")
endif()
target_link_libraries(VoxGieLauncher PRIVATE launcher_core Qt6::Widgets Qt6::Concurrent)
target_compile_definitions(VoxGieLauncher PRIVATE
    VOXGIE_LAUNCHER_REPOSITORY="${VOXGIE_LAUNCHER_REPOSITORY}"
    VOXGIE_LAUNCHER_VERSION="${PROJECT_VERSION}")

enable_testing()
add_executable(launcher_tests tests/test_releases.cpp)
target_link_libraries(launcher_tests PRIVATE launcher_core Qt6::Test)
add_test(NAME launcher_tests COMMAND launcher_tests)
add_executable(window_tests tests/test_window.cpp src/window.cpp src/hero.cpp assets/resources.qrc)
target_link_libraries(window_tests PRIVATE launcher_core Qt6::Widgets Qt6::Concurrent Qt6::Test)
target_compile_definitions(window_tests PRIVATE
    VOXGIE_LAUNCHER_REPOSITORY="${VOXGIE_LAUNCHER_REPOSITORY}"
    VOXGIE_LAUNCHER_VERSION="${PROJECT_VERSION}")
add_test(NAME window_tests COMMAND window_tests)
set_tests_properties(window_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=minimal")
add_executable(archive_tests tests/test_archive.cpp)
target_link_libraries(archive_tests PRIVATE launcher_core miniz_static Qt6::Test)
add_test(NAME archive_tests COMMAND archive_tests)
add_executable(fake_game tests/fake_game.cpp)
target_link_libraries(fake_game PRIVATE Qt6::Core)
add_executable(process_tests tests/test_process.cpp)
target_link_libraries(process_tests PRIVATE launcher_core Qt6::Test)
target_compile_definitions(process_tests PRIVATE FAKE_GAME_PATH="$<TARGET_FILE:fake_game>")
add_dependencies(process_tests fake_game)
add_test(NAME process_tests COMMAND process_tests)
# This helper is run explicitly against a real release by Windows CI; it is not
# part of the network-free CTest suite and is never included in the package.
add_executable(game_unicode_smoke tests/game_unicode_smoke.cpp)
target_link_libraries(game_unicode_smoke PRIVATE launcher_core Qt6::Core)
add_executable(real_game_smoke tests/real_game_smoke.cpp)
target_link_libraries(real_game_smoke PRIVATE launcher_core Qt6::Core)

if(WIN32)
    add_executable(launcher_update_smoke tests/launcher_update_smoke.cpp)
    target_link_libraries(launcher_update_smoke PRIVATE launcher_core Qt6::Core)
    target_compile_definitions(launcher_update_smoke PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
