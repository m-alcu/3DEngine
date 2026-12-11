cmake_minimum_required(VERSION 3.28)
project(3DEngine)

# A software rasterizer is unusably slow without optimization: default to
# Release on single-config generators when no build type was given.
get_property(IS_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT IS_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Executables go to <build>/bin, or <build>/bin/<Config> on multi-config generators.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
    string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG_UPPER)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG_UPPER} ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${OUTPUTCONFIG})
endforeach()

include(FetchContent)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# SDL3
FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(SDL3)

# render3d — the software rendering library (extracted from this project).
# Tracks the master branch: every configure fetches the latest render3d
# (needs network access). Set GIT_TAG to a commit hash to pin a version.
# To develop against the sibling checkout instead, configure with:
#   cmake -S . -B build -DFETCHCONTENT_SOURCE_DIR_RENDER3D=../render3d
FetchContent_Declare(
    render3d
    GIT_REPOSITORY https://github.com/m-alcu/render3d.git
    GIT_TAG master
)
FetchContent_MakeAvailable(render3d)

# Application-side sources only — the renderer now lives in the render3d library.
# (GLOB_RECURSE on src/ already picks up every subdirectory, vendor/ included.)
file(GLOB_RECURSE SRC_FILES CONFIGURE_DEPENDS src/*.cpp)
set(VENDOR_SRC_FILES ${SRC_FILES})
list(FILTER VENDOR_SRC_FILES INCLUDE REGEX "/src/vendor/")

add_executable(3DEngine ${SRC_FILES})

# Warnings for our own code; third-party code in src/vendor is compiled quietly.
if(MSVC)
    target_compile_options(3DEngine PRIVATE /W4)
    set_source_files_properties(${VENDOR_SRC_FILES} PROPERTIES COMPILE_OPTIONS "/W0")
else()
    target_compile_options(3DEngine PRIVATE -Wall -Wextra)
    set_source_files_properties(${VENDOR_SRC_FILES} PROPERTIES COMPILE_OPTIONS "-w")
endif()

# Copy the resources folder next to the binary (only files that changed).
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
    ${CMAKE_SOURCE_DIR}/resources
    $<TARGET_FILE_DIR:${PROJECT_NAME}>/resources
)

target_link_libraries(${PROJECT_NAME} PRIVATE SDL3::SDL3 render3d::render3d)

target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<CONFIG:Release>:-O3>
)

set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED on)

# ============================================================================
# Testing with Google Test
# ============================================================================
# Core math/ECS/transform unit tests live in the render3d library. Here we test
# the application-side asset code (PrefabFactory) against the render3d library.
option(BUILD_TESTS "Build unit tests" ON)

if(BUILD_TESTS)
    enable_testing()

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
    )
    # Prevent gtest from overriding compiler/linker settings on Windows
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(test_ecs
        tests/test_ecs.cpp
        src/assets/prefab_factory.cpp
        src/assets/texture_loader.cpp
        src/vendor/nothings/stb_image.cpp
        src/vendor/tinyobjloader/tiny_obj_loader.cpp
    )
    target_include_directories(test_ecs PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(test_ecs PRIVATE render3d::render3d GTest::gtest_main)
    set_target_properties(test_ecs PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED on)

    include(GoogleTest)
    gtest_discover_tests(test_ecs)
endif()
