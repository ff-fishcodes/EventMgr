#include "linkage_engine.h"
#include "action_dispatcher.h"
#include "config_manager.h"
#include <QDebug>
#include <QMutexLocker>
#include <QRunnable>
#include <QThread>
#include <exception>
#include <utility>

LinkageEngine* LinkageEngine::instance_ = NULL;

LinkageEngine& LinkageEngine::instance() { return *instance_; }
void LinkageEngine::setInstance(LinkageEngine* eng) { instance_ = eng; }

namespace {

void appendUnique(const std::vector<std::string>& source,
                  std::unordered_set<std::string>& seen,
                  std::vector<std::string>& target) {
    for (std::vector<std::string>::const_iterator it = source.begin();
         it != source.end(); ++it) {
        if (seen.insert(*it).second) target.push_back(*it);
    }
}

class ActionTask : public QRunnable {
    std::string name_;
    std::shared_ptr<const LinkageEngine::ActionCallback> callback_;
    std::function<void()> onSuccess_;
public:
    ActionTask(const std::string& name,
               const std::shared_ptr<const LinkageEngine::ActionCallback>& callback,
               std::function<void()> onSuccess = std::function<void()>())
        : name_(name), callback_(callback), onSuccess_(std::move(onSuccess)) {
        setAutoDelete(true);
    }
    ~ActionTask() {}
    void run() override {
        try {
            (*callback_)();
            if (onSuccess_) onSuccess_();
        } catch (const std::exception& error) {
            qWarning("Linkage action '%s' threw: %s", name_.c_str(), error.what());
        } catch (...) {
            qWarning("Linkage action '%s' threw an unknown exception", name_.c_str());
        }
    }
};

void invokeFallback(
        const std::shared_ptr<const LinkageEngine::FallbackCallback>& fallback,
        const std::string& eventId,
        bool isActive) {
    if (!fallback) return;
    try {
        (*fallback)(eventId, isActive);
    } catch (const std::exception& error) {
        qWarning("Linkage fallback callback threw an exception: %s", error.what());
    } catch (...) {
        qWarning("Linkage fallback callback threw an unknown exception");
    }
}

} // namespace

LinkageEngine::ActionInfo::ActionInfo()
    : name(), displayName(), enabled(false), available(false),
      compensable(false), reversible(false) {}

LinkageEngine::ActionInfo::ActionInfo(
        const std::string& actionName,
        const std::string& actionDisplayName,
        bool actionEnabled,
        bool actionAvailable,
        bool actionCompensable,
        bool actionReversible)
    : name(actionName),
      displayName(actionDisplayName),
      enabled(actionEnabled),
      available(actionAvailable),
      compensable(actionCompensable),
      reversible(actionReversible) {}

LinkageEngine::ActionInfo::~ActionInfo() {}

LinkageEngine::EventActionGroups::EventActionGroups()
    : activeActions(), clearActions() {}

LinkageEngine::EventActionGroups::~EventActionGroups() {}

LinkageEngine::ActionCloseRequest::ActionCloseRequest(
        const EventId& closureEventId,
        const std::string& closureActionName,
        bool shouldRevert)
    : eventId(closureEventId),
      actionName(closureActionName),
      revoke(shouldRevert) {}

LinkageEngine::ActionRegistration::ActionRegistration()
    : name(), displayName(), callback(), compensation(),
      executionKind(ExecutionKind::ThreadPool),
      executionContext(), dispatcher(), connection(), compensationConnection() {}

LinkageEngine::ActionRegistration::~ActionRegistration() {}

bool LinkageEngine::ActionRegistration::isAvailable() const {
    return callback &&
        (executionKind == ExecutionKind::ThreadPool || !executionContext.isNull());
}

LinkageEngine::LevelActionConfig::LevelActionConfig()
    : activeActions(), clearActions() {}

LinkageEngine::LevelActionConfig::LevelActionConfig(
        const std::vector<std::string>& levelActiveActions,
        const std::vector<std::string>& levelClearActions)
    : activeActions(levelActiveActions),
      clearActions(levelClearActions) {}

LinkageEngine::LevelActionConfig::~LevelActionConfig() {}

