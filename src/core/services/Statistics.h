// What the statistics count (core/services/Dashboard.h makes the figures of it): the reading log, written by the reader
// (time read, pages turned and characters read per book and local day), and the flashcards gone through each day.
#pragma once

#include <QDate>
#include <QHash>
#include <QString>

namespace core {

class Library;

class ReadingLog {
public:
    explicit ReadingLog(Library* library);
    bool isOpen() const;
    // Adds to the book's totals for that day (and the time to this hour of the day's).
    void add(int bookId, const QDate& day, int seconds, int pages, qint64 chars);
    // Flashcards gone through that day (Next Card, a swipe on the phone): the dashboard's practice figures.
    void addPractised(const QDate& day, int cards = 1);

private:
    QString m_connection;
};

// Nothing read, no words and no practice yet.
bool nothingToCount(Library* library);

// The local days of UTC times ("2026-12-29T03:34:56Z", as words, notes and reviews have them). For thousands of them: the
// moment a UTC day turns into the next local one is worked out once.
class LocalDays {
public:
    QDate operator()(const QString& iso);

private:
    struct Turn {
        QDate before, after;
        QString at;   // "18:30:00"
    };
    QHash<QString, Turn> m_turns;
};

}  // namespace core
