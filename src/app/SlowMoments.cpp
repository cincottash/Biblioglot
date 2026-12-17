#include "SlowMoments.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QList>
#include <QStringList>
#include <QTimer>

#include <algorithm>

namespace slow {

namespace {

constexpr int kBeatMs = 50;        // how often the event loop is asked for a sign of life
constexpr int kSlowMs = 330;       // a gap this long is a moment the window didn't respond
constexpr int kMarkMs = 80;        // a step this long is named in the moment's line
constexpr int kKeepLines = 300;

struct Step {
    QString what;
    qint64 ms;
    qint64 endedAt;   // on the clock below
};

QString g_file;
QElapsedTimer g_clock;
qint64 g_lastBeat = 0;
QList<Step> g_steps;   // the steps that ended since the last beat (and took kMarkMs or more)

void write(const QString& line)
{
    if (g_file.isEmpty()) return;
    QStringList lines;
    QFile f(g_file);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    f.close();
    lines << QDateTime::currentDateTime().toString(Qt::ISODateWithMs) + QStringLiteral("  ") + line;
    while (lines.size() > kKeepLines) lines.removeFirst();
    if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) f.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
}

void beat()
{
    const qint64 now = g_clock.elapsed();
    const qint64 gap = now - g_lastBeat;
    g_lastBeat = now;
    if (gap >= kSlowMs) {
        // The steps that ended inside the gap, the longest first; none named: something outside the marks (drawing,
        // the system, another program holding the computer).
        QStringList named;
        std::sort(g_steps.begin(), g_steps.end(), [](const Step& a, const Step& b) { return a.ms > b.ms; });
        for (const Step& s : std::as_const(g_steps)) named << QStringLiteral("%1 %2 ms").arg(s.what).arg(s.ms);
        write(QStringLiteral("no response for %1 ms; steps in it: %2").arg(gap).arg(named.isEmpty() ? QStringLiteral("none of the marked ones") : named.join(QStringLiteral(", "))));
    }
    g_steps.clear();
}

}  // namespace

void install(const QString& file)
{
    if (!g_file.isEmpty() || file.isEmpty() || !QCoreApplication::instance()) return;
    g_file = file;
    g_clock.start();
    g_lastBeat = 0;
    auto* timer = new QTimer(QCoreApplication::instance());
    timer->setTimerType(Qt::PreciseTimer);
    timer->setInterval(kBeatMs);
    QObject::connect(timer, &QTimer::timeout, timer, [] { beat(); });
    timer->start();
    write(QStringLiteral("started (%1)").arg(QCoreApplication::applicationVersion()));
}

bool installed() { return !g_file.isEmpty(); }

void note(const QString& what)
{
    if (installed()) write(what);
}

Mark::Mark(const char* what) : m_what(what)
{
    if (installed()) m_took.start();
}

Mark::~Mark()
{
    if (!installed() || !m_took.isValid()) return;
    const qint64 ms = m_took.elapsed();
    if (ms >= kMarkMs) g_steps << Step{QString::fromLatin1(m_what), ms, g_clock.elapsed()};
}

}  // namespace slow