LinkageEngine::LinkageEngine(ConfigManager& configMgr)
    : configMgr_(configMgr) {
    linkagePool_.setMaxThreadCount(4);
}

LinkageEngine::~LinkageEngine() {
    linkagePool_.waitForDone();
}

// ============================================================
// 能力注册
// ============================================================

bool LinkageEngine::registerAction(const std::string& name,
                                   const std::string& displayName,
                                   ActionCallback callback) {
    QMutexLocker locker(&configMutex_);
    if (name.empty()) {
        qWarning("Linkage action registration rejected: empty name");
        return false;
    }
    if (!callback) {
        qWarning("Linkage action '%s' registration rejected: empty callback",
                 name.c_str());
        return false;
    }
    if (actionTable_.find(name) != actionTable_.end()) {
        qWarning("Linkage action '%s' registration rejected: duplicate name",
                 name.c_str());
        return false;
    }

    std::shared_ptr<ActionRegistration> registration(new ActionRegistration());
    registration->name = name;
    registration->displayName = displayName.empty() ? name : displayName;
    registration->callback.reset(new ActionCallback(std::move(callback)));
    registration->executionKind = ActionRegistration::ExecutionKind::ThreadPool;
    actionTable_.insert(std::make_pair(name, registration));
    return true;
}

bool LinkageEngine::registerAction(const std::string& name,
                                   const std::string& displayName,
                                   ActionCallback callback,
                                   ActionCallback compensation) {
    QMutexLocker locker(&configMutex_);
    if (name.empty()) {
        qWarning("Linkage action registration rejected: empty name");
        return false;
    }
    if (!callback || !compensation) {
        qWarning("Linkage action '%s' registration rejected: empty callback",
                 name.c_str());
        return false;
    }
    if (actionTable_.find(name) != actionTable_.end()) {
        qWarning("Linkage action '%s' registration rejected: duplicate name",
                 name.c_str());
        return false;
    }

    std::shared_ptr<ActionRegistration> registration(new ActionRegistration());
    registration->name = name;
    registration->displayName = displayName.empty() ? name : displayName;
    registration->callback.reset(new ActionCallback(std::move(callback)));
    registration->compensation.reset(new ActionCallback(std::move(compensation)));
    registration->executionKind = ActionRegistration::ExecutionKind::ThreadPool;
    actionTable_.insert(std::make_pair(name, registration));
    return true;
}

bool LinkageEngine::registerAction(const std::string& name,
                                   const std::string& displayName,
                                   QObject* executionContext,
                                   ActionCallback callback) {
    return registerAction(name, displayName, executionContext,
                          std::move(callback), ActionCallback());
}

