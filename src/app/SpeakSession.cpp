#include "SpeakSession.h"

#include "core/services/WordLog.h"
#include "core/translate/LanguagePacks.h"

#include <QRandomGenerator>

#include <algorithm>

namespace {
constexpr int kLongestMs = 30000;         // one recording
constexpr int kShortestBytes = 2 * core::kSpeechRate * 3 / 10;   // 0.3 s: a tap, not an answer
constexpr int kTopicWords = 8;
}  // namespace

SpeakSession::SpeakSession(QObject* parent) : QObject(parent), m_coach(new core::SpeakCoach(this)), m_recorder(new VoiceRecorder(this))
{
    // The level comes many times a second: a screen redraws only its button for it.
    connect(m_recorder, &VoiceRecorder::changed, this, [this, was = false, played = false]() mutable {
        const bool recording = m_recorder->isRecording(), playing = m_recorder->isPlaying();
        if (recording == was && playing == played) return emit levelChanged();
        was = recording;
        played = playing;
        emit changed();
    });
    connect(m_recorder, &VoiceRecorder::recorded, this, &SpeakSession::send);
    connect(m_recorder, &VoiceRecorder::failed, this, &SpeakSession::setProblem);
}

void SpeakSession::setGemini(const QString& key, const QString& model, bool on)
{
    m_coach->setKey(on ? key : QString());
    m_coach->setModel(model);
    m_on = on;
    emit changed();
}

QList<core::WordEntry> SpeakSession::words() const
{
    QList<core::WordEntry> out;
    if (!m_log) return out;
    const QStringList offline = m_around ? m_around().offlineBooks : QStringList();
    for (const core::WordEntry& w : m_log->words())
        if (w.language == m_language && !(w.bookId && offline.contains(QString::number(w.bookId)))) out << w;
    return out;
}

QSet<int> SpeakSession::allowed() const
{
    QSet<int> out{0};   // 0: the app's own sentences
    for (const core::WordEntry& w : words()) out << w.id;
    return out;
}

bool SpeakSession::replaceIfNotAllowed()
{
    if (m_mode != Repeat || allowed().contains(m_sentence.wordId)) return false;
    collect(false);
    setProblem(tr("That sentence isn't available any more. Here is another one."));
    return true;
}

void SpeakSession::collect(bool keepCurrent)
{
    const quint32 seed = m_seeded ? m_seed : QRandomGenerator::global()->bounded(1u, 0xffffffffu);
    m_waiting = core::speakSentences(words(), m_language, seed);
    // The one showing stays, unless its word went meanwhile (removed, or its book is kept offline now).
    if (keepCurrent && m_sentence.wordId)
        keepCurrent = std::any_of(m_waiting.cbegin(), m_waiting.cend(), [this](const core::SpeakSentence& s) { return s.text == m_sentence.text; });
    if (m_waiting.isEmpty()) m_waiting = core::starterSentences(m_language, core::languages::readerLanguage());
    if (keepCurrent && !m_sentence.text.isEmpty()) {
        m_waiting.removeIf([this](const core::SpeakSentence& s) { return s.text == m_sentence.text; });
        return;
    }
    if (m_mode == Repeat) m_coach->cancel();   // how the last one went doesn't belong to the next
    // Not the sentence just said again, when there are others.
    if (m_waiting.size() > 1 && m_waiting.first().text == m_sentence.text) m_waiting.move(0, m_waiting.size() - 1);
    m_sentence = m_waiting.takeFirst();
    m_check.reset();
    m_mine.clear();
}

void SpeakSession::open()
{
    ++m_shown;
    // Spanish and English are the app's two languages: the one that isn't the reader's is practised.
    const QString spoken = core::languages::readerLanguage() == QLatin1String("es") ? QStringLiteral("en") : QStringLiteral("es");
    const bool same = spoken == m_language;
    m_language = spoken;
    collect(same);
    if (!same || m_turns.isEmpty()) startOver();
    else emit changed();
}

