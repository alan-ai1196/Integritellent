# FindCEF.cmake - minimal CEF finder for CEF binary distribution
# Exposes:
#   CEF_FOUND
#   CEF_ROOT (input/derived)
#   plus variables/macros from cef_variables.cmake / cef_macros.cmake

if (NOT DEFINED CEF_ROOT OR CEF_ROOT STREQUAL "")
  if (DEFINED AW_CEF_ROOT AND NOT AW_CEF_ROOT STREQUAL "")
    set(CEF_ROOT "${AW_CEF_ROOT}")
  else()
    set(CEF_ROOT "${CMAKE_CURRENT_LIST_DIR}/../third_party/cef")
  endif()
endif()

if (NOT EXISTS "${CEF_ROOT}/include/cef_version.h")
  set(CEF_FOUND FALSE)
  message(FATAL_ERROR "CEF not found at '${CEF_ROOT}'. Set -DAW_CEF_ROOT=... (or -DCEF_ROOT=...) to the extracted CEF binary distribution root.")
endif()

# Some CEF cmake scripts guard against direct include and expect find_package() path.
# Setting CEF_FOUND early satisfies that guard.
set(CEF_FOUND TRUE)
set(_CEF_ROOT_EXPLICIT 1)

# cef_variables.cmake uses _CEF_ROOT internally
set(_CEF_ROOT "${CEF_ROOT}")

include("${CEF_ROOT}/cmake/cef_variables.cmake")
include("${CEF_ROOT}/cmake/cef_macros.cmake")
