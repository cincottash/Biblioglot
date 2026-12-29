#include "Statistics.h"

#include "Library.h"

#include <QDateTime>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimeZone>
#include <QVariant>

namespace core {

namespace {

QDate dayOf(const QString& iso)
{
    QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
    if (!t.isValid()) t = QDateTime::fromString(iso, Qt::ISODate);
    return t.isValid() ? t.toLocalTime().date() : QDate();
}

}  // namespace

QDate LocalDays::operator()(const QString& iso)
{
    if (iso.size() < 20 || iso[10] != QLatin1Char('T') || iso[13] != QLatin1Char(':') || !iso.endsWith(QLatin1Char('Z'))) return dayOf(iso);
    const QString day = iso.left(10);
    auto it = m_turns.constFind(day);
    if (it == m_turns.cend()) {
        Turn t;
        const QDate utc = QDate::fromString(day, Qt::ISODate);
        if (!utc.isValid()) return {};
        const QDateTime start(utc, QTime(0, 0), QTimeZone::UTC);
        t.before = start.toLocalTime().date();
        t.after = start.addSecs(86399).toLocalTime().date();
        if (t.before != t.after) t.at = t.after.startOfDay().toUTC().time().toString(QStringLiteral("HH:mm:ss"));
        it = m_turns.insert(day, t);
    }
    return it->at.isEmpty() || QStringView(iso).mid(11, 8) < it->at ? it->before : it->after;
}

bool nothingToCount(Library* library)
{
    if (!library || !library->isOpen()) return true;
    QSqlQuery q(QSqlDatabase::database(library->connectionName()));
    return !(q.exec(QStringLiteral("SELECT EXISTS(SELECT 1 FROM reading_log WHERE seconds>0) OR EXISTS(SELECT 1 FROM reading_log_remote WHERE seconds>0) "
                                   "OR EXISTS(SELECT 1 FROM words) OR EXISTS(SELECT 1 FROM reviews)")) &&
             q.next() && q.value(0).toInt() != 0);
}

ReadingLog::ReadingLog(Library* library) : m_connection(library ? library->connectionName() : QString()) {}

bool ReadingLog::isOpen() const { return !m_connection.isEmpty() && QSqlDatabase::database(m_connection, false).isOpen(); }

void ReadingLog::add(int bookId, const QDate& day, int seconds, int pages, qint64 chars)
{
    if (!isOpen() || bookId <= 0 || !day.isValid() || (seconds <= 0 && pages <= 0)) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO reading_log (book_id, day, seconds, pages, chars) VALUES (?,?,?,?,?) "
                             "ON CONFLICT(book_id, day) DO UPDATE SET seconds=seconds+excluded.seconds, pages=pages+excluded.pages, "
                             "chars=chars+excluded.chars"));
    q.addBindValue(bookId);
    q.addBindValue(day.toString(Qt::ISODate));
    q.addBindValue(qMax(0, seconds));
    q.addBindValue(qMax(0, pages));
    q.addBindValue(qMax<qint64>(0, chars));
    q.exec();
    // The hour of the day it was read in (the dashboard's Time of Day; this device's, from 2026-12-07 on).
    if (seconds > 0) {
        QSqlQuery h(QSqlDatabase::database(m_connection));
        h.prepare(QStringLiteral("INSERT INTO reading_hours (day, hour, seconds) VALUES (?,?,?) "
                                 "ON CONFLICT(day, hour) DO UPDATE SET seconds=seconds+excluded.seconds"));
        h.addBindValue(day.toString(Qt::ISODate));
        h.addBindValue(QTime::currentTime().hour());
        h.addBindValue(seconds);
        h.exec();
    }
}

void ReadingLog::addPractised(const QDate& day, int cards)
{
    if (!isOpen() || !day.isValid() || cards <= 0) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO practice_log (day, cards) VALUES (?,?) ON CONFLICT(day) DO UPDATE SET cards=cards+excluded.cards"));
    q.addBindValue(day.toString(Qt::ISODate));
    q.addBindValue(cards);
    q.exec();
}

}  // namespace core
