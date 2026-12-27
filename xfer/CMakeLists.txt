# WARNING: DO NOT USE THIS, use the qmake build instead

cmake_minimum_required(VERSION 3.14)

project(xfer LANGUAGES CXX)

set(DWYCO_CONFDIR xfer_cmake)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(${CMAKE_CURRENT_SOURCE_DIR}/../${DWYCO_CONFDIR}/conf.cmake)
include(subdirs.cmake)

# Create the executable
add_executable(xfer)
target_sources(xfer PRIVATE xfer.cc)

# Set the include directories
include_directories(
    ${VCCFG_COMP}
    ${CMAKE_CURRENT_SOURCE_DIR}/../bld/dwcls
    ${CMAKE_CURRENT_SOURCE_DIR}/../bld/vc
)

if(APPLE)
    include_directories(/Users/dwight/syncdev/keys)
else()
    include_directories( /home/dwight/syncdev/keys)
endif()

if(UNIX)
    set(LIBS vc dwcls jenkins kazlib crypto8)
    target_link_options(xfer PRIVATE -static)
endif()
target_link_libraries(xfer PRIVATE ${LIBS})

