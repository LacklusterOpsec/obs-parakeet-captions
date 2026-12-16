cmake_minimum_required(VERSION 3.28)

# Portable default: cubins for Turing 86 / Ada 89 / Blackwell 120a, 121a plus
# PTX for 75 / 80 / 90 so the driver can JIT on Turing, Ampere and Hopper.
# Override with -DPARAKEET_CUDA_ARCHITECTURES=native for a quick build for the
# local GPU only (that is what development builds used to do implicitly).
set(PARAKEET_CUDA_ARCHITECTURES "75-virtual,80-virtual,86-real,89-real,90-virtual,120a-real,121a-real" CACHE STRING
    "Comma-separated CUDA architectures. Use 'native' to compile only for the build GPU.")

string(REPLACE " " "" _pk_cuda_architectures "${PARAKEET_CUDA_ARCHITECTURES}")
if(_pk_cuda_architectures STREQUAL "native")
    # Set before project() enables CUDA: the VS generator errors on an empty
    # architecture list.
    set(CMAKE_CUDA_ARCHITECTURES native CACHE STRING "CUDA architectures" FORCE)
else()
    string(REPLACE "," ";" _pk_cuda_architectures "${_pk_cuda_architectures}")
    set(CMAKE_CUDA_ARCHITECTURES "${_pk_cuda_architectures}" CACHE STRING "CUDA architectures" FORCE)
endif()

project(parakeet_runtime LANGUAGES C CXX CUDA)

# Builds the vendored parakeet.cpp runtime as its own project, with renamed
# shared libraries (pkc_ggml*) so they cannot collide with another plugin's
# ggml.dll. Kept separate from the OBS plugin build: mixing the two in one
# CMake tree lets OBS's MSVC-only compile options leak into CUDA and makes the
# generated projects depend on the parent's generation state.
#
#   pwsh -File native/build-runtime.ps1
#   pwsh -File native/build-runtime.ps1 -CudaArchitectures native   # build-GPU only

if(NOT PARAKEET_SOURCE_DIR)
    message(FATAL_ERROR
        "PARAKEET_SOURCE_DIR is required (run native/fetch-runtime.ps1)")
endif()
if(NOT EXISTS "${PARAKEET_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "no CMakeLists.txt in ${PARAKEET_SOURCE_DIR}")
endif()

set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
set(GGML_CUDA ON CACHE BOOL "" FORCE)
set(GGML_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(PARAKEET_GGML_CUDA ON CACHE BOOL "" FORCE)
set(PARAKEET_SHARED ON CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_TESTS OFF CACHE BOOL "" FORCE)

add_subdirectory("${PARAKEET_SOURCE_DIR}" parakeet)

# Unique base names: import libraries follow OUTPUT_NAME, so parakeet.dll's
# import table references pkc_ggml*.dll.
foreach(_target ggml ggml-base ggml-cpu ggml-cuda)
    if(TARGET ${_target})
        set_target_properties(${_target} PROPERTIES OUTPUT_NAME "pkc_${_target}")
    endif()
endforeach()

# Upstream compiles CUDA with -Werror all-warnings; newer nvcc/MSVC warn inside
# ggml's own kernels, which must not fail a vendored build.
if(TARGET ggml-cuda)
    get_target_property(_opts ggml-cuda COMPILE_OPTIONS)
    if(_opts)
        set(_fixed "")
        foreach(_opt IN LISTS _opts)
            string(REPLACE "-Werror all-warnings" "" _opt "${_opt}")
            list(APPEND _fixed "${_opt}")
        endforeach()
        set_target_properties(ggml-cuda PROPERTIES COMPILE_OPTIONS "${_fixed}")
    endif()
endif()
