// Project Gutenberg's full list, fetched when the reader asks for it (core/services/GutenbergFacts): what it brings, the
// button, then its progress with Cancel. In Add Books From Library and in a book's details; hidden once the list is here.
#pragma once

#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;

namespace core {
class GutenbergFacts;
}

class ListFetchRow : public QWidget {
    Q_OBJECT
public:
    ListFetchRow(core::GutenbergFacts* facts, const QString& what, QWidget* parent = nullptr);
    // There is something to fetch, and this build can.
    static bool wanted(const core::GutenbergFacts* facts);

private:
    void showFetching(bool on);

    core::GutenbergFacts* m_facts;
    QLabel *m_what, *m_error;
    QPushButton *m_get, *m_cancel;
    QProgressBar* m_bar;
};
