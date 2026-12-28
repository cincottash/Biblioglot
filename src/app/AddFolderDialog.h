// Add Folder: where a folder's books stay, asked before any of them is added (the owner's request, 2026-12-28, for the whole
// of Project Gutenberg: "make sure that when I go to add this folder, there's like an option to exclude that folder and only
// add that folder as a local copy so I don't accidentally sync it"). It counts the books while it is open; more than
// kManyBooks start on This Computer Only.
#pragma once

#include "Theme.h"

#include "core/services/LocalCatalog.h"

#include <QDialog>

#include <atomic>
#include <functional>
#include <memory>

class QCheckBox;
class QLabel;
class QPushButton;

class AddFolderDialog : public QDialog {
    Q_OBJECT
public:
    using Confirm = std::function<bool(const QString& title, const QString& text)>;
    static constexpr int kManyBooks = 500;

    AddFolderDialog(const QString& folder, const Theme& theme, QWidget* parent = nullptr);
    ~AddFolderDialog() override;

    void setConfirm(Confirm c) { m_confirm = std::move(c); }
    void setSyncOn(bool on);                 // signed in to Google Drive: books added as synced are uploaded
    bool thisComputerOnly() const { return m_local; }
    bool looksForNew() const;
    bool skipsAudio() const;
    bool isCounting() const { return m_counting; }

    void accept() override;

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void choose(bool local, bool byHand);
    void show(const core::LocalCatalog::Contents& c, bool finished);
    QWidget* card(const char* icon, const QString& title, QLabel** text, bool local);
    void updateCards();

    QString m_folder;
    Theme m_theme;
    Confirm m_confirm;
    core::LocalCatalog::Contents m_contents;
    bool m_local = true, m_chosen = false, m_counting = true, m_syncOn = false;
    QLabel *m_name, *m_what, *m_localText = nullptr, *m_syncText = nullptr;
    QWidget *m_localCard, *m_syncCard;
    QLabel *m_localDot = nullptr, *m_syncDot = nullptr, *m_note;
    QCheckBox *m_look, *m_skipAudio;
    QPushButton* m_add;
    std::shared_ptr<std::atomic<bool>> m_stop;
};
