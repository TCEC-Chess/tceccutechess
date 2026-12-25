# Reset mobility tablebases. Needs POSIX and liblzma
unix {
	DEFINES += USE_RMOB
	INCLUDEPATH += $$PWD
	DEPENDPATH += $$PWD
	SOURCES += $$PWD/rmobprobe.c
	HEADERS += $$PWD/rmobprobe.h
	QMAKE_CFLAGS += -std=gnu11
}
