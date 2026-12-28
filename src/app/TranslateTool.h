// Translate, in Practice (the owner's request, 2026-11-28: "a google translate esque tool"): type or paste on one
// side, the translation appears on the other as you type. Spanish and English either way, with a button to swap them;
// Copy, Hear (both sides), Add to Word List for a word or a short phrase, and Ask Gemini when Gemini is kept for
// Explain This Sentence. The same engines and settings as the reader's lookups (Settings > Translation), or one engine
// chosen in its own drop-down, for Translate only (the owner's request, 2026-11-29).
#pragma once

#include "Theme.h"

#include "core/translate/Translation.h"

#include <QWidget>

class QBoxLayout;
class QComboBox;
class QFrame;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTimer;
class QToolButton;
struct Settings;

namespace core {
class OfflineTranslator;
class TranslationService;
class WordLog;
}

class TranslateTool : public QWidget {
    Q_OBJECT
public:
    explicit TranslateTool(Settings& settings, QWidget* parent = nullptr);
    void setTranslator(core::TranslationService* service);
    // The offline translator, to say when it has no model for these two languages yet, and to download it.
    void setOfflineTranslator(core::OfflineTranslator* offline);
    void setWordLog(core::WordLog* log) { m_log = log; }
    void setTheme(const Theme& t);
    void setCompact(bool on);   // beside the book: one box above the other; the whole window: side by side

    // Tests (and the boxes' own use).
    void setSourceText(const QString& text);
    QString sourceText() const;
    QString resultText() const;
    QString fromLanguage() const;
    QString toLanguage() const;
    void setLanguages(const QString& from, const QString& to);
    void translateNow();
    void swapLanguages();
    void askGemini();
    // The engine drop-down (Translate only, not the reader's lookups): "" Automatic, else an engine's name.
    QString engine() const;
    void setEngine(const QString& name);
    void refreshEngines();   // the engines set up now (after Settings > Translation changes)
    bool isTranslating() const { return m_lookupId != 0; }
    const core::TranslationResult& result() const { return m_result; }
    static constexpr int kDelayMs = 700;   // after the last key, before asking
    static constexpr int kMaxChars = 4000;

signals:
    void speakRequested(const QString& text, const QString& language);
    void wordAdded(int wordId);

protected:
    void showEvent(QShowEvent* e) override;

private:
    void ask(const QString& onlyProvider);
    void showResult(const core::TranslationResult& r, const QString& why);
    void updateButtons();
    bool canAskGemini() const;
    // The model the offline translator needs for these languages ("en-es"); empty when it has it, or isn't set up.
    QString missingModel() const;
    void showModelOffer();   // the button under "No translation.": download it, or cancel the download
    QString code(const QComboBox* box) const;

    Settings& m_settings;
    core::TranslationService* m_translator = nullptr;
    core::OfflineTranslator* m_offline = nullptr;
    core::WordLog* m_log = nullptr;
    Theme m_theme = Theme::midnight();
    int m_lookupId = 0;
    QString m_asked;   // the text the last answer is for
    core::TranslationResult m_result;

    QBoxLayout* m_boxes;
    QComboBox* m_from;
    QComboBox* m_to;
    QToolButton* m_swap;
    QComboBox* m_engine;
    QFrame* m_inBox;
    QFrame* m_outBox;
    QPlainTextEdit* m_input;
    QLabel* m_count;
    QToolButton* m_clear;
    QToolButton* m_hearIn;
    QLabel* m_output;
    QLabel* m_details;
    QPushButton* m_getModel;
    QLabel* m_source;
    QToolButton* m_hearOut;
    QPushButton* m_copy;
    QPushButton* m_add;
    QPushButton* m_askGemini;
    QTimer* m_timer;
};
