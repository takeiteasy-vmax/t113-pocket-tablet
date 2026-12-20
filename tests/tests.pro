QT += core testlib
CONFIG += c++14 testcase console
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tablet-tests
SOURCES += test_tablet.cpp ../src/wifi.cpp ../src/cedarplayer.cpp
HEADERS += ../src/wifi.h ../src/cedarplayer.h
INCLUDEPATH += ../src
