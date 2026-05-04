QT += widgets serialport

qtHaveModule(serialbus) {
    QT += serialbus
    DEFINES += HAS_QT_SERIALBUS
}

win32: LIBS += -lwinusb -lsetupapi

CONFIG += c++17

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    bmsdatamodel.cpp \
    bmsprotocol.cpp \
    cantransport.cpp \
    commandlogger.cpp \
    main.cpp \
    mainwindow.cpp

HEADERS += \
    bmsdatamodel.h \
    bmsprotocol.h \
    canframedata.h \
    cantransport.h \
    commandlogger.h \
    mainwindow.h

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
