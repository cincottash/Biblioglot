// Change Meaning, from the Word List (the owner's request, 2026-12-08): type a meaning, or take one of the meanings the
// translation engines give for the word (the offline dictionary, the offline translator, Gemini, LM Studio), or one of
// the word's own other meanings. Each engine is asked by name as the dialog opens; its answers fill in as they come.
#pragma once

#include "core/services/WordLog.h"

#include <QDialog>
#include <QSet>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace core {
class MeaningChoices;
class TranslationService;
}

class MeaningDialog : public QDialog {
    Q_OBJECT
public:
    // `offlineOnly`: the word's book is kept offline (Keep This Book Offline): the online engines aren't asked.
    MeaningDialog(const core::WordEntry& word, core::TranslationService* service, bool offlineOnly, QWidget* parent = nullptr);

    int wordId() const { return m_word.id; }
    QString meaning() const;            // the meaning in the box
    // The other meanings of the engine whose meaning is in the box (kept among the word's other meanings); empty when
    // the box holds a meaning typed or one of the word's own.
    QStringList moreMeanings() const;
    // Every meaning offered, under its source ("Offline Dictionary: rope"), for tests.
    QStringList offered() const;
    void choose(const QString& source, const QString& meaning);   // as a click on it
    bool asking() const;
    QLineEdit* edit() const { return m_edit; }
    QTreeWidget* choices() const { return m_tree; }
    // The groups folded (the owner's request, 2026-12-10: "I should be able to collapse these lists"): a click on a
    // group's name (or its arrow) folds or unfolds it; folded, its name says how many meanings it has. By their source
    // ("saved", an engine's name), kept between dialogs (the settings).
    void setFoldedGroups(const QStringList& keys);
    QStringList foldedGroups() const;
    void toggleGroup(const QString& label);   // as a click on the group with this name (tests)

signals:
    void meaningChosen(int wordId, const QString& meaning, const QStringList& more);
    void foldedGroupsChanged(const QStringList& keys);

private:
    void fill();
    void updateGroupText(QTreeWidgetItem* g);
    QSet<QString> m_folded;
    QString sourceLabel(const QString& engine) const;
    core::WordEntry m_word;
    core::MeaningChoices* m_lookups;
    QLineEdit* m_edit;
    QTreeWidget* m_tree;
    QPushButton* m_save;
    QString m_chosenSource;             // the source of the meaning last clicked
};
