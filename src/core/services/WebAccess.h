// The way out to one online service: a network manager that can be left behind and replaced.
//
// Why: Qt ends a manager's network thread with a wait of up to 5 seconds on the calling thread, both when its
// connections are forgotten (clearConnectionCache) and when it is destroyed. With a network thread that was busy for
// minutes (why it was: Checksums.h), every sync that was given up froze the window for those 5 seconds (found in the
// owner's slow-moments.txt, 2026-12-29: some 200 times in a day). Here the old manager is left behind instead: its
// requests end at once, the next request gets a new manager with a thread and connections of its own, and the old one is
// destroyed on another thread. Whatever holds a connection up, the window doesn't wait for it.
#pragma once

#include <QObject>

class QNetworkAccessManager;

namespace core {

class WebAccess : public QObject {
    Q_OBJECT
public:
    explicit WebAccess(QObject* parent = nullptr);
    ~WebAccess() override;

    // The manager for the next request. Ask for it each time: renew() puts another in its place.
    QNetworkAccessManager* net();
    // Every request still on its way is aborted (its `finished` says so, before this returns), and the connections kept
    // open are forgotten. Never waits.
    void renew();

    // Destroys a manager without waiting for its network thread: once its replies are gone, on another thread. Its owner
    // must not use it any more.
    static void leaveBehind(QNetworkAccessManager* old);
    // Managers left behind and not destroyed yet (tests).
    static int leaving();

private:
    QNetworkAccessManager* m_net = nullptr;   // no parent: it has to be able to change threads
};

}  // namespace core