bool LinkageEngine::registerAction(const std::string& name,
                                   const std::string& displayName,
                                   QObject* executionContext,
                                   ActionCallback callback,
                                   ActionCallback compensation) {
    QMutexLocker locker(&configMutex_);
    if (name.empty()) {
        qWarning("Linkage action registration rejected: empty name");
        return false;
    }
    if (!callback) {
        qWarning("Linkage action '%s' registration rejected: empty callback",
                 name.c_str());
        return false;
    }
    if (!executionContext) {
        qWarning("Linkage action '%s' registration rejected: null execution context",
                 name.c_str());
        return false;
    }
    if (qobject_cast<QThread*>(executionContext)) {
        qWarning("Linkage action '%s' registration rejected: QThread is not an execution context",
                 name.c_str());
        return false;
    }
    if (actionTable_.find(name) != actionTable_.end()) {
        qWarning("Linkage action '%s' registration rejected: duplicate name",
                 name.c_str());
        return false;
    }

    std::shared_ptr<ActionRegistration> registration(new ActionRegistration());
    registration->name = name;
    registration->displayName = displayName.empty() ? name : displayName;
    registration->callback.reset(new ActionCallback(std::move(callback)));
    if (compensation) {
        registration->compensation.reset(
            new ActionCallback(std::move(compensation)));
    }
    registration->executionKind = ActionRegistration::ExecutionKind::Context;
    registration->executionContext = executionContext;
    registration->dispatcher.reset(new ActionDispatcher());
    registration->dispatcher->moveToThread(NULL);

    const std::weak_ptr<ActionRegistration> weakRegistration(registration);
    registration->connection = QObject::connect(
        registration->dispatcher.get(), &ActionDispatcher::requested,
        executionContext,
        [weakRegistration, this](const QString& eventId) {
            const std::shared_ptr<ActionRegistration> current =
                weakRegistration.lock();
            if (!current) return;
            if (current->executionContext.isNull()) {
                qWarning("Linkage action '%s' skipped: execution context destroyed",
                         current->name.c_str());
                return;
            }
            try {
                (*current->callback)();
                if (current->compensation) {
                    recordSuccessfulExecution(
                        eventId.toStdString(), current->name);
                }
            } catch (const std::exception& error) {
                qWarning("Linkage action '%s' threw: %s",
                         current->name.c_str(), error.what());
            } catch (...) {
                qWarning("Linkage action '%s' threw an unknown exception",
                         current->name.c_str());
            }
        },
        Qt::QueuedConnection);
    if (!registration->connection) {
        qWarning("Linkage action '%s' registration rejected: connection failed",
                 name.c_str());
        return false;
    }
    if (registration->compensation) {
        registration->compensationConnection = QObject::connect(
            registration->dispatcher.get(),
            &ActionDispatcher::compensationRequested,
            executionContext,
            [weakRegistration]() {
                const std::shared_ptr<ActionRegistration> current =
                    weakRegistration.lock();
                if (!current || current->executionContext.isNull() ||
                        !current->compensation) {
                    return;
                }
                try {
                    (*current->compensation)();
                } catch (const std::exception& error) {
                    qWarning("Linkage action '%s' compensation threw: %s",
                             current->name.c_str(), error.what());
                } catch (...) {
                    qWarning("Linkage action '%s' compensation threw an unknown exception",
                             current->name.c_str());
                }
            },
            Qt::QueuedConnection);
        if (!registration->compensationConnection) {
            QObject::disconnect(registration->connection);
            qWarning("Linkage action '%s' registration rejected: compensation connection failed",
                     name.c_str());
            return false;
        }
    }
    if (registration->executionContext.isNull()) {
        QObject::disconnect(registration->connection);
        qWarning("Linkage action '%s' registration rejected: execution context destroyed",
                 name.c_str());
        return false;
    }

    actionTable_.insert(std::make_pair(name, registration));
    return true;
}

bool LinkageEngine::isActionAvailable(const std::string& name) const {
    QMutexLocker locker(&configMutex_);
    std::unordered_map<std::string,
        std::shared_ptr<const ActionRegistration> >::const_iterator found =
            actionTable_.find(name);
    return found != actionTable_.end() && found->second->isAvailable();
}

bool LinkageEngine::isEventActionEnabled(const EventId& eventId,
                                         const std::string& name,
                                         bool isActive) const {
    QMutexLocker locker(&configMutex_);
    std::unordered_map<std::string,
        std::shared_ptr<const ActionRegistration> >::const_iterator found =
            actionTable_.find(name);
    return found != actionTable_.end() && found->second->isAvailable()
        && configMgr_.isActionEnabled(eventId, name, isActive);
}

void LinkageEngine::closeActiveActions(
        const std::vector<ActionCloseRequest>& closures) {
    for (std::vector<ActionCloseRequest>::const_iterator it = closures.begin();
         it != closures.end(); ++it) {
        configMgr_.setActionEnabled(it->eventId, it->actionName, true, false);
    }

    std::vector<std::shared_ptr<const ActionRegistration> > compensations;
    {
        QMutexLocker locker(&configMutex_);
        for (std::vector<ActionCloseRequest>::const_iterator it = closures.begin();
             it != closures.end(); ++it) {
            if (!it->revoke) continue;
            std::unordered_map<EventId,
                std::unordered_set<std::string> >::iterator eventIt =
                    reversibleExecutions_.find(it->eventId);
            if (eventIt == reversibleExecutions_.end() ||
                    eventIt->second.erase(it->actionName) == 0) {
                continue;
            }
            if (eventIt->second.empty()) reversibleExecutions_.erase(eventIt);
            std::unordered_map<std::string,
                std::shared_ptr<const ActionRegistration> >::const_iterator found =
                    actionTable_.find(it->actionName);
            if (found != actionTable_.end() && found->second->compensation &&
                    found->second->isAvailable()) {
                compensations.push_back(found->second);
            }
        }
    }

    for (std::vector<std::shared_ptr<const ActionRegistration> >::const_iterator
             it = compensations.begin(); it != compensations.end(); ++it) {
        const std::shared_ptr<const ActionRegistration>& registration = *it;
        if (registration->executionKind ==
                ActionRegistration::ExecutionKind::ThreadPool) {
            linkagePool_.start(new ActionTask(
                registration->name, registration->compensation));
        } else if (!registration->executionContext.isNull()) {
            registration->dispatcher->dispatchCompensation();
        }
    }
}

