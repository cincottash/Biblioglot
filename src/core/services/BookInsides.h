// What a book's Details take from its own file, read on another thread while they are open: the description, and which
// Spanish it is written in (Dialect.h). Nothing of it is kept: a whole book is gone through in well under a second.
#pragma once

#include "Dialect.h"

#include <QDate>
#include <QObject>

#include <memory>

namespace core {

struct BookInsides {
    QString description;
    Dialect dialect;
};

// A day as the Details write it: "December 25, 2013", without the day of the week.
QString detailsDate(const QDate& day);

// Here and now. `language`: the library's code for the book.
BookInsides readInsides(const QString& path, const QString& language, const std::atomic<bool>* stop = nullptr);

class BookInsidesReader : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    ~BookInsidesReader() override { stop(); }

    // ready() follows, except for a file that isn't there, a very large one, or one with nothing to look for. The book
    // asked for before is given up.
    void read(const QString& path, const QString& language);
    void stop();

signals:
    void ready(const core::BookInsides& found);

private:
    std::shared_ptr<std::atomic<bool>> m_stop;
};

}  // namespace core
