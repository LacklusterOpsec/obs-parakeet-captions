# copy-runtime.cmake - copy the vendored runtime DLLs into the plugin data dir.
#
# Invoked from a POST_BUILD step. The runtime is built by its own project
# (native/build-runtime.ps1), which may use Ninja (single-config: files land in
# build/, build/bin/, build/parakeet/) or the Visual Studio generator
# (build/<Config>/...). Search recursively instead of assuming a layout.
#
# A missing runtime is a warning, not an error: the plugin still works with an
# explicitly configured library path.

if(NOT SRC OR NOT DST)
  message(FATAL_ERROR "copy-runtime.cmake: SRC and DST are required")
endif()

if(NOT EXISTS "${SRC}")
  message(WARNING "vendored runtime not found at ${SRC}; build it with native/build-runtime.ps1")
  return()
endif()

file(GLOB_RECURSE _all "${SRC}/*.dll")
set(_dlls "")
foreach(_f IN LISTS _all)
  get_filename_component(_name "${_f}" NAME)
  if(_name MATCHES "^(parakeet|pkc_ggml)[^/]*\\.dll$")
    list(APPEND _dlls "${_f}")
  endif()
endforeach()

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
