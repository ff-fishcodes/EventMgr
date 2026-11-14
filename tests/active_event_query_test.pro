QT += core testlib
QT -= gui
TEMPLATE = app
CONFIG += console c++11 testcase
TARGET = test_active_event_query

SOURCES += \
    test_active_event_query.cpp \
    ../backend/external_api.cpp \
    ../backend/event_manager.cpp \
    ../backend/config_manager.cpp \
    ../backend/linkage_engine.cpp \
    ../backend/action_dispatcher.cpp \
    ../backend/system_events.cpp \
    ../backend/stubs/alarm_catalog.cpp \
    ../backend/stubs/socket_server.cpp \
    ../backend/stubs/log_writer.cpp

HEADERS += ../backend/action_dispatcher.h
INCLUDEPATH += .. ../backend
