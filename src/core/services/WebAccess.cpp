#include "WebAccess.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <utility>

namespace core {

namespace {

std::atomic<int> g_leaving{0};

QList<QNetworkReply*> repliesOf(const QNetworkAccessManager* net) { return net->findChildren<QNetworkReply*>(Qt::FindDirectChildrenOnly); }

}  // namespace

WebAccess::WebAccess(QObject* parent) : QObject(parent) {}

WebAccess::~WebAccess() { delete m_net; }

QNetworkAccessManager* WebAccess::net()
{
    if (!m_net) m_net = new QNetworkAccessManager;
    return m_net;
}

void WebAccess::renew()
{
    // Taken out first: whatever asks again from a `finished` below gets the new manager.
    if (QNetworkAccessManager* old = std::exchange(m_net, nullptr)) leaveBehind(old);
}

void WebAccess::leaveBehind(QNetworkAccessManager* old)
{
    old->setParent(nullptr);
    ++g_leaving;
    QList<QPointer<QNetworkReply>> replies;
    for (QNetworkReply* r : repliesOf(old)) replies << r;
    for (const QPointer<QNetworkReply>& r : replies)
        if (r && !r->isFinished()) r->abort();
    // Its replies are deleted here, by whoever asked (deleteLater); this may even have been called from one's `finished`.
    // Only when they are gone does the manager change threads.
    auto* wait = new QTimer(old);
    QObject::connect(wait, &QTimer::timeout, old, [old, wait] {
        if (!repliesOf(old).isEmpty()) return;
        wait->stop();
        delete wait;
        QThread* away = QThread::create([old] {
            delete old;   // up to 5 seconds, when its network thread hangs
            --g_leaving;
        });
        away->setObjectName(QStringLiteral("Leaving a connection"));
        old->moveToThread(away);
        QObject::connect(away, &QThread::finished, away, &QObject::deleteLater);
        away->start();
    });
    wait->start(20);
}

int WebAccess::leaving() { return g_leaving; }

}  // namespace core
