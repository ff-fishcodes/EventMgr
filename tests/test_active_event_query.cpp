#include <QtTest>

#include "backend/config_manager.h"
#include "backend/event_manager.h"
#include "backend/external_api.h"
#include "backend/linkage_engine.h"

class ActiveEventQueryTest : public QObject {
    Q_OBJECT

private slots:
    void refreshesUnfilteredEffectiveLevelAfterConfigurationChanges();
    void filtersByExactDeviceAcrossFramesFieldsAndSources();
    void filtersByExactEffectiveLevel();
    void existenceMatchesListsBeforeAndAfterClearing();
    void queriesTrackDowngradeChangesWithoutSideEffects();
    void shieldsNeverHideActiveEventsFromQueries();
};

void ActiveEventQueryTest::refreshesUnfilteredEffectiveLevelAfterConfigurationChanges() {
    ConfigManager config;
    LinkageEngine engine(config);
    EventManager manager(config, engine);
    ExternalAPI api(manager, config);
    const Event event = api.createAlarm("锅炉", 1, "温度", EventLevel::Emergency, "温度过高");
    api.addEvent(event);

    config.setDowngrade(event.id, EventLevel::Serious);
    const std::vector<Event> events = api.getActiveEvents();
    QCOMPARE(events.size(), size_t(1));
    QCOMPARE(events.front().effectiveLevel, EventLevel::Serious);
    QCOMPARE(events.front().originalLevel, EventLevel::Emergency);
}

void ActiveEventQueryTest::filtersByExactDeviceAcrossFramesFieldsAndSources() {
    ConfigManager config;
    LinkageEngine engine(config);
    EventManager manager(config, engine);
    ExternalAPI api(manager, config);
    api.addEvent(api.createAlarm("泵", 1, "A", EventLevel::Emergency, "A"));
    api.addEvent(api.createAlarm("泵", 2, "A", EventLevel::Serious, "A"));
    api.addEvent(api.createAlarm("泵", 2, "B", EventLevel::Info, "B"));
    Event system = api.createAlarm("泵", 0, "通信", EventLevel::General, "通信");
    system.source = EventSource::System;
    system.id = "opaque-system-id";
    api.addEvent(system);
    api.addEvent(api.createAlarm("泵站", 1, "A", EventLevel::Emergency, "A"));
    api.addEvent(api.createAlarm("备用泵", 1, "A", EventLevel::Emergency, "A"));
    Event global = api.createAlarm("", 0, "磁盘", EventLevel::General, "磁盘");
    global.source = EventSource::System;
    api.addEvent(global);

    const std::vector<Event> events = api.getActiveEvents("泵");
    QCOMPARE(events.size(), size_t(4));
    QStringList ids;
    for (const Event& event : events) ids << QString::fromStdString(event.id);
    ids.sort();
    QCOMPARE(ids, (QStringList() << "opaque-system-id" << "泵-1-A" << "泵-2-A" << "泵-2-B"));
    QCOMPARE(api.getActiveEvents().size(), size_t(7));
    QCOMPARE(api.getActiveEvents("").size(), size_t(1));
    QVERIFY(api.getActiveEvents("不存在").empty());
}

