cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Widgets Core)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.c src/caption-filter.c src/caption-text.c
                                           src/caption-publisher.c src/caption-worker.c src/stream-state.c src/attrib-map.c
                                           src/parakeet-api.c src/parakeet-attrib.c src/model-catalog.c
                                           src/model-store.c src/model-download.c src/sha256.c
                                           src/model-manager.c src/attrib-parse.c src/rolling-audio.c src/speaker-map.c src/speaker-bank.c src/status-text.c src/manager-dialog.cpp
                                           src/srt-writer.c src/audio-ring.c src/audio-tap.c)

# Host-free tests for the audio tap: no OBS, no model.
enable_testing()
add_executable(parakeet-caption-audio-tests tests/audio-tap-test.c src/audio-ring.c src/audio-tap.c)
target_include_directories(parakeet-caption-audio-tests PRIVATE src)
add_test(NAME audio-tap COMMAND parakeet-caption-audio-tests)
add_custom_target(check-audio COMMAND parakeet-caption-audio-tests
                  DEPENDS parakeet-caption-audio-tests)

add_executable(parakeet-caption-api-tests tests/parakeet-api-test.c src/parakeet-api.c)
target_include_directories(parakeet-caption-api-tests PRIVATE src)
target_link_libraries(parakeet-caption-api-tests PRIVATE OBS::libobs)
add_test(NAME parakeet-api COMMAND parakeet-caption-api-tests)

add_executable(parakeet-caption-stream-state-tests tests/stream-state-test.c src/stream-state.c)
target_include_directories(parakeet-caption-stream-state-tests PRIVATE src)
add_test(NAME stream-state COMMAND parakeet-caption-stream-state-tests)

add_executable(parakeet-caption-attrib-map-tests tests/attrib-map-test.c src/attrib-map.c)
target_include_directories(parakeet-caption-attrib-map-tests PRIVATE src)
add_test(NAME attrib-map COMMAND parakeet-caption-attrib-map-tests)

# Host-only parsers for the VAD and diarization documents; no library needed.
add_executable(parakeet-caption-attrib-parse-tests
               tests/attrib-parse-test.c src/attrib-parse.c)
add_executable(parakeet-caption-rolling-tests
               tests/rolling-audio-test.c src/rolling-audio.c)
target_include_directories(parakeet-caption-rolling-tests PRIVATE src)
add_executable(parakeet-caption-speaker-tests
               tests/speaker-map-test.c src/speaker-map.c)
target_include_directories(parakeet-caption-speaker-tests PRIVATE src)
target_include_directories(parakeet-caption-attrib-parse-tests PRIVATE src)

add_custom_target(check-api
                  COMMAND parakeet-caption-api-tests
                  COMMAND parakeet-caption-stream-state-tests
                  COMMAND parakeet-caption-attrib-map-tests
                  COMMAND parakeet-caption-attrib-parse-tests
                  COMMAND parakeet-caption-rolling-tests
                  COMMAND parakeet-caption-speaker-tests
                  COMMAND parakeet-caption-speaker-bank-tests
                  COMMAND parakeet-caption-status-tests
                  DEPENDS parakeet-caption-api-tests parakeet-caption-stream-state-tests
                          parakeet-caption-attrib-map-tests parakeet-caption-attrib-parse-tests
                          parakeet-caption-rolling-tests parakeet-caption-speaker-tests
                          parakeet-caption-speaker-bank-tests parakeet-caption-status-tests)

add_executable(parakeet-caption-status-tests tests/status-text-test.c src/status-text.c)
target_include_directories(parakeet-caption-status-tests PRIVATE src)

add_executable(parakeet-caption-speaker-bank-tests
               tests/speaker-bank-test.c src/speaker-bank.c)
target_include_directories(parakeet-caption-speaker-bank-tests PRIVATE src)
if(NOT MSVC)
  target_link_libraries(parakeet-caption-speaker-bank-tests PRIVATE m)
endif()

add_executable(parakeet-caption-speaker-embed-tests
               tests/speaker-embed-test.c src/parakeet-api.c src/parakeet-attrib.c)
