add_compile_definitions(VCCFG_FILE)
add_compile_definitions(DWYCO_VC_CONV)
add_compile_definitions($<$<CONFIG:Debug>:DWYCO_DEBUG>)

set(VCCFG_COMP ${CMAKE_CURRENT_SOURCE_DIR}/../../${DWYCO_CONFDIR})
# Determine the host platform
if(UNIX)
	add_definitions(-DLINUX)
	add_compile_options(-Wall -Wno-unused-parameter -Wno-reorder -Wno-unused-variable -Wno-unused-function)
endif()

if(APPLE)
    # Set compiler definitions for macOS
    add_definitions(-DMACOSX)
endif()


