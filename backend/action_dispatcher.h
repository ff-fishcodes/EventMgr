#ifndef ACTION_DISPATCHER_H
#define ACTION_DISPATCHER_H

#include <QObject>

class ActionDispatcher : public QObject {
    Q_OBJECT
public:
    explicit ActionDispatcher(QObject* parent = nullptr);
    ~ActionDispatcher() override;

    void dispatch();

signals:
    void requested();
};

#endif // ACTION_DISPATCHER_H
