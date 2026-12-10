QT += widgets serialport charts sql

CONFIG += c++17

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    crc16.cpp \
    curvedialog.cpp \
    datastore.cpp \
    framparser.cpp \
    historydialog.cpp \
    historymodel.cpp \
    main.cpp \
    modbus.cpp \
    modbusmaster.cpp \
    widget.cpp

HEADERS += \
    crc16.h \
    curvedialog.h \
    datastore.h \
    framparser.h \
    historydialog.h \
    historymodel.h \
    modbus.h \
    modbusmaster.h \
    widget.h

FORMS += \
    widget.ui

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
