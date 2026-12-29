cmake_minimum_required(VERSION 3.24)
project(kitterm VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KITTERM_BUILD_UI "Build the KitUI terminal widget (KitTerm::ui)" ${PROJECT_IS_TOP_LEVEL})
option(KITTERM_BUILD_TESTS "Build KitTerm unit tests" ${PROJECT_IS_TOP_LEVEL})
option(KITTERM_INSTALL "Enable KitTerm install rules" ${PROJECT_IS_TOP_LEVEL})

find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# KitTerm::core — Pure C++20 PTY process + VT100/xterm/ANSI/UTF-8 terminal engine
# ---------------------------------------------------------------------------
add_library(kitterm_core STATIC
    src/PtyProcess.cpp
    src/TerminalBuffer.cpp
)
add_library(KitTerm::core ALIAS kitterm_core)

target_compile_features(kitterm_core PUBLIC cxx_std_20)
target_include_directories(kitterm_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_link_libraries(kitterm_core PUBLIC Threads::Threads)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    target_link_libraries(kitterm_core PRIVATE util)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
    target_compile_options(kitterm_core PRIVATE -Wall -Wextra -Wpedantic)
elseif(MSVC)
    target_compile_options(kitterm_core PRIVATE /W4)
endif()

# ---------------------------------------------------------------------------
# KitTerm::ui — Optional KitUI terminal widget (TerminalView)
# ---------------------------------------------------------------------------
if(KITTERM_BUILD_UI)
    if(NOT TARGET KitUI::core)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../kitui/CMakeLists.txt")
            set(KITUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
            set(KITUI_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
            set(KITUI_INSTALL OFF CACHE BOOL "" FORCE)
            add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../kitui" "${CMAKE_CURRENT_BINARY_DIR}/kitui-build" EXCLUDE_FROM_ALL)
        else()
            find_package(KitUI 0.1 CONFIG REQUIRED)
        endif()
    endif()

    add_library(kitterm_ui STATIC
        src/ui/TerminalView.cpp
    )
    add_library(KitTerm::ui ALIAS kitterm_ui)

    target_compile_features(kitterm_ui PUBLIC cxx_std_20)
    target_include_directories(kitterm_ui PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    )
    target_link_libraries(kitterm_ui PUBLIC KitTerm::core KitUI::core)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(kitterm_ui PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(kitterm_ui PRIVATE /W4)
    endif()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(KITTERM_BUILD_TESTS)
    enable_testing()
    add_executable(kitterm_tests tests/KitTermTests.cpp)
    target_link_libraries(kitterm_tests PRIVATE KitTerm::core)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(kitterm_tests PRIVATE -Wall -Wextra -Wpedantic)
    elseif(MSVC)
        target_compile_options(kitterm_tests PRIVATE /W4)
    endif()
    add_test(NAME kitterm_tests COMMAND kitterm_tests)
endif()

# ---------------------------------------------------------------------------
# Install rules
# ---------------------------------------------------------------------------
if(KITTERM_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    set(kitterm_cmake_dir "${CMAKE_INSTALL_LIBDIR}/cmake/KitTerm")
    install(TARGETS kitterm_core EXPORT KitTermTargets)
    install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
    install(EXPORT KitTermTargets NAMESPACE KitTerm:: DESTINATION "${kitterm_cmake_dir}")
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/KitTermConfigVersion.cmake"
        COMPATIBILITY SameMinorVersion
    )
    configure_package_config_file(
        cmake/KitTermConfig.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/KitTermConfig.cmake"
        INSTALL_DESTINATION "${kitterm_cmake_dir}"
    )
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/KitTermConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/KitTermConfigVersion.cmake"
        DESTINATION "${kitterm_cmake_dir}"
    )
endif()