void ActiveEventQueryTest::filtersByExactEffectiveLevel() {
    ConfigManager config;
    LinkageEngine engine(config);
    EventManager manager(config, engine);
    ExternalAPI api(manager, config);
    api.addEvent(api.createAlarm("A", 1, "紧急", EventLevel::Emergency, "紧急"));
    api.addEvent(api.createAlarm("A", 2, "严重", EventLevel::Serious, "严重"));
    api.addEvent(api.createAlarm("B", 1, "严重", EventLevel::Serious, "严重"));
    api.addEvent(api.createAlarm("A", 1, "提示", EventLevel::Info, "提示"));
    const Event downgraded = api.createAlarm("B", 2, "降级", EventLevel::Emergency, "降级");
    config.setDowngrade(downgraded.id, EventLevel::Serious);
    api.addEvent(downgraded);

    const std::vector<Event> serious = api.getActiveEvents(EventLevel::Serious);
    QCOMPARE(serious.size(), size_t(3));
    for (const Event& event : serious) QCOMPARE(event.effectiveLevel, EventLevel::Serious);
    const std::vector<Event> device = api.getActiveEvents("A", EventLevel::Serious);
    QCOMPARE(device.size(), size_t(1));
    QCOMPARE(device.front().id, std::string("A-2-严重"));
    QCOMPARE(api.getActiveEvents(EventLevel::Info).size(), size_t(1));
    QCOMPARE(api.getActiveEvents("A", EventLevel::Info).size(), size_t(1));
    QVERIFY(api.getActiveEvents(EventLevel::General).empty());
    QVERIFY(api.getActiveEvents("B", EventLevel::Info).empty());
}

void ActiveEventQueryTest::existenceMatchesListsBeforeAndAfterClearing() {
    ConfigManager config;
    LinkageEngine engine(config);
    EventManager manager(config, engine);
    ExternalAPI api(manager, config);
    const auto check = [&api](bool populated) {
        QCOMPARE(api.hasActiveEvents(), populated);
        QCOMPARE(api.hasActiveEvents("A"), populated);
        QCOMPARE(api.hasActiveEvents(EventLevel::Serious), populated);
        QCOMPARE(api.hasActiveEvents("A", EventLevel::Serious), populated);
        QCOMPARE(api.hasActiveEvents(), !api.getActiveEvents().empty());
        for (const std::string& device : {std::string("A"), std::string("AA"), std::string("")}) {
            QCOMPARE(api.hasActiveEvents(device), !api.getActiveEvents(device).empty());
            for (EventLevel level : {EventLevel::Emergency, EventLevel::Serious,
                                     EventLevel::General, EventLevel::Info}) {
                QCOMPARE(api.hasActiveEvents(level), !api.getActiveEvents(level).empty());
                QCOMPARE(api.hasActiveEvents(device, level),
                         !api.getActiveEvents(device, level).empty());
            }
        }
        QVERIFY(!api.hasActiveEvents("AA"));
        QVERIFY(!api.hasActiveEvents(EventLevel::Emergency));
        QVERIFY(!api.hasActiveEvents("A", EventLevel::Info));
    };
    check(false);
    const Event event = api.createAlarm("A", 1, "异常", EventLevel::Serious, "异常");
    api.addEvent(event);
    check(true);
    api.clearEvent(event.id);
    check(false);
}

