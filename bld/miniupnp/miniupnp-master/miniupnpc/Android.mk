LOCAL_PATH := $(call my-dir)
include $(CLEAR_VARS)

LOCAL_MODULE := miniupnpc

LOCAL_CPPFLAGS := $(MY_CONF_LOCAL_CPPFLAGS) -Wall -W -Wstrict-prototypes -fno-common -DMINIUPNPC_SET_SOCKET_TIMEOUT -DMINIUPNPC_GET_SRC_ADDR -D_BSD_SOURCE -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=600

LOCAL_C_INCLUDES := $(LOCAL_PATH)/include $(LOCAL_PATH)
LOCAL_EXPORT_C_INCLUDES := $(LOCAL_PATH)/include

LOCAL_SRC_FILES := \
src/miniwget.c src/minixml.c src/igd_desc_parse.c src/minisoap.c src/miniupnpc.c src/upnpreplyparse.c src/upnpcommands.c src/upnperrors.c src/connecthostport.c src/portlistingparse.c src/receivedata.c src/upnpdev.c src/minissdpc.c src/addr_is_reserved.c

include $(BUILD_STATIC_LIBRARY)