target_include_directories(parakeet-caption-speaker-embed-tests PRIVATE src)
target_link_libraries(parakeet-caption-speaker-embed-tests PRIVATE OBS::libobs)

add_executable(parakeet-caption-attrib-tests
               tests/parakeet-attrib-test.c src/parakeet-api.c src/parakeet-attrib.c)
target_include_directories(parakeet-caption-attrib-tests PRIVATE src)
target_link_libraries(parakeet-caption-attrib-tests PRIVATE OBS::libobs)
add_custom_target(check-attrib COMMAND parakeet-caption-attrib-tests
                  DEPENDS parakeet-caption-attrib-tests)

add_executable(parakeet-caption-catalog-tests tests/model-catalog-test.c src/model-catalog.c)
target_include_directories(parakeet-caption-catalog-tests PRIVATE src)
target_link_libraries(parakeet-caption-catalog-tests PRIVATE winhttp)
add_custom_target(check-catalog COMMAND parakeet-caption-catalog-tests
                  DEPENDS parakeet-caption-catalog-tests)

add_executable(parakeet-caption-sha256-tests tests/sha256-test.c src/sha256.c)
target_include_directories(parakeet-caption-sha256-tests PRIVATE src)
add_custom_target(check-sha256 COMMAND parakeet-caption-sha256-tests
                  DEPENDS parakeet-caption-sha256-tests)

add_executable(parakeet-caption-download-tests
               tests/downloader-test.c src/model-download.c src/model-store.c src/sha256.c)
target_include_directories(parakeet-caption-download-tests PRIVATE src)
target_link_libraries(parakeet-caption-download-tests PRIVATE winhttp shell32)
add_custom_target(check-download COMMAND parakeet-caption-download-tests
                  DEPENDS parakeet-caption-download-tests)

add_executable(parakeet-caption-model-store-tests
               tests/model-store-test.c src/model-store.c src/sha256.c)
target_include_directories(parakeet-caption-model-store-tests PRIVATE src)
target_link_libraries(parakeet-caption-model-store-tests PRIVATE shell32)
add_test(NAME model-store COMMAND parakeet-caption-model-store-tests)
set_tests_properties(model-store PROPERTIES
                     ENVIRONMENT "PC_MODELS_DIR=${CMAKE_BINARY_DIR}/models-test")
add_custom_target(check-model-store
                  COMMAND ${CMAKE_COMMAND} -E env "PC_MODELS_DIR=${CMAKE_BINARY_DIR}/models-test"
                          $<TARGET_FILE:parakeet-caption-model-store-tests>
                  DEPENDS parakeet-caption-model-store-tests)

# The plugin uses the catalogue and the downloader from its properties pane.
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE winhttp shell32)

if(MSVC)
  # <stdatomic.h> is gated behind this switch in MSVC's C17 mode.
  target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE /experimental:c11atomics)
  target_compile_options(parakeet-caption-audio-tests PRIVATE /experimental:c11atomics)
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

# ---------------------------------------------------------------------------
# Vendored parakeet runtime
#
# Built as its own CMake project (native/build-runtime.ps1) so OBS's MSVC-only
# options never reach CUDA and the plugin build stays independent. The runtime's
# shared libraries are renamed pkc_ggml*, so their base names cannot collide
# with another plugin shipping ggml.dll. This step copies the built runtime next
# to the plugin data; missing runtime is a warning, not a build failure.
# ---------------------------------------------------------------------------
set(PKC_RUNTIME_VARIANT "cuda13.5" CACHE STRING
    "Vendored runtime variant to copy into rundir (native/runtime/build/<variant>)")
set(_runtime_dst "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/obs-parakeet-captions/bin")
set(_runtime_src "${CMAKE_CURRENT_SOURCE_DIR}/native/runtime/build/${PKC_RUNTIME_VARIANT}")

add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
  COMMAND ${CMAKE_COMMAND}
          "-DSRC=${_runtime_src}"
          "-DDST=${_runtime_dst}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy-runtime.cmake"
  COMMENT "Copying the vendored parakeet runtime (if built)")