void SpeakSession::leave()
{
    m_shown = qMax(0, m_shown - 1);
    quiet();
}

void SpeakSession::setAway(bool away)
{
    m_away = away;
    // Only a recording: Android's own question about the microphone also makes the app inactive. Nothing is recorded yet
    // then, and the recording starts once it is answered.
    if (away && state() == Recording) quiet();
}

void SpeakSession::quiet()
{
    m_recorder->cancel();
    m_recorder->stopPlaying();
}

void SpeakSession::setMode(Mode m)
{
    if (m == m_mode) return;
    quiet();
    m_coach->cancel();
    m_mode = m;
    m_problem.clear();
    emit changed();
    // The other side opens the conversation aloud.
    if (m == Conversation && m_turns.size() == 1 && missing().isEmpty()) hearTurn(0);
}

SpeakSession::State SpeakSession::state() const
{
    if (m_recorder->isRecording()) return Recording;
    return m_coach->isAsking() ? Asking : Ready;
}

QString SpeakSession::missing() const
{
    if (!m_on) return tr("Speak uses Gemini, which is switched off in Settings > Translation.");
    return m_coach->hasKey() ? QString() : tr("Speak needs a Gemini key (Settings > Translation).");
}

QString SpeakSession::buttonText() const
{
    switch (state()) {
    case Recording: return m_mouse ? tr("Listening… Click When Done") : tr("Listening… Tap When Done");
    case Asking:
        if (m_mode == Repeat) return m_mouse ? tr("Checking… Click to Cancel") : tr("Checking… Tap to Cancel");
        return m_mouse ? tr("Answering… Click to Cancel") : tr("Answering… Tap to Cancel");
    default: break;
    }
    if (m_mode == Conversation) return m_mouse ? tr("Click to Answer") : tr("Tap to Answer");
    if (m_check) return m_mouse ? tr("Click and Say It Again") : tr("Tap and Say It Again");
    return m_mouse ? tr("Click and Say It") : tr("Tap and Say It");
}

void SpeakSession::setProblem(const QString& p)
{
    m_problem = p;
    emit changed();
}

void SpeakSession::toggle()
{
    switch (state()) {
    case Recording: return m_recorder->stop();   // recorded() sends it
    case Asking:
        m_coach->cancel();
        emit changed();
        return;
    default: break;
    }
    if (const QString why = missing(); !why.isEmpty()) return setProblem(why);
    if (replaceIfNotAllowed()) return;
    m_problem.clear();
    emit hushRequested();
    m_recorder->start(kLongestMs);
    emit changed();
}

void SpeakSession::send()
{
    const QByteArray pcm = m_recorder->recording();
    // Nothing is sent when nothing was said.
    if (pcm.size() < kShortestBytes || core::loudest(pcm) < core::kSilence)
        return setProblem(tr("Nothing was heard. Try again a little closer to the microphone."));
    if (replaceIfNotAllowed()) return;   // its book was kept offline while it was said: nothing is sent
    if (m_mode == Repeat) {
        m_mine = pcm;
        m_check.reset();
        m_coach->check(m_sentence.text, m_language, pcm, [this](const core::SpokenCheck& c, const QString& problem) {
            if (!problem.isEmpty()) return setProblem(problem);
            if (!c.speech) return setProblem(tr("Nothing was heard. Try again a little closer to the microphone."));
            m_check = c;
            emit changed();
        });
    } else {
        core::SpeakTopic topic;
        topic.language = m_language;
        if (m_around) {
            const Around a = m_around();
            topic.bookTitle = a.title;
            topic.bookAuthor = a.author;
        }
        for (const core::WordEntry& w : words()) {
            if (topic.words.size() == kTopicWords) break;
            if (!w.passage) topic.words << w.headword();
        }
        m_coach->answer(topic, m_turns, pcm, [this](const core::SpokenTurn& mine, const core::SpokenTurn& reply, const QString& problem) {
            if (!problem.isEmpty()) return setProblem(problem);
            m_turns << mine << reply;
            emit changed();
            if (m_shown && !m_away) emit sayRequested(reply.text, m_language);   // not over the book, nor behind another app
        });
    }
    emit changed();
}

