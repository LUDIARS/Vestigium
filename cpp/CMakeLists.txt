cmake_minimum_required(VERSION 4.2)
project(VestigiumSink LANGUAGES CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(cmake/LudiarsCxxBaseline.cmake)
find_package(Lorica 0.1 CONFIG REQUIRED)

# Every target of this repository goes through here.
# LUDIARS_CXX_HARDENING stays OFF: Lorica sets the same library macros on every target, Portus included.
function(vestigium_setup_target target)
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "EXECUTABLE")
        target_link_libraries(${target} PRIVATE ludiars_cxx_usage ludiars_cxx_warnings)
    else()
        target_link_libraries(${target} PUBLIC ludiars_cxx_usage PRIVATE ludiars_cxx_warnings)
    endif()
    ludiars_cxx_mark_warnings_compliant(${target})
    ludiars_cxx_enable_strict_warnings(${target})
    if(LUDIARS_CXX_SANITIZE STREQUAL "asan-ubsan" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
        ludiars_cxx_enable_sanitizers(${target} UNSIGNED_INTEGER_OVERFLOW IMPLICIT_CONVERSION)
        target_compile_options(${target} PRIVATE "-fsanitize-ignorelist=${PROJECT_SOURCE_DIR}/cmake/sanitizer-ignorelist.txt")
    endif()
    lorica_harden_target(${target})
endfunction()

set(PORTUS_SOURCE_DIR "" CACHE PATH "Provisioned Portus cpp source directory")
if(NOT TARGET portus::portus)
    if(NOT EXISTS "${PORTUS_SOURCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "Set PORTUS_SOURCE_DIR to the provisioned Portus cpp directory")
    endif()
    set(PORTUS_BUILD_TESTS OFF)
    set(PORTUS_BUILD_EXAMPLES OFF)
    add_subdirectory("${PORTUS_SOURCE_DIR}" portus SYSTEM)
endif()

add_library(vestigium_sink_core STATIC
    src/batch.cpp
    src/checkpoint_key.cpp
    src/record.cpp
    src/sources.cpp
    src/timestamp.cpp
    src/victoria_http.cpp)
target_include_directories(vestigium_sink_core PUBLIC include)
target_link_libraries(vestigium_sink_core PUBLIC portus::portus PRIVATE Lorica::boundary)
vestigium_setup_target(vestigium_sink_core)
# The generated Augur runtime converts char to unsigned char implicitly, and MSVC sees unused parameters in it (C4100).
# Its template is edited in Augur, so these files keep those warnings out of the errors.
set_source_files_properties(
    src/diagnostics.cpp src/export.cpp src/record.cpp src/victoria_http.cpp
    PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/wd4100;/wd4365>;$<$<CXX_COMPILER_ID:Clang>:-Wno-error=sign-conversion>")

if(WIN32)
    target_sources(vestigium_sink_core PRIVATE src/checkpoints.cpp src/diagnostics.cpp src/export.cpp src/source_identity.cpp)
    add_executable(vestigium-sink src/main.cpp)
    target_link_libraries(vestigium-sink PRIVATE vestigium_sink_core)
    vestigium_setup_target(vestigium-sink)
endif()

add_library(vestigium_reader STATIC
    src/log_directory.cpp
    src/log_reader.cpp
    src/log_record.cpp
    src/log_sweep.cpp
    src/log_tail.cpp
    src/regex/compiler.cpp
    src/regex/fold.cpp
    src/regex/matcher.cpp
    src/regex/regex.cpp
    src/regex/syntax.cpp)
target_include_directories(vestigium_reader PUBLIC include PRIVATE src)
target_link_libraries(vestigium_reader PUBLIC portus::portus)
vestigium_setup_target(vestigium_reader)

add_executable(vestigium src/cli/main.cpp src/cli/arguments.cpp src/cli/commands.cpp)
target_include_directories(vestigium PRIVATE src)
target_link_libraries(vestigium PRIVATE vestigium_reader)
vestigium_setup_target(vestigium)

option(VESTIGIUM_BUILD_FUZZERS "Build the libFuzzer programs (Clang)" OFF)
include(CTest)
if(BUILD_TESTING OR VESTIGIUM_BUILD_FUZZERS)
    add_subdirectory(fuzz)
endif()
if(BUILD_TESTING)
    add_executable(vestigium_sink_tests tests/sink_test.cpp)
    target_link_libraries(vestigium_sink_tests PRIVATE vestigium_sink_core)
    vestigium_setup_target(vestigium_sink_tests)
    add_test(NAME vestigium_sink_tests COMMAND vestigium_sink_tests)
    add_executable(vestigium_reader_tests tests/reader_test.cpp src/cli/arguments.cpp)
    target_include_directories(vestigium_reader_tests PRIVATE src)
    target_link_libraries(vestigium_reader_tests PRIVATE vestigium_reader)
    vestigium_setup_target(vestigium_reader_tests)
    add_test(NAME vestigium_reader_tests COMMAND vestigium_reader_tests)
    if(WIN32)
        add_executable(vestigium_sink_export_tests tests/export_test.cpp)
        target_include_directories(vestigium_sink_export_tests PRIVATE src)
        target_link_libraries(vestigium_sink_export_tests PRIVATE vestigium_sink_core)
        vestigium_setup_target(vestigium_sink_export_tests)
        add_test(NAME vestigium_sink_export_tests COMMAND vestigium_sink_export_tests)
    endif()
endif()

ludiars_cxx_check_targets(PREFIX vestigium MODE FATAL_ERROR)
