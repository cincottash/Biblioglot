// Speak (core/practice/Speaking.h) as the screens show it: the sentence to say and how it went (Repeat After Me), the
// conversation so far, the microphone button's state, and what went wrong. One for the whole app, shared by the
// computer's and the phone's: a conversation started beside the book goes on in the whole window.
#pragma once

#include "VoiceRecorder.h"

#include "core/practice/Speaking.h"

#include <QColor>
#include <QObject>
#include <QSet>

#include <functional>
#include <optional>

namespace core {
class WordLog;
struct WordEntry;
}

class SpeakSession : public QObject {
    Q_OBJECT
public:
    enum Mode { Repeat, Conversation };
    enum State { Ready, Recording, Asking };

    explicit SpeakSession(QObject* parent = nullptr);

    void setWordLog(core::WordLog* log) { m_log = log; }
    // `on`: Gemini is switched on in the settings (Speak has no other engine).
    void setGemini(const QString& key, const QString& model, bool on);
    // Asked each time it matters: the book being read, which the conversation may name (empty: none, or one kept
    // offline), and the books kept offline, of which nothing is sent (not their sentences, not their words).
    struct Around {
        QString title, author;
        QStringList offlineBooks;   // their ids
    };
    void setAround(std::function<Around()> around) { m_around = std::move(around); }

    // The screen is shown: the Word List's sentences read again. The one showing stays.
    void open();
    // The screen is left: a recording under way is dropped; an answer still coming is kept, but not read aloud. One
    // leave() for each open(): the screen beside the book can open before the whole window's closes.
    void leave();
    // Another app is in front (the phone): as when left, until it is back.
    void setAway(bool away);

    QString language() const { return m_language; }   // the one spoken: the other of the reader's two
    Mode mode() const { return m_mode; }
    void setMode(Mode m);
    State state() const;
    double level() const { return m_recorder->level(); }   // 0 to 1, while recording
    // The microphone button: records, then sends what was said; while it is being checked, gives that up.
    void toggle();
    QString buttonText() const;   // what the microphone button does now
    void setMouse(bool on) { m_mouse = on; }   // "Click and Say It" (the computer), not "Tap"
    QString problem() const { return m_problem; }
    void setProblem(const QString& p);   // also the voice's: none is installed for the language
    // Empty when Speak can be used; else what is missing (a Gemini key, or Gemini switched on).
    QString missing() const;

    // Repeat After Me.
    const core::SpeakSentence& sentence() const { return m_sentence; }
    // The sentence with its unclear words marked in `mark`, as rich text.
    QString sentenceHtml(const QColor& mark) const;
    const std::optional<core::SpokenCheck>& check() const { return m_check; }
    QString checkTitle() const;        // "4 of 5 words clear"
    QStringList checkNotes() const;    // one for each unclear word, as rich text
    void nextSentence();
    void hearSentence();
    bool canHearMe() const { return m_mode == Repeat && !m_mine.isEmpty() && !m_recorder->isRecording(); }
    void hearMe();   // plays the recording; again: stops
    bool isPlaying() const { return m_recorder->isPlaying(); }

    // Conversation.
    const QList<core::SpokenTurn>& turns() const { return m_turns; }
    // What to change in one of mine, its word in bold ("río: start with a rolled r."); "Clear." when nothing is.
    static QString noteHtml(const QString& note);
    void startOver();
    void hearTurn(int i);

    VoiceRecorder* recorder() const { return m_recorder; }
    core::SpeakCoach* coach() const { return m_coach; }
    void setSeedForTests(quint32 seed) { m_seed = seed; m_seeded = true; }   // 0: the Word List's own order

signals:
    void changed();        // anything but the level
    void levelChanged();
    void sayRequested(const QString& text, const QString& language);   // with the voices and settings of reading
    void hushRequested();  // nothing is read aloud while the microphone listens

private:
    void collect(bool keepCurrent);
    void send();
    void quiet();   // no recording, no recording played
    QList<core::WordEntry> words() const;  // the spoken language's, without those of books kept offline; newest first
    // The words whose sentences may still go to Gemini: in the list, their book not kept offline since.
    QSet<int> allowed() const;
    bool replaceIfNotAllowed();   // true: another sentence shows now, with the reason

    core::WordLog* m_log = nullptr;
    core::SpeakCoach* m_coach;
    VoiceRecorder* m_recorder;
    bool m_on = true, m_mouse = false, m_away = false;
    int m_shown = 0;   // screens showing it
    QString m_language, m_problem;
    std::function<Around()> m_around;
    Mode m_mode = Repeat;
    QList<core::SpeakSentence> m_waiting;   // the ones after the sentence showing
    core::SpeakSentence m_sentence;
    std::optional<core::SpokenCheck> m_check;
    QByteArray m_mine;                      // the recording Hear Me plays: this sentence's
    QList<core::SpokenTurn> m_turns;
    quint32 m_seed = 0;
    bool m_seeded = false;
};
