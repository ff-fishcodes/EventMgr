#include "action_dispatcher.h"

ActionDispatcher::ActionDispatcher(QObject* parent)
    : QObject(parent) {}

ActionDispatcher::~ActionDispatcher() {}

void ActionDispatcher::dispatch(const QString& eventId) {
    emit requested(eventId);
}

void ActionDispatcher::dispatchCompensation() {
    emit compensationRequested();
}
