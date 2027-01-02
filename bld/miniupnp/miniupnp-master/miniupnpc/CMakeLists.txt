cmake_minimum_required(VERSION 3.14)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../../../${DWYCO_CONFDIR}/conf.cmake)

project(miniupnpc LANGUAGES C)
if(UNIX AND LINUX)
add_compile_options( -fPIC -Wall -W -Wstrict-prototypes -fno-common )
add_compile_definitions( MINIUPNPC_SET_SOCKET_TIMEOUT MINIUPNPC_GET_SRC_ADDR _BSD_SOURCE _DEFAULT_SOURCE _XOPEN_SOURCE=600)
endif()

if(WIN32)
add_compile_definitions(MINIUPNP_STATICLIB)
endif()


add_library(miniupnpc OBJECT
src/miniwget.c src/minixml.c src/igd_desc_parse.c src/minisoap.c src/miniupnpc.c src/upnpreplyparse.c src/upnpcommands.c src/upnperrors.c src/connecthostport.c src/portlistingparse.c src/receivedata.c src/upnpdev.c src/minissdpc.c src/addr_is_reserved.c
)

target_include_directories(miniupnpc PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(miniupnpc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

#install(TARGETS miniupnpc DESTINATION lib)
