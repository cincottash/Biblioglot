// Details (the approved drawing of 2026-12-29; the owner: "i wish my gutenberg books had covers and metadata"): a book's
// cover, its author's years, language (and whether it is Spain's Spanish or Latin America's), reading level, popularity,
// topics and description, from the library, the book's own file and Project Gutenberg's lists. Opened from the book's
// right-click menu or the small button on a cover under the mouse; nothing is changed here (Edit Details… does that).
#pragma once

#include "Theme.h"

#include "core/services/BookInsides.h"
#include "core/services/GutenbergFacts.h"

#include <QDialog>
#include <QImage>

#include <functional>

class QLabel;
class QMenu;
class QPushButton;
class QScrollArea;
class ListFetchRow;

namespace core {
class FileCovers;
}

struct BookInfo {
    int id = 0;                        // the library's, or a folder's book by its number there, negated
    QString title, author, language;   // as the library lists them; the language's code
    QString progress;                  // "42%", "Finished", "Not Started"
    QString added;
    QString path;                      // empty: the file isn't on this computer
    QImage cover;                      // the library's own; null: the file is asked for one
    core::GutenbergBook gutenberg;     // number 0: not one of theirs
};

class BookInfoDialog : public QDialog {
    Q_OBJECT
public:
    // `facts`: Project Gutenberg's lists, null without a folder of its books.
    BookInfoDialog(const BookInfo& info, core::GutenbergFacts* facts, const Theme& theme, QWidget* parent = nullptr);
    ~BookInfoDialog() override;

    void setInfo(const BookInfo& info);
    void setCollections(std::function<void(QMenu*)> fill);   // Add to Collection's menu, filled when it opens
    void say(const QString& text);                           // beside the buttons: "Added to "Classics"."
    int bookId() const { return m_info.id; }

    static QString readingLevel(int ease);                   // "Fairly Easy", empty when not known
    static QString levelName(int level);                     // GutenbergFacts::levelOf()
    static QString yearsShown(const QString& years);         // "1864–1936", "born 1957", "died 1468"
    static QStringList topicsShown(const core::GutenbergBook& b);
    static QString topicTitle(const QString& topic);         // one of Project Gutenberg's categories, in the app's language

signals:
    void openRequested(int id);

private:
    void fill();
    void showCover(const QImage& image);
    void fit();
    void readInsides();

    BookInfo m_info;
    Theme m_theme;
    core::GutenbergFacts* m_facts;
    core::FileCovers* m_covers;
    core::BookInsidesReader* m_reader;
    core::BookInsides m_insides;                             // out of the book's own file
    QLabel* m_cover;
    QScrollArea* m_scroll;
    QWidget* m_body = nullptr;
    ListFetchRow* m_fetch = nullptr;
    QLabel* m_said;
    QPushButton *m_add, *m_open;
};
