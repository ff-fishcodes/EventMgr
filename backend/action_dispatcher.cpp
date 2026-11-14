#include "action_dispatcher.h"

ActionDispatcher::ActionDispatcher(QObject* parent)
    : QObject(parent) {}

ActionDispatcher::~ActionDispatcher() {}

void ActionDispatcher::dispatch() {
    emit requested();
}
