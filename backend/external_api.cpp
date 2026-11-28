#include "external_api.h"
#include "event_manager.h"
#include "config_manager.h"
#include "linkage_engine.h"
#include "stubs/log_writer.h"
#include "system_events.h"
#include <algorithm>
#include <sstream>
#include <utility>

ExternalAPI* ExternalAPI::instance_ = NULL;

ExternalAPI::ActionInfo::ActionInfo()
    : enabled(false), available(false), compensable(false), reversible(false) {}

ExternalAPI::ActionInfo::ActionInfo(
        const std::string& actionName,
        const std::string& actionDisplayName,
        bool actionEnabled, bool actionAvailable,
        bool actionCompensable, bool actionReversible)
    : name(actionName),
      displayName(actionDisplayName),
      enabled(actionEnabled),
      available(actionAvailable),
      compensable(actionCompensable),
      reversible(actionReversible) {}

ExternalAPI::ActionInfo::~ActionInfo() {}

ExternalAPI::EventActionGroups::EventActionGroups() {}

ExternalAPI::EventActionGroups::~EventActionGroups() {}

ExternalAPI::ActionCloseRequest::ActionCloseRequest(
        const EventId& closureEventId,
        const std::string& closureActionName,
        bool shouldRevert)
    : eventId(closureEventId),
      actionName(closureActionName),
      revoke(shouldRevert) {}

ExternalAPI& ExternalAPI::instance() { return *instance_; }
void ExternalAPI::setInstance(ExternalAPI* api) { instance_ = api; }

ExternalAPI::ExternalAPI(EventManager& eventMgr, ConfigManager& configMgr)
    : eventMgr_(eventMgr), configMgr_(configMgr) {}

Event ExternalAPI::createAlarm(const std::string& deviceName, int frameID,
                                const std::string& alarmField,
                                EventLevel level,
                                const std::string& description) {
    Event event;
    event.deviceName    = deviceName;
    event.frameID       = frameID;
    event.alarmField    = alarmField;
    event.description   = description;
    event.originalLevel = level;
    event.effectiveLevel = level;
    event.state         = EventState::Active;

    std::ostringstream oss;
    oss << deviceName << "-" << frameID << "-" << alarmField;
    event.id = oss.str();

    return event;
}

void ExternalAPI::triggerAlarm(const std::string& deviceName, int frameID,
                                 const std::string& alarmField, bool isActive,
                                 EventLevel fallbackLevel) {
    if (!isActive) {
        clearEvent(deviceName, frameID, alarmField);
        return;
    }

    std::ostringstream idStr;
    idStr << deviceName << "-" << frameID << "-" << alarmField;
    std::string targetId = idStr.str();

    // 统一查已注册的报警定义（设备+系统）
    const AlarmDef* def = findAlarmDef(targetId);
    if (def) {
        Event event = createAlarm(deviceName, frameID, alarmField,
                                  def->originalLevel, def->description);
        event.source = def->isSystem ? EventSource::System : EventSource::Device;
        addEvent(event);
        return;
    }

    // 未定义 → 用 fallbackLevel，标记 Unknown，记日志
    {
        std::ostringstream warn;
        warn << "事件未在目录/系统事件中定义: " << targetId
             << "，使用等级=" << static_cast<int>(fallbackLevel);
        LogWriter::write(warn.str());
    }
    Event fallback = createAlarm(deviceName, frameID, alarmField, fallbackLevel, alarmField);
    fallback.source = EventSource::Unknown;
    addEvent(fallback);
}

void ExternalAPI::addEvent(const Event& event) {
    eventMgr_.processAddEvent(event);
}

void ExternalAPI::registerAlarmDef(const std::string& deviceName, int frameID,
                                     const std::string& alarmField,
                                     const std::string& description,
                                     EventLevel level, bool isSystem) {
    ::registerAlarmDef(deviceName, frameID, alarmField, description, level, isSystem);
}

bool ExternalAPI::registerAction(const std::string& name,
                                 const std::string& displayName,
                                 std::function<void()> callback) {
    return LinkageEngine::instance().registerAction(
        name, displayName, std::move(callback));
}

bool ExternalAPI::registerAction(const std::string& name,
                                 const std::string& displayName,
                                 std::function<void()> callback,
                                 std::function<void()> compensation) {
    return LinkageEngine::instance().registerAction(
        name, displayName, std::move(callback), std::move(compensation));
}

bool ExternalAPI::registerAction(const std::string& name,
                                 const std::string& displayName,
                                 QObject* executionContext,
                                 std::function<void()> callback) {
    return LinkageEngine::instance().registerAction(
        name, displayName, executionContext, std::move(callback));
}

bool ExternalAPI::registerAction(const std::string& name,
                                 const std::string& displayName,
                                 QObject* executionContext,
                                 std::function<void()> callback,
                                 std::function<void()> compensation) {
    return LinkageEngine::instance().registerAction(
        name, displayName, executionContext,
        std::move(callback), std::move(compensation));
}

bool ExternalAPI::isActionAvailable(const std::string& actionName) const {
    return LinkageEngine::instance().isActionAvailable(actionName);
}

