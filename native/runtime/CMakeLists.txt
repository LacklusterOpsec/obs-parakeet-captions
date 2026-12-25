cmake_minimum_required(VERSION 3.28)

# Runtime backend: cuda (default) builds the CUDA variants; vulkan builds the
# portable Vulkan backend. Kept separate so each runtime package has a single
# unambiguous GPU backend.
set(PKC_RUNTIME_BACKEND "cuda" CACHE STRING "Runtime backend: cuda or vulkan")
set_property(CACHE PKC_RUNTIME_BACKEND PROPERTY STRINGS cuda vulkan)
if(NOT PKC_RUNTIME_BACKEND MATCHES "^(cuda|vulkan)$")
    message(FATAL_ERROR "PKC_RUNTIME_BACKEND must be 'cuda' or 'vulkan' (got '${PKC_RUNTIME_BACKEND}')")
endif()

if(PKC_RUNTIME_BACKEND STREQUAL "cuda")
    # Portable default for a direct CMake configure: modern CUDA 13.x list.
    # native/build-runtime.ps1 selects the right list for the toolkit (12.9 adds
    # the pre-Turing virtual architectures and 121a-real; use it for distribution).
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
else()
    project(parakeet_runtime LANGUAGES C CXX)
endif()

# Builds the vendored parakeet.cpp runtime as its own project, with renamed
# shared libraries (pkc_ggml*) so they cannot collide with another plugin's
# ggml.dll. Kept separate from the OBS plugin build: mixing the two in one
# CMake tree lets OBS's MSVC-only compile options leak into CUDA and makes the
# generated projects depend on the parent's generation state.
#
#   pwsh -File native/build-runtime.ps1
#   pwsh -File native/build-runtime.ps1 -CudaArchitectures native   # build-GPU only
#   pwsh -File native/build-runtime.ps1 -Backend vulkan

if(NOT PARAKEET_SOURCE_DIR)
    message(FATAL_ERROR
        "PARAKEET_SOURCE_DIR is required (run native/fetch-runtime.ps1)")
endif()
if(NOT EXISTS "${PARAKEET_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "no CMakeLists.txt in ${PARAKEET_SOURCE_DIR}")
endif()

set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
set(GGML_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
set(PARAKEET_SHARED ON CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(PARAKEET_BUILD_TESTS OFF CACHE BOOL "" FORCE)

if(PKC_RUNTIME_BACKEND STREQUAL "cuda")
    set(GGML_CUDA ON CACHE BOOL "" FORCE)
    set(GGML_VULKAN OFF CACHE BOOL "" FORCE)
    set(PARAKEET_GGML_CUDA ON CACHE BOOL "" FORCE)
    set(PARAKEET_GGML_VULKAN OFF CACHE BOOL "" FORCE)
else()
    set(GGML_CUDA OFF CACHE BOOL "" FORCE)
    set(GGML_VULKAN ON CACHE BOOL "" FORCE)
    set(PARAKEET_GGML_CUDA OFF CACHE BOOL "" FORCE)
    set(PARAKEET_GGML_VULKAN ON CACHE BOOL "" FORCE)
endif()

add_subdirectory("${PARAKEET_SOURCE_DIR}" parakeet)

# Stable C wrappers for enumerating and selecting the runtime compute device.
# Kept in this project so the pinned parakeet.cpp checkout stays untouched.
if(TARGET parakeet)
    target_sources(parakeet PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/device_api.cpp")
    target_include_directories(parakeet PRIVATE
        "${PARAKEET_SOURCE_DIR}/src"
        "${PARAKEET_SOURCE_DIR}/third_party/ggml/include")
endif()

# Unique base names: import libraries follow OUTPUT_NAME, so parakeet.dll's
# import table references pkc_ggml*.dll.
set(_pk_ggml_targets ggml ggml-base ggml-cpu)
if(TARGET ggml-cuda)
    list(APPEND _pk_ggml_targets ggml-cuda)
endif()
if(TARGET ggml-vulkan)
    list(APPEND _pk_ggml_targets ggml-vulkan)
endif()
foreach(_target IN LISTS _pk_ggml_targets)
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
