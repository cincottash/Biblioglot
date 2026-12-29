#include "SpeakSession.h"

#include "core/services/WordLog.h"
#include "core/translate/LanguagePacks.h"

#include <QRandomGenerator>

#include <algorithm>
#include <utility>

namespace {
constexpr int kLongestMs = 30000;         // one recording
constexpr int kShortestBytes = 2 * core::kSpeechRate * 3 / 10;   // 0.3 s: a tap, not an answer
constexpr int kTopicWords = 8;
}  // namespace

SpeakSession::SpeakSession(QObject* parent)
    : QObject(parent), m_coach(new core::SpeakCoach(this)), m_recorder(new VoiceRecorder(this)), m_live(new core::LiveTalk(this)), m_sound(new TalkSound(this))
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

    // The conversation: the microphone to Gemini, its voice to the loudspeaker, and what both say as text.
    connect(m_sound, &TalkSound::started, this, &SpeakSession::connectTalk);
    connect(m_sound, &TalkSound::failed, this, &SpeakSession::endTalk);
    connect(m_sound, &TalkSound::levelChanged, this, &SpeakSession::levelChanged);
    connect(m_sound, &TalkSound::heard, this, [this](const QByteArray& pcm) {
        if (!m_away) m_live->hear(pcm);
    });
    connect(m_sound, &TalkSound::talkingChanged, this, [this] {
        if (!m_talking) return;
        m_silent.start();
        emit changed();
    });
    connect(m_live, &core::LiveTalk::ready, this, &SpeakSession::changed);
    connect(m_live, &core::LiveTalk::voice, m_sound, &TalkSound::play);
    connect(m_live, &core::LiveTalk::heardText, this, &SpeakSession::addHeard);
    connect(m_live, &core::LiveTalk::saidText, this, &SpeakSession::addSaid);
    connect(m_live, &core::LiveTalk::interrupted, this, [this] {
        m_sound->hush();
        closeTurns(true);
        emit changed();
    });
    connect(m_live, &core::LiveTalk::turnOver, this, [this] {
        closeTurns(false);
        emit changed();
    });
    connect(m_live, &core::LiveTalk::tip, this, [this](const QString& word, const QString& advice) {
        m_tip += (m_tip.isEmpty() ? QString() : QStringLiteral("\n")) + word + QStringLiteral(": ") + advice;
        if (m_mineAt < 0) return;   // the words it is about aren't written down yet
        placeTip(m_mineAt);
        emit changed();
    });
    connect(m_live, &core::LiveTalk::ended, this, &SpeakSession::endTalk);
    m_silent.setSingleShot(true);
    m_silent.setInterval(kSilentMs);
    connect(&m_silent, &QTimer::timeout, this, [this] { endTalk(tr("Nobody spoke for a while, so the conversation ended.")); });
    m_grace.setSingleShot(true);
    m_grace.setInterval(kAwayMs);
    connect(&m_grace, &QTimer::timeout, this, [this] { endTalk(); });
}

void SpeakSession::setGemini(const QString& key, const QString& model, bool on)
{
    m_coach->setKey(on ? key : QString());
    m_coach->setModel(model);
    m_key = m_coach->hasKey() ? key.trimmed() : QString();
    m_on = on;
    if (!missing().isEmpty()) endTalk();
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
    if (!same) startOver();
    else emit changed();
}

void SpeakSession::leave()
{
    m_shown = qMax(0, m_shown - 1);
    quiet();
    if (!m_shown) endTalk();
}

void SpeakSession::setAway(bool away)
{
    m_away = away;
    // Only a recording: Android's own question about the microphone also makes the app inactive. Nothing is recorded yet
    // then, and the recording starts once it is answered.
    if (away && state() == Recording) quiet();
    if (!away) m_grace.stop();
    else if (m_talking && m_sound->isOn()) m_grace.start();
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
    endTalk();
    m_coach->cancel();
    m_wanted.clear();
    m_mode = m;
    m_problem.clear();
    emit changed();
}