void ExternalAPI::configureEvent(const std::string& eventId,
                                  const std::vector<std::string>& activeNames,
                                  const std::vector<std::string>& clearNames) {
    LinkageEngine::instance().configureEvent(eventId, activeNames, clearNames);
}

void ExternalAPI::setLevelDefault(EventLevel level,
                                   const std::vector<std::string>& activeActions,
                                   const std::vector<std::string>& clearActions) {
    LinkageEngine::instance().setLevelDefault(level, activeActions, clearActions);
}

void ExternalAPI::setLinkageFallback(FallbackCallback callback) {
    LinkageEngine::instance().setFallback(std::move(callback));
}

void ExternalAPI::setEventActionEnabled(const EventId& eventId,
                                        const std::string& actionName,
                                        bool isActive, bool enabled) {
    configMgr_.setActionEnabled(eventId, actionName, isActive, enabled);
}

bool ExternalAPI::isEventActionEnabled(const EventId& eventId,
                                       const std::string& actionName,
                                       bool isActive) const {
    return LinkageEngine::instance().isEventActionEnabled(
        eventId, actionName, isActive);
}

void ExternalAPI::closeActiveActions(
        const std::vector<ActionCloseRequest>& closures) {
    std::vector<LinkageEngine::ActionCloseRequest> engineClosures;
    for (std::vector<ActionCloseRequest>::const_iterator it = closures.begin();
         it != closures.end(); ++it) {
        engineClosures.push_back(LinkageEngine::ActionCloseRequest(
            it->eventId, it->actionName, it->revoke));
    }
    LinkageEngine::instance().closeActiveActions(engineClosures);
}

void ExternalAPI::clearEvent(const std::string& deviceName, int frameID,
                              const std::string& alarmField) {
    eventMgr_.processClearEvent(deviceName, frameID, alarmField);
}

void ExternalAPI::clearEvent(const std::string& eventId) {
    eventMgr_.processClearEvent(eventId);
}

std::vector<Event> ExternalAPI::getActiveEvents() const {
    std::vector<Event> events = eventMgr_.getActiveEvents();
    for (Event& event : events) {
        event.effectiveLevel = configMgr_.getEffectiveLevel(event.id, event.originalLevel);
    }
    return events;
}

std::vector<Event> ExternalAPI::getActiveEvents(const std::string& deviceName) const {
    std::vector<Event> events = getActiveEvents();
    events.erase(std::remove_if(events.begin(), events.end(),
        [&deviceName](const Event& event) { return event.deviceName != deviceName; }),
        events.end());
    return events;
}

std::vector<Event> ExternalAPI::getActiveEvents(EventLevel level) const {
    std::vector<Event> events = getActiveEvents();
    events.erase(std::remove_if(events.begin(), events.end(),
        [level](const Event& event) { return event.effectiveLevel != level; }),
        events.end());
    return events;
}

std::vector<Event> ExternalAPI::getActiveEvents(
        const std::string& deviceName, EventLevel level) const {
    std::vector<Event> events = getActiveEvents(level);
    events.erase(std::remove_if(events.begin(), events.end(),
        [&deviceName](const Event& event) { return event.deviceName != deviceName; }),
        events.end());
    return events;
}

bool ExternalAPI::hasActiveEvents() const {
    return !getActiveEvents().empty();
}

bool ExternalAPI::hasActiveEvents(const std::string& deviceName) const {
    return !getActiveEvents(deviceName).empty();
}

bool ExternalAPI::hasActiveEvents(EventLevel level) const {
    return !getActiveEvents(level).empty();
}

bool ExternalAPI::hasActiveEvents(const std::string& deviceName, EventLevel level) const {
    return !getActiveEvents(deviceName, level).empty();
}

std::vector<AlarmDef> ExternalAPI::getAlarmCatalog() const {
    std::vector<AlarmDef> defs = getRegisteredAlarmDefs();

    // 合并 ConfigManager 当前的降级/屏蔽状态
    for (std::vector<AlarmDef>::iterator it = defs.begin();
         it != defs.end(); ++it) {
        if (configMgr_.hasDowngrade(it->id)) {
            it->downgraded = true;
            it->downgradeTo = configMgr_.getEffectiveLevel(it->id, it->originalLevel);
        }
        it->shielded = configMgr_.isShielded(it->id);
    }

    return defs;
}

ExternalAPI::EventActionGroups ExternalAPI::getEventActionGroups(
        const EventId& eventId, EventLevel originalLevel) const {
    const LinkageEngine::EventActionGroups engineGroups =
        LinkageEngine::instance().getEventActionGroups(eventId, originalLevel);
    EventActionGroups result;
    for (std::vector<LinkageEngine::ActionInfo>::const_iterator it =
             engineGroups.activeActions.begin();
         it != engineGroups.activeActions.end(); ++it) {
        result.activeActions.push_back(ActionInfo(
            it->name, it->displayName, it->enabled, it->available,
            it->compensable, it->reversible));
    }
    for (std::vector<LinkageEngine::ActionInfo>::const_iterator it =
             engineGroups.clearActions.begin();
         it != engineGroups.clearActions.end(); ++it) {
        result.clearActions.push_back(ActionInfo(
            it->name, it->displayName, it->enabled, it->available,
            it->compensable, it->reversible));
    }
    return result;
}