// ---------------------------------------------------------------- Repeat After Me

QString SpeakSession::sentenceHtml(const QColor& mark) const
{
    const QString& s = m_sentence.text;
    if (!m_check) return s.toHtmlEscaped();
    QString out;
    int at = 0;
    for (const core::SpokenWord& w : m_check->words) {
        if (w.clear) continue;
        out += s.mid(at, w.start - at).toHtmlEscaped();
        out += QStringLiteral("<font color=\"%1\"><b><u>%2</u></b></font>").arg(mark.name(), s.mid(w.start, w.length).toHtmlEscaped());
        at = w.start + w.length;
    }
    return out + s.mid(at).toHtmlEscaped();
}

QString SpeakSession::checkTitle() const
{
    if (!m_check) return {};
    const int all = int(m_check->words.size()), clear = m_check->clearWords();
    return clear == all ? tr("Every word clear") : tr("%1 of %2 words clear").arg(clear).arg(all);
}

QStringList SpeakSession::checkNotes() const
{
    QStringList out;
    if (!m_check) return out;
    for (const core::SpokenWord& w : m_check->words) {
        if (w.clear) continue;
        if (out.size() == core::SpeakCoach::kTips) break;   // the rest are only marked in the sentence
        const QString word = QStringLiteral("<b>%1</b>").arg(m_sentence.text.mid(w.start, w.length).toHtmlEscaped());
        QString note = w.heard.isEmpty() ? tr("%1 wasn't heard.").arg(word) : tr("%1 sounded like “%2”.").arg(word, w.heard.toHtmlEscaped());
        if (!w.tip.isEmpty()) note += QLatin1Char(' ') + w.tip.toHtmlEscaped();
        out << note;
    }
    return out;
}

void SpeakSession::nextSentence()
{
    quiet();
    m_coach->cancel();
    m_problem.clear();
    m_waiting.removeIf([ok = allowed()](const core::SpeakSentence& s) { return !ok.contains(s.wordId); });
    if (m_waiting.isEmpty()) {
        collect(false);   // all said once: again, in another order
    } else {
        m_sentence = m_waiting.takeFirst();
        m_check.reset();
        m_mine.clear();
    }
    emit changed();
}

void SpeakSession::hearSentence()
{
    m_recorder->stopPlaying();
    if (!m_sentence.text.isEmpty()) emit sayRequested(m_sentence.text, m_language);
}

void SpeakSession::hearMe()
{
    if (m_recorder->isPlaying()) return m_recorder->stopPlaying();
    if (!canHearMe()) return;
    emit hushRequested();
    m_recorder->play(m_mine);   // the recorder's last one may be the conversation's
}

// ---------------------------------------------------------------- Conversation

QString SpeakSession::noteHtml(const QString& note)
{
    if (note.isEmpty()) return tr("Clear.");
    const qsizetype colon = note.indexOf(QLatin1Char(':'));
    if (colon <= 0 || colon > 40) return note.toHtmlEscaped();
    return QStringLiteral("<b>%1</b>%2").arg(note.left(colon).toHtmlEscaped(), note.mid(colon).toHtmlEscaped());
}

void SpeakSession::startOver()
{
    if (m_mode == Conversation) {
        quiet();
        m_coach->cancel();
    }
    m_problem.clear();
    m_turns = {core::SpokenTurn{false, core::conversationOpening(m_language), {}, core::conversationOpening(core::languages::readerLanguage())}};
    emit changed();
}

void SpeakSession::hearTurn(int i)
{
    if (i < 0 || i >= m_turns.size() || m_turns[i].mine || m_recorder->isRecording()) return;
    emit sayRequested(m_turns[i].text, m_language);
}