SpeakSession::State SpeakSession::state() const
{
    if (m_talking) return !m_sound->isOn() || !m_live->isReady() ? Connecting : m_sound->isTalking() ? Speaking : Listening;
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
    case Asking: return m_mouse ? tr("Checking… Click to Cancel") : tr("Checking… Tap to Cancel");
    case Connecting: return m_mouse ? tr("Connecting… Click to Cancel") : tr("Connecting… Tap to Cancel");
    case Listening: return m_mouse ? tr("Listening… Click to End") : tr("Listening… Tap to End");
    case Speaking: return m_mouse ? tr("Talking… Click to End") : tr("Talking… Tap to End");
    default: break;
    }
    if (m_mode == Conversation) {
        if (m_turns.isEmpty()) return m_mouse ? tr("Click and Talk") : tr("Tap and Talk");
        return m_mouse ? tr("Click to Go On Talking") : tr("Tap to Go On Talking");
    }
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
    if (m_talking) return endTalk();
    switch (state()) {
    case Recording: return m_recorder->stop();   // recorded() sends it
    case Asking:
        m_coach->cancel();
        emit changed();
        return;
    default: break;
    }
    if (const QString why = missing(); !why.isEmpty()) return setProblem(why);
    if (m_mode == Conversation) return beginTalk();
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
    m_mine = pcm;
    m_check.reset();
    m_coach->check(m_sentence.text, m_language, pcm, [this](const core::SpokenCheck& c, const QString& problem) {
        if (!problem.isEmpty()) return setProblem(problem);
        if (!c.speech) return setProblem(tr("Nothing was heard. Try again a little closer to the microphone."));
        m_check = c;
        emit changed();
    });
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
    QStringList out;
    for (const QString& line : note.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0 || colon > 40) out << line.toHtmlEscaped();
        else out << QStringLiteral("<b>%1</b>%2").arg(line.left(colon).toHtmlEscaped(), line.mid(colon).toHtmlEscaped());
    }
    return out.join(QStringLiteral("<br>"));
}

core::SpeakTopic SpeakSession::topic() const
{
    core::SpeakTopic t;
    t.language = m_language;
    if (m_around) {
        const Around a = m_around();
        t.bookTitle = a.title;
        t.bookAuthor = a.author;
    }
    for (const core::WordEntry& w : words()) {
        if (t.words.size() == kTopicWords) break;
        if (!w.passage) t.words << w.headword();
    }
    return t;
}

void SpeakSession::beginTalk()
{
    m_problem.clear();
    m_recorder->stopPlaying();
    emit hushRequested();
    m_talking = true;
    m_opening = true;
    m_mineAt = m_theirsAt = -1;
    emit changed();
    m_sound->start();   // connectTalk() or endTalk() follows: at once, or when the system's question is answered
}

void SpeakSession::connectTalk()
{
    if (!m_talking) return m_sound->stop();
    core::LiveTalk::Start s;
    s.key = m_key;
    s.language = m_language;
    s.system = core::SpeakCoach::talkSystemPrompt(topic(), m_turns, core::languages::readerLanguage());
    s.begin = m_turns.isEmpty() ? QStringLiteral("(The learner is on the line now. Say hello in one short sentence, and get the two of you talking.)")
                                : QStringLiteral("(The learner is back on the line. Go on from where you two were, in one short sentence.)");
    m_live->start(s);
    m_silent.start();
    if (m_away) m_grace.start();   // it went to the back while the system asked about the microphone
    emit changed();
}

void SpeakSession::endTalk(const QString& problem)
{
    if (m_talking) {
        m_talking = false;
        m_silent.stop();
        m_grace.stop();
        closeTurns(m_sound->isTalking());
        m_live->stop();
        m_sound->stop();
        if (problem.isEmpty()) emit changed();
    }
    if (!problem.isEmpty()) setProblem(problem);
}

