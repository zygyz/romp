find_package(glog REQUIRED)
find_path(OMPT_PATH omp-tools.h HINTS ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES} REQUIRED)

file(GLOB SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(romp SHARED ${SOURCES})
target_compile_features(romp PRIVATE cxx_std_17)
target_include_directories(romp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${OMPT_PATH})
target_link_libraries(romp PRIVATE glog::glog)

install(TARGETS romp LIBRARY DESTINATION lib)
