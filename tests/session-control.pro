QT = core network gui
DEFINES += RENDERSEAT_SESSION_CONTROL_TEST
CONFIG += c++17 console
CONFIG -= app_bundle
TARGET = session-control-test
INCLUDEPATH += ../app
SOURCES += session-control.cpp ../app/streaming/sessioncontrol.cpp

macx:!disable-prebuilts {
    INCLUDEPATH += ../libs/mac/include/SDL2
    LIBS += -L$$PWD/../libs/mac/lib -lSDL2
    QMAKE_RPATHDIR += $$PWD/../libs/mac/lib
} else {
    CONFIG += link_pkgconfig
    PKGCONFIG += sdl2
}
