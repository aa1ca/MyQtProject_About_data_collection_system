QT       += core gui
QT       += network
QT       += sql
QT       += charts
greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17

DESTDIR = ./build

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    boardworker.cpp \
    database.cpp \
    device1.cpp \
    device2.cpp \
    device3.cpp \
    logindialog.cpp \
    main.cpp \
    mainwindow.cpp \
    monitor.cpp \
    plcworker.cpp \
    weibull.cpp

HEADERS += \
    boardworker.h \
    database.h \
    device1.h \
    device2.h \
    device3.h \
    logindialog.h \
    mainwindow.h \
    monitor.h \
    plcworker.h \
    weibull.h

FORMS += \
    mainwindow.ui

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target

RESOURCES += \
    res.qrc