void LinkageEngine::setFallback(FallbackCallback callback) {
    std::shared_ptr<const FallbackCallback> replacement;
    if (callback) {
        replacement.reset(new FallbackCallback(std::move(callback)));
    }
    {
        QMutexLocker locker(&configMutex_);
        fallback_.swap(replacement);
    }
}

void LinkageEngine::configureEvent(
        const EventId& eventId,
        const std::vector<std::string>& activeNames,
        const std::vector<std::string>& clearNames) {
    QMutexLocker locker(&configMutex_);
    eventConfig_[eventId] = std::make_pair(activeNames, clearNames);
}

void LinkageEngine::setLevelDefault(EventLevel level,
                                     const std::vector<std::string>& activeActions,
                                     const std::vector<std::string>& clearActions) {
    QMutexLocker locker(&configMutex_);
    levelDefaults_[static_cast<int>(level)] =
        LevelActionConfig(activeActions, clearActions);
}

// ============================================================
// 名称解析（使用 originalLevel 做等级默认匹配，不受降级影响）
// ============================================================

std::vector<std::string> LinkageEngine::effectiveConfiguredNamesLocked(
        const EventId& eventId, EventLevel originalLevel, bool isActive) const {
    std::vector<std::string> result;
    if (originalLevel == EventLevel::Info) return result;

    std::unordered_set<std::string> seen;
    std::unordered_map<int, LevelActionConfig>::const_iterator levelIt =
        levelDefaults_.find(static_cast<int>(originalLevel));
    if (levelIt != levelDefaults_.end()) {
        appendUnique(isActive ? levelIt->second.activeActions
                              : levelIt->second.clearActions,
                     seen, result);
    }

    std::unordered_map<EventId,
        std::pair<std::vector<std::string>, std::vector<std::string> > >::const_iterator
        it = eventConfig_.find(eventId);
    if (it != eventConfig_.end()) {
        appendUnique(isActive ? it->second.first : it->second.second,
                     seen, result);
    }

    return result;
}

// ============================================================
// 联动执行（用 originalLevel 判断，降级不影响联动）
// ============================================================

void LinkageEngine::executeActive(const Event& event) {
    if (event.originalLevel == EventLevel::Info) return;
    std::vector<std::string> names;
    std::shared_ptr<const FallbackCallback> fallback;
    {
        QMutexLocker locker(&configMutex_);
        // 第一线性化点：同一配置版本的动作名称和 fallback 句柄。
        names = effectiveConfiguredNamesLocked(
            event.id, event.originalLevel, true);
        fallback = fallback_;
    }
    executeNames(names, event.id, true);
    invokeFallback(fallback, event.id, true);
}

void LinkageEngine::executeCleared(const Event& event) {
    if (event.originalLevel == EventLevel::Info) return;
    std::vector<std::string> names;
    std::shared_ptr<const FallbackCallback> fallback;
    {
        QMutexLocker locker(&configMutex_);
        // 第一线性化点：同一配置版本的动作名称和 fallback 句柄。
        names = effectiveConfiguredNamesLocked(
            event.id, event.originalLevel, false);
        fallback = fallback_;
    }
    executeNames(names, event.id, false);
    invokeFallback(fallback, event.id, false);
}

