QT = core
#QT -= gui
CONFIG -= app_bundle

include(../$$DWYCO_CONFDIR/conf.pri)

SOURCES += \
    randobot.cpp \
    ../bld/miscsrc/dwyco_new_msg.cpp

DEFINES += DWYCO_THROW DWYCO_USE_STATIC_SQLITE
INCLUDEPATH += $${PWD}/../bld/dwcls $${PWD}/../bld/vc $${PWD}/../bld/cdc32 ../bld/miscsrc $${VCCFG_COMP}

linux-*|macx-* {

D = $${OUT_PWD}/../bld

LIBS += \
$${D}/cdc32/libcdc32.a \
$${D}/toxd/libtoxd.a \
$${D}/vc/libvc.a \
$${D}/crypto8/libcrypto8.a \
$${D}/dwcls/libdwcls.a \
$${D}/kazlib/libkazlib.a \
$${D}/ppm/libppm.a \
$${D}/pgm/libpgm.a \
$${D}/zlib/libzlib.a \
$${D}/jenkins/libjenkins.a \
$${D}/toxd/libtoxd.a \
-ldl

PRE_TARGETDEPS += \
$${D}/cdc32/libcdc32.a \
$${D}/toxd/libtoxd.a \
$${D}/vc/libvc.a \
$${D}/crypto8/libcrypto8.a \
$${D}/dwcls/libdwcls.a \
$${D}/kazlib/libkazlib.a \
$${D}/ppm/libppm.a \
$${D}/pgm/libpgm.a \
$${D}/zlib/libzlib.a \
$${D}/toxd/libtoxd.a \
$${D}/jenkins/libjenkins.a


QMAKE_CXX=ccache g++
QMAKE_CXXFLAGS_WARN_ON = -Wall -Wno-unused-parameter -Wno-reorder
DEFINES += LINUX VCCFG_FILE
#QMAKE_CXXFLAGS += -fsanitize=address
#QMAKE_LFLAGS += -fsanitize=address
#QMAKE_LFLAGS += --coverage
}

HEADERS += \
    dwyco_new_msg.h
