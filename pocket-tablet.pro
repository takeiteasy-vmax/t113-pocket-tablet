QT += core gui widgets multimedia multimediawidgets network concurrent
CONFIG += c++14
TEMPLATE = app
TARGET = pocket-tablet
SOURCES += src/main.cpp src/cedarplayer.cpp src/wifi.cpp
HEADERS += src/cedarplayer.h src/wifi.h
target.path = /usr/bin
INSTALLS += target