void LinkageEngine::executeNames(const std::vector<std::string>& names,
                                  const EventId& eventId, bool isActive) {
    std::vector<std::shared_ptr<const ActionRegistration> > registrations;
    {
        QMutexLocker locker(&configMutex_);
        for (std::vector<std::string>::const_iterator it = names.begin();
             it != names.end(); ++it) {
            if (!configMgr_.isActionEnabled(eventId, *it, isActive)) continue;
            std::unordered_map<std::string,
                std::shared_ptr<const ActionRegistration> >::const_iterator found =
                    actionTable_.find(*it);
            if (found != actionTable_.end() && found->second->isAvailable())
                registrations.push_back(found->second);
        }
    }

    for (std::vector<std::shared_ptr<const ActionRegistration> >::const_iterator
             it = registrations.begin();
         it != registrations.end(); ++it) {
        const std::shared_ptr<const ActionRegistration>& registration = *it;
        if (registration->executionKind ==
                ActionRegistration::ExecutionKind::ThreadPool) {
            std::function<void()> onSuccess;
            if (isActive && registration->compensation) {
                const std::string actionName = registration->name;
                onSuccess = [this, eventId, actionName]() {
                    recordSuccessfulExecution(eventId, actionName);
                };
            }
            linkagePool_.start(new ActionTask(
                registration->name, registration->callback, onSuccess));
            continue;
        }
        if (registration->executionContext.isNull()) {
            qWarning("Linkage action '%s' skipped: execution context destroyed",
                     registration->name.c_str());
            continue;
        }
        registration->dispatcher->dispatch(QString::fromStdString(
            isActive ? eventId : std::string()));
    }
}

void LinkageEngine::recordSuccessfulExecution(
        const EventId& eventId, const std::string& actionName) {
    if (eventId.empty()) return;
    QMutexLocker locker(&configMutex_);
    reversibleExecutions_[eventId].insert(actionName);
}

// ============================================================
// 事件联动信息查询
// ============================================================

std::vector<LinkageEngine::ActionInfo> LinkageEngine::actionInfosLocked(
        const EventId& eventId, const std::vector<std::string>& names,
        bool isActive) const {
    std::vector<ActionInfo> result;
    for (std::vector<std::string>::const_iterator it = names.begin();
         it != names.end(); ++it) {
        std::unordered_map<std::string,
            std::shared_ptr<const ActionRegistration> >::const_iterator found =
                actionTable_.find(*it);
        const bool available =
            found != actionTable_.end() && found->second->isAvailable();
        const std::string& displayName =
            found != actionTable_.end() ? found->second->displayName : *it;
        const bool compensable =
            found != actionTable_.end() && found->second->compensation;
        std::unordered_map<EventId,
            std::unordered_set<std::string> >::const_iterator eventIt =
                reversibleExecutions_.find(eventId);
        const bool reversible = isActive && compensable &&
            eventIt != reversibleExecutions_.end() &&
            eventIt->second.find(*it) != eventIt->second.end();
        result.push_back(ActionInfo(
            *it, displayName,
            available && configMgr_.isActionEnabled(eventId, *it, isActive),
            available, compensable, reversible));
    }
    return result;
}

LinkageEngine::EventActionGroups LinkageEngine::getEventActionGroups(
        const EventId& eventId, EventLevel originalLevel) const {
    QMutexLocker locker(&configMutex_);

    EventActionGroups result;
    const std::vector<std::string> activeNames =
        effectiveConfiguredNamesLocked(eventId, originalLevel, true);
    const std::vector<std::string> clearNames =
        effectiveConfiguredNamesLocked(eventId, originalLevel, false);
    result.activeActions = actionInfosLocked(eventId, activeNames, true);
    result.clearActions = actionInfosLocked(eventId, clearNames, false);
    return result;
}

#ifdef EVENTMGR_TESTING
void LinkageEngine::resetForTests() {
    linkagePool_.waitForDone();
    std::unordered_map<std::string,
        std::shared_ptr<const ActionRegistration> > registrations;
    std::shared_ptr<const FallbackCallback> fallback;
    {
        QMutexLocker locker(&configMutex_);
        registrations.swap(actionTable_);
        fallback.swap(fallback_);
        eventConfig_.clear();
        levelDefaults_.clear();
        reversibleExecutions_.clear();
    }
}
#endif
