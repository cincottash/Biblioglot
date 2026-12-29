// Speak, in Practice (the owner's request, 2026-12-28: "Add an Ai i can talk to in order to practice my pronunciation";
// both ways chosen from the previews): Repeat After Me, a sentence from the Word List said aloud with the unclear words
// marked and what to change, and Conversation, talking live about what is being read. The microphone button starts and
// ends each recording, and the conversation. What it shows is SpeakSession's, one for the whole app.
#pragma once

#include "SpeakSession.h"
#include "Theme.h"

#include <QPointer>
#include <QList>
#include <QWidget>

class QFrame;
class QLabel;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;
class SegmentedTabs;

class SpeakTool : public QWidget {
    Q_OBJECT
public:
    explicit SpeakTool(QWidget* parent = nullptr);
    void setSession(SpeakSession* session);
    SpeakSession* session() const { return m_session; }
    void setTheme(const Theme& t);
    void setCompact(bool on);   // beside the book: the width of the panel; the whole window: a column in the middle

signals:
    void translationSettingsRequested();

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private:
    class MicButton;
    class Bubble;
    QWidget* buildRepeat();
    QWidget* buildTalk();
    void refresh();
    void fillTalk();
    void showMic();

    QPointer<SpeakSession> m_session;
    Theme m_theme = Theme::midnight();

    SegmentedTabs* m_modes;
    QStackedWidget* m_pages;
    QScrollArea* m_repeatScroll;
    QScrollArea* m_talkScroll;
    QLabel* m_from;           // "From your word list: crujir"
    QLabel* m_sentence;
    QLabel* m_translation;
    QPushButton* m_hearIt;
    QPushButton* m_hearMe;
    QPushButton* m_next;
    QFrame* m_result;
    QLabel* m_resultIcon;
    QLabel* m_resultTitle;
    QLabel* m_resultNotes;
    QVBoxLayout* m_bubbles;
    QPushButton* m_startOver;
    QFrame* m_talkIntro;      // before the first word
    QList<core::SpokenTurn> m_shownTurns;   // the conversation as the bubbles have it
    QList<Bubble*> m_shown;
    bool m_shownTalking = false;
    bool m_newest = true;     // its newest words stay in view
    QLabel* m_problem;
    QPushButton* m_settings;
    MicButton* m_mic;
    QLabel* m_micText;
    QLabel* m_privacy;
};
