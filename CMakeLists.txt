cmake_minimum_required (VERSION 3.20)
project (ROMP-v2)

set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
LIST(FIND CMAKE_PLATFORM_IMPLICIT_LINK_DIRECTORIES 
    "${CMAKE_INSTALL_PREFIX}/lib" isSystemDir)
IF("${isSystemDir}" STREQUAL "-1")
  set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/lib")
ENDIF()

option(ROMP_BUILD_INSTRUMENT_CLIENT "Build the Dyninst instrumentation client" ON)
if(ROMP_BUILD_INSTRUMENT_CLIENT)
  add_subdirectory(InstrumentClient)
endif()
add_subdirectory (RompLib)
