# patch-parakeet.cmake - make parakeet.cpp embeddable via FetchContent.
#
# Its CMakeLists uses ${CMAKE_SOURCE_DIR} for in-tree paths. Embedded with
# add_subdirectory, CMAKE_SOURCE_DIR is this plugin's root, so the dr_wav
# include directory and the ggml patch script resolve to the wrong tree. Point
# them at parakeet's own source directory instead.
#
# Idempotent: a second run finds nothing to replace.

if(NOT SRC)
  message(FATAL_ERROR "patch-parakeet.cmake: SRC is not set")
endif()

set(_file "${SRC}/CMakeLists.txt")
if(NOT EXISTS "${_file}")
  message(FATAL_ERROR "patch-parakeet.cmake: ${_file} not found")
endif()

file(READ "${_file}" _content)

# Literal text, not variables: this runs with `cmake -P`, where both are unset.
set(_from "\${CMAKE_SOURCE_DIR}")
set(_to "\${CMAKE_CURRENT_SOURCE_DIR}")
string(REPLACE "${_from}" "${_to}" _content "${_content}")
file(WRITE "${_file}" "${_content}")

# ggml-cuda compiles with -Werror all-warnings. Newer nvcc/MSVC emit warnings
# inside ggml's own kernel templates (e.g. an unused "slot_map"), which fail the
# build for no reason. Drop the flag from every vendored ggml copy.
set(_cuda_files
    "${SRC}/third_party/ggml/src/ggml-cuda/CMakeLists.txt"
    "${SRC}/third_party/ced.cpp/third_party/ggml/src/ggml-cuda/CMakeLists.txt"
    "${SRC}/third_party/voice-detect.cpp/third_party/ggml/src/ggml-cuda/CMakeLists.txt")

foreach(_cuda IN LISTS _cuda_files)
  if(EXISTS "${_cuda}")
    file(READ "${_cuda}" _cuda_content)
    string(REPLACE "list(APPEND CUDA_FLAGS -Werror all-warnings)"
                   "# vendored: -Werror all-warnings removed (see patch-parakeet.cmake)"
                   _cuda_content "${_cuda_content}")
    file(WRITE "${_cuda}" "${_cuda_content}")
  endif()
endforeach()
