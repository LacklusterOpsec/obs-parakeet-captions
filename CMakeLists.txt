cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" OFF)
option(ENABLE_QT "Use Qt functionality" OFF)

include(compilerconfig)
include(defaults)
include(helpers)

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
                                           src/caption-worker.c src/parakeet-api.c src/parakeet-attrib.c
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
add_custom_target(check-api COMMAND parakeet-caption-api-tests
                  DEPENDS parakeet-caption-api-tests)

add_executable(parakeet-caption-attrib-tests
               tests/parakeet-attrib-test.c src/parakeet-api.c src/parakeet-attrib.c)
target_include_directories(parakeet-caption-attrib-tests PRIVATE src)
target_link_libraries(parakeet-caption-attrib-tests PRIVATE OBS::libobs)
add_custom_target(check-attrib COMMAND parakeet-caption-attrib-tests
                  DEPENDS parakeet-caption-attrib-tests)

if(MSVC)
  # <stdatomic.h> is gated behind this switch in MSVC's C17 mode.
  target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE /experimental:c11atomics)
  target_compile_options(parakeet-caption-audio-tests PRIVATE /experimental:c11atomics)
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
