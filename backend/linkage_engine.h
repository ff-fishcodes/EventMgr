#ifndef LINKAGE_ENGINE_H
#define LINKAGE_ENGINE_H

#include "event_types.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include <QMetaObject>
#include <QMutex>
#include <QPointer>
#include <QThreadPool>

class QObject;
class ActionDispatcher;

// ============================================================
// LinkageEngine — 联动引擎（命名回调制）
//
// registerAction(name, displayName, callback) — 注册能力
// configureEvent(id, {names}, {names})         — 绑定能力到事件
// setLevelDefault(level, {active}, {clear})     — 分阶段设置等级默认动作
//
// 联动禁用：按事件+动作+产生/消除侧单独禁用，不持久化
//
// 运行时: addEvent → resolveNames → 查 actionTable_ → 过滤禁用 → 线程池异步执行
// ============================================================
class ConfigManager;

class LinkageEngine {
public:
    using ActionCallback   = std::function<void()>;
    using FallbackCallback = std::function<void(const std::string& eventId, bool isActive)>;

    // 前端查询：单个阶段的联动能力及启用状态
    struct ActionInfo {
        std::string name;          // 内部名
        std::string displayName;   // 中文显示名
        bool enabled;              // 当前阶段是否有效启用
        bool available;            // 动作注册当前是否可执行
        bool compensable;
        bool reversible;

        ActionInfo();
        ActionInfo(const std::string& actionName,
                   const std::string& actionDisplayName,
                   bool actionEnabled,
                   bool actionAvailable,
                   bool actionCompensable,
                   bool actionReversible);
        ~ActionInfo();
    };

    // 前端查询：产生阶段和消除阶段分别返回，避免混淆阶段状态
    struct EventActionGroups {
        std::vector<ActionInfo> activeActions;
        std::vector<ActionInfo> clearActions;

        EventActionGroups();
        ~EventActionGroups();
    };

    struct ActionCloseRequest {
        EventId eventId;
        std::string actionName;
        bool revoke;

        ActionCloseRequest(const EventId& closureEventId,
                      const std::string& closureActionName,
                      bool shouldRevert);
    };

    // 单例
    static LinkageEngine& instance();
    static void setInstance(LinkageEngine* eng);

    explicit LinkageEngine(ConfigManager& configMgr);
    ~LinkageEngine();

    LinkageEngine(const LinkageEngine&) = delete;
    LinkageEngine& operator=(const LinkageEngine&) = delete;

    // 注册能力（displayName 供前端中文显示）
    bool registerAction(const std::string& name,
                        const std::string& displayName,
                        ActionCallback callback);
    bool registerAction(const std::string& name,
                        const std::string& displayName,
                        ActionCallback callback,
                        ActionCallback compensation);
    bool registerAction(const std::string& name,
                        const std::string& displayName,
                        QObject* executionContext,
                        ActionCallback callback);
    bool registerAction(const std::string& name,
                        const std::string& displayName,
                        QObject* executionContext,
                        ActionCallback callback,
                        ActionCallback compensation);
    bool isActionAvailable(const std::string& name) const;
    bool isEventActionEnabled(const EventId& eventId, const std::string& name,
                              bool isActive) const;
    void closeActiveActions(const std::vector<ActionCloseRequest>& closures);

    void setFallback(FallbackCallback callback);
    void configureEvent(const EventId& eventId,
                        const std::vector<std::string>& activeNames,
                        const std::vector<std::string>& clearNames);
    void setLevelDefault(EventLevel level,
                         const std::vector<std::string>& activeActions,
                         const std::vector<std::string>& clearActions);

    void executeActive(const Event& event);
    void executeCleared(const Event& event);

#ifdef EVENTMGR_TESTING
    void resetForTests();
#endif

    // 按阶段查询某事件的有效联动配置（供前端配置页使用）
    EventActionGroups getEventActionGroups(const EventId& eventId,
                                           EventLevel originalLevel) const;

private:
    struct ActionRegistration {
        enum class ExecutionKind {
            ThreadPool,
            Context
        };

        std::string name;
        std::string displayName;
        std::shared_ptr<const ActionCallback> callback;
        std::shared_ptr<const ActionCallback> compensation;
        ExecutionKind executionKind;
        QPointer<QObject> executionContext;
        std::shared_ptr<ActionDispatcher> dispatcher;
        QMetaObject::Connection connection;
        QMetaObject::Connection compensationConnection;

        ActionRegistration();
        ~ActionRegistration();
        bool isAvailable() const;
    };

    struct LevelActionConfig {
        std::vector<std::string> activeActions;
        std::vector<std::string> clearActions;

        LevelActionConfig();
        LevelActionConfig(const std::vector<std::string>& levelActiveActions,
                          const std::vector<std::string>& levelClearActions);
        ~LevelActionConfig();
    };

    // 以下 Locked 辅助函数要求调用者已经持有 configMutex_，不得再次加锁。
    // 合并等级默认配置和已登记的事件配置。
    std::vector<std::string> effectiveConfiguredNamesLocked(
        const EventId& eventId, EventLevel originalLevel, bool isActive) const;
    std::vector<ActionInfo> actionInfosLocked(
        const EventId& eventId, const std::vector<std::string>& names,
        bool isActive) const;
    void executeNames(const std::vector<std::string>& names,
                      const EventId& eventId, bool isActive);
    void recordSuccessfulExecution(const EventId& eventId,
                                   const std::string& actionName);

    // 不可变注册快照统一保存动作元数据、回调和执行方式。
    std::unordered_map<std::string,
        std::shared_ptr<const ActionRegistration> > actionTable_;
    std::unordered_map<EventId,
        std::pair<std::vector<std::string>, std::vector<std::string> > > eventConfig_;
    std::unordered_map<int, LevelActionConfig> levelDefaults_;
    std::shared_ptr<const FallbackCallback> fallback_;

    ConfigManager& configMgr_;

    // 配置互斥锁保护动作表、显示名、事件/等级配置和回退函数。
    // linkagePool_ 的生命周期与任务调度不由此锁保护。
    mutable QMutex configMutex_;
    std::unordered_map<EventId, std::unordered_set<std::string> >
        reversibleExecutions_;
    QThreadPool linkagePool_;

    static LinkageEngine* instance_;
};

#endif // LINKAGE_ENGINE_H
