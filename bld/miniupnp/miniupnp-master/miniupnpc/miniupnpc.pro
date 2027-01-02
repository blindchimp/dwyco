TEMPLATE = lib
CONFIG += staticlib
CONFIG -= qt
include($$PWD/../../../../$$DWYCO_CONFDIR/conf.pri)

INCLUDEPATH += $$PWD/include $$PWD

linux-*:QMAKE_CFLAGS += -fPIC -Wall -W -Wstrict-prototypes -fno-common -DMINIUPNPC_SET_SOCKET_TIMEOUT -DMINIUPNPC_GET_SRC_ADDR -D_BSD_SOURCE -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=600
win32-*:DEFINES += MINIUPNP_STATICLIB

SOURCES = \
src/miniwget.c src/minixml.c src/igd_desc_parse.c src/minisoap.c src/miniupnpc.c src/upnpreplyparse.c src/upnpcommands.c src/upnperrors.c src/connecthostport.c src/portlistingparse.c src/receivedata.c src/upnpdev.c src/minissdpc.c src/addr_is_reserved.c
