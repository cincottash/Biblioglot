// Redefine in Context (core::ContextMeanings): what is left (words, sentences, about how many questions and minutes),
// Try 20 Words (asked, written nowhere: each word's meanings before and after, and what it means in each sentence),
// Start and Stop, and Undo Last Run. The run belongs to the main window: closing this keeps it going.
#pragma once

#include <QDialog>

class QLabel;
class QProgressBar;
class QPushButton;
class QTreeWidget;

namespace core {
class ContextMeanings;
}

class ContextDialog : public QDialog {
    Q_OBJECT
public:
    // `folder`: where the undo lists and the library's copies go (the app data folder).
    ContextDialog(core::ContextMeanings* pass, const QString& folder, bool interactive, QWidget* parent = nullptr);
    void count();                 // what is left, worked out again
    void startTrial();
    void startRun();
    void undoLastRun();
    // Remove Unused Meanings…: the words that would lose meanings shown first (the table), then asked; a copy of the
    // library and an undo list first (Undo Last Run puts them back).
    void removeUnused();
    QString lastUndoFile() const; // the newest undo list not undone yet (empty: none)
    QTreeWidget* changes() const { return m_table; }

signals:
    void wordsChanged();          // a run wrote words (or Undo put them back): the Word List shows them again

private:
    void update();
    void showChanges();
    core::ContextMeanings* m_pass;
    QString m_folder;
    bool m_interactive;
    QLabel* m_counts;
    QLabel* m_status;
    QProgressBar* m_bar;
    QTreeWidget* m_table;
    QPushButton* m_trial;
    QPushButton* m_start;
    QPushButton* m_stop;
    QPushButton* m_undo;
    QPushButton* m_unused;
    bool m_showingUnused = false;   // the table lists the meanings to take away, not a run's changes
};
