#ifndef ACTION_DISPATCHER_H
#define ACTION_DISPATCHER_H

#include <QObject>
#include <QString>

class ActionDispatcher : public QObject {
    Q_OBJECT
public:
    explicit ActionDispatcher(QObject* parent = nullptr);
    ~ActionDispatcher() override;

    void dispatch(const QString& eventId);
    void dispatchCompensation();

signals:
    void requested(const QString& eventId);
    void compensationRequested();
};

#endif // ACTION_DISPATCHER_H
