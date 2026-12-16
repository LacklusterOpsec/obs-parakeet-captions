# copy-runtime.cmake - copy the vendored runtime into the plugin data dir.
#
# Invoked from a POST_BUILD step. SRC is a variant directory built by
# native/build-runtime.ps1, e.g. native/runtime/build/cuda13.5. Each variant's
# bin/ directory is a complete staged runtime (parakeet.dll, pkc_ggml*,
# cublas/cudart/vcomp140). Legacy/Visual Studio layouts fall back to a
# recursive search.
#
# A missing runtime is a warning, not an error: the plugin still works with an
# explicitly configured library path.

if(NOT SRC OR NOT DST)
  message(FATAL_ERROR "copy-runtime.cmake: SRC and DST are required")
endif()

if(NOT EXISTS "${SRC}")
  message(WARNING "vendored runtime not found at ${SRC}; build it with native/build-runtime.ps1 -CudaVersion <version>")
  return()
endif()

if(EXISTS "${SRC}/bin")
  file(GLOB _dlls "${SRC}/bin/*.dll")
else()
  file(GLOB_RECURSE _dlls "${SRC}/*.dll")
endif()

if(NOT _dlls)
  message(WARNING "no runtime DLLs under ${SRC}; build it with native/build-runtime.ps1")
  return()
endif()

file(MAKE_DIRECTORY "${DST}")
foreach(_f IN LISTS _dlls)
  file(COPY "${_f}" DESTINATION "${DST}")
endforeach()

list(LENGTH _dlls _count)
message(STATUS "Copied ${_count} runtime DLL(s) to ${DST}")
