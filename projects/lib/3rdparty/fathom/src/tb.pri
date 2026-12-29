DEFINES += Z_PREFIX
CONFIG(release, debug|release):DEFINES += NDEBUG

# Atomic variables need C11. MSVC compiles the file as C++, which has them too.
win32-msvc* {
    QMAKE_CFLAGS += /TP
} else {
    QMAKE_CFLAGS += -std=gnu11
}
INCLUDEPATH += $$PWD
DEPENDPATH += $$PWD
SOURCES += $$PWD/tbprobe.c
HEADERS += $$PWD/tbprobe.h \
	$$PWD/tbconfig.h \
	$$PWD/stdendian.h
# Included by tbprobe.c
DISTFILES += $$PWD/tbchess.c