namespace {
// A piece can end with the space before the next one; only the very first begins without one.
void append(QString& text, const QString& piece)
{
    qsizetype from = 0;
    while (text.isEmpty() && from < piece.size() && piece.at(from).isSpace()) ++from;
    text += piece.sliced(from);
}
}  // namespace

void SpeakSession::addHeard(const QString& piece)
{
    m_silent.start();
    if (m_mineAt < 0) {
        // What was said can be written down after the answer to it has begun: before the answer then.
        // (Not at the very beginning, when the other side says hello by itself.)
        m_mineAt = m_theirsAt >= 0 && !m_opening ? m_theirsAt : int(m_turns.size());
        m_turns.insert(m_mineAt, core::SpokenTurn{true, {}, {}, {}});
        if (m_theirsAt >= m_mineAt) ++m_theirsAt;
    }
    append(m_turns[m_mineAt].text, piece);
    placeTip(m_mineAt);
    emit changed();
}

void SpeakSession::placeTip(int mine)
{
    if (m_tip.isEmpty()) return;
    QString& note = m_turns[mine].note;
    note += (note.isEmpty() ? QString() : QStringLiteral("\n")) + std::exchange(m_tip, {});
}

void SpeakSession::addSaid(const QString& piece)
{
    m_silent.start();
    if (m_theirsAt < 0) {
        m_theirsAt = int(m_turns.size());
        m_turns << core::SpokenTurn{false, {}, {}, {}};
    }
    append(m_turns[m_theirsAt].text, piece);
    emit changed();
}

void SpeakSession::closeTurns(bool brokenOff)
{
    const int theirs = std::exchange(m_theirsAt, -1);
    if (m_mineAt >= 0) placeTip(m_mineAt);
    m_tip.clear();
    m_mineAt = -1;
    m_opening = false;
    if (theirs >= 0) {
        core::SpokenTurn& t = m_turns[theirs];
        t.text = t.text.trimmed();
        if (brokenOff && !t.text.isEmpty() && !QStringLiteral(".!?…").contains(t.text.back())) t.text += QChar(0x2026);
        if (t.meaning) {   // asked for while it was being said
            m_wanted << t.text;
            if (m_wanted.size() == 1) askMeanings();
        }
    }
    m_turns.removeIf([](const core::SpokenTurn& t) { return t.text.trimmed().isEmpty(); });
}

void SpeakSession::startOver()
{
    if (m_mode == Conversation) {
        quiet();
        endTalk();
        m_coach->cancel();
        m_wanted.clear();
    }
    m_problem.clear();
    m_turns.clear();
    emit changed();
}

void SpeakSession::hearTurn(int i)
{
    if (i < 0 || i >= m_turns.size() || m_turns[i].mine || m_recorder->isRecording() || m_talking) return;
    emit sayRequested(m_turns[i].text, m_language);
}

void SpeakSession::toggleMeaning(int i)
{
    if (i < 0 || i >= m_turns.size() || m_turns[i].mine) return;
    core::SpokenTurn& t = m_turns[i];
    t.meaning = !t.meaning;
    if (t.meaning && t.translation.isEmpty() && i != m_theirsAt && !m_wanted.contains(t.text)) {
        m_wanted << t.text;
        if (m_wanted.size() == 1) askMeanings();
    }
    emit changed();
}

void SpeakSession::askMeanings()
{
    if (m_wanted.isEmpty()) return;
    m_coach->translate(m_wanted.first(), m_language, [this](const QString& meaning, const QString& problem) {
        const QString text = m_wanted.takeFirst();
        for (core::SpokenTurn& t : m_turns) {
            if (t.mine || t.text != text) continue;
            t.translation = meaning;
            if (!problem.isEmpty()) t.meaning = false;   // another tap asks again
        }
        if (!problem.isEmpty()) setProblem(problem);
        else emit changed();
        askMeanings();
    });
}