void ActiveEventQueryTest::queriesTrackDowngradeChangesWithoutSideEffects() {
    ConfigManager config;
    LinkageEngine engine(config);
    int notifications = 0;
    int linkageNotifications = 0;
    EventManager manager(config, engine, [&notifications](const std::string&) {
        ++notifications;
    });
    ExternalAPI api(manager, config);
    engine.setFallback([&linkageNotifications](const std::string&, bool) {
        ++linkageNotifications;
    });
    const Event event = api.createAlarm("A", 1, "异常", EventLevel::Emergency, "异常");
    api.addEvent(event);
    QCOMPARE(notifications, 1);
    QCOMPARE(linkageNotifications, 1);
    const std::string timestamp = api.getActiveEvents().front().timestamp;

    const auto check = [&api, &event, &timestamp](EventLevel expected) {
        const auto all = api.getActiveEvents();
        const auto device = api.getActiveEvents("A");
        const auto level = api.getActiveEvents(expected);
        const auto both = api.getActiveEvents("A", expected);
        for (const auto& events : {all, device, level, both}) {
            QCOMPARE(events.size(), size_t(1));
            QCOMPARE(events.front().effectiveLevel, expected);
            QCOMPARE(events.front().originalLevel, EventLevel::Emergency);
            QCOMPARE(events.front().id, event.id);
            QCOMPARE(events.front().timestamp, timestamp);
            QCOMPARE(events.front().state, EventState::Active);
        }
        QVERIFY(api.hasActiveEvents());
        QVERIFY(api.hasActiveEvents("A"));
        QVERIFY(api.hasActiveEvents(expected));
        QVERIFY(api.hasActiveEvents("A", expected));
        for (EventLevel other : {EventLevel::Emergency, EventLevel::Serious,
                                 EventLevel::General, EventLevel::Info}) {
            if (other == expected) continue;
            QVERIFY(api.getActiveEvents(other).empty());
            QVERIFY(api.getActiveEvents("A", other).empty());
            QVERIFY(!api.hasActiveEvents(other));
            QVERIFY(!api.hasActiveEvents("A", other));
        }
    };
    check(EventLevel::Emergency);
    config.setDowngrade(event.id, EventLevel::Serious);
    check(EventLevel::Serious);
    config.setDowngrade(event.id, EventLevel::Info);
    check(EventLevel::Info);
    config.removeDowngrade(event.id);
    check(EventLevel::Emergency);
    QCOMPARE(notifications, 1);
    QCOMPARE(linkageNotifications, 1);

    auto copy = api.getActiveEvents();
    copy.front().originalLevel = EventLevel::Info;
    copy.front().deviceName = "changed";
    check(EventLevel::Emergency);
    api.clearEvent(event.id);
    QVERIFY(!api.hasActiveEvents());
    QCOMPARE(notifications, 2);
    QCOMPARE(linkageNotifications, 2);
}

void ActiveEventQueryTest::shieldsNeverHideActiveEventsFromQueries() {
    ConfigManager config;
    LinkageEngine engine(config);
    EventManager manager(config, engine);
    ExternalAPI api(manager, config);
    const Event before = api.createAlarm("A", 1, "before", EventLevel::Emergency, "before");
    const Event after = api.createAlarm("A", 2, "after", EventLevel::Emergency, "after");
    api.registerAlarmDef("A", 1, "before", "before", EventLevel::Emergency);
    api.registerAlarmDef("A", 2, "after", "after", EventLevel::Emergency);
    config.setShield(before.id);
    config.setDowngrade(before.id, EventLevel::Serious);
    api.addEvent(before);
    api.addEvent(after);
    config.setShield(after.id);
    config.setDowngrade(after.id, EventLevel::Serious);

    QCOMPARE(api.getActiveEvents().size(), size_t(2));
    QCOMPARE(api.getActiveEvents("A").size(), size_t(2));
    QCOMPARE(api.getActiveEvents(EventLevel::Serious).size(), size_t(2));
    QCOMPARE(api.getActiveEvents("A", EventLevel::Serious).size(), size_t(2));
    QVERIFY(api.hasActiveEvents());
    QVERIFY(api.hasActiveEvents("A"));
    QVERIFY(api.hasActiveEvents(EventLevel::Serious));
    QVERIFY(api.hasActiveEvents("A", EventLevel::Serious));
    for (const Event& event : api.getActiveEvents()) {
        QCOMPARE(event.originalLevel, EventLevel::Emergency);
        QCOMPARE(event.effectiveLevel, EventLevel::Serious);
    }
    int matchedDefinitions = 0;
    for (const AlarmDef& def : api.getAlarmCatalog()) {
        if (def.id != before.id && def.id != after.id) continue;
        ++matchedDefinitions;
        QVERIFY(def.shielded);
        QVERIFY(def.downgraded);
        QCOMPARE(def.downgradeTo, EventLevel::Serious);
    }
    QCOMPARE(matchedDefinitions, 2);
    api.clearEvent(before.id);
    api.clearEvent(after.id);
    QVERIFY(api.getActiveEvents().empty());
    QVERIFY(!api.hasActiveEvents("A", EventLevel::Serious));
}

QTEST_GUILESS_MAIN(ActiveEventQueryTest)
#include "test_active_event_query.moc"
