// Word Details (the owner's request, 2026-12-11: "it will open up a new window all about that one particular word with
// its meaning or multiple meanings and its use in context and the full sentence from across all the books that I
// highlighted it in. What it means in those different contexts, etc. Just all the information on a one page"): the
// word, its meaning shown and its other meanings, its definition and notes, every place it was read in (grouped by
// book: the whole sentence with the word in bold, what it means there and the sentence in the reader's language, Go to
// This Place), how often it was looked up, its decks; and its actions (Star, Change Meaning, Copy, Start Over, Delete).
// Opened from the Word List's right-click menu (Word Details…), which keeps only the most used actions since.
#pragma once

#include <QDialog>

class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace core {
class WordLog;
}

class WordDetailsDialog : public QDialog {
    Q_OBJECT
public:
    WordDetailsDialog(core::WordLog* log, bool interactive, QWidget* parent = nullptr);
    void showWord(int wordId);   // filled with this word and shown (raised when already open)
    void refresh();              // the same word again (changed elsewhere); closed when it is gone
    int wordId() const { return m_id; }

    // The word in its sentence, in bold (HTML), for each spelling of it the sentence has (any capitals); the sentence
    // escaped when the word isn't in it as written.
    static QString sentenceWithWord(const QString& sentence, const QStringList& forms);

signals:
    void placeRequested(int bookId, const QString& cfi, int spine, int start, int end);
    void changeMeaningRequested(int wordId);
    void speakRequested(const QString& text, const QString& language);
    void wordsChanged();         // starred, started over or deleted here: the Word List shows it

private:
    void fill();
    QLabel* text(const QString& s, const char* testId, const char* style = nullptr, bool rich = false);
    core::WordLog* m_log;
    bool m_interactive;
    int m_id = 0;
    QScrollArea* m_scroll;
    QWidget* m_body = nullptr;
    QVBoxLayout* m_lay = nullptr;
    QLabel* m_status;
    QPushButton* m_star;
    QPushButton* m_hear;
};
