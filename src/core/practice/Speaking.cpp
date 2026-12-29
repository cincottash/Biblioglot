#include "Speaking.h"

#include "core/services/WordLog.h"
#include "core/translate/AiProviders.h"
#include "core/translate/LanguagePacks.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace core {

namespace {

constexpr int kMinWords = 3, kMaxWords = 16;

// Quotation marks and dashes around a sentence aren't said.
QString trimmedSentence(const QString& s)
{
    static const QRegularExpression ends(QStringLiteral("^[\\s\"«»“”‘’'—–\\-(\\[]+|[\\s\"«»“”‘’'—–\\-(\\[]+$"));
    QString t = s.simplified();
    t.remove(ends);
    return t;
}

// The part of a long sentence around the word at `at`: whole clauses, joined to the ones beside them while they are too
// short to be worth saying.
QString partAround(const QString& sentence, int at)
{
    static const QRegularExpression cut(QStringLiteral("[,;:.!?…—–()«»“”]+\\s*"));
    QList<QPair<int, int>> parts;   // start, end (its mark left out)
    int from = 0;
    for (auto it = cut.globalMatch(sentence); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > from) parts.append({from, int(m.capturedStart())});
        from = int(m.capturedEnd());
    }
    if (from < sentence.size()) parts.append({from, int(sentence.size())});
    int k = -1;
    for (int i = 0; i < parts.size() && k < 0; ++i)
        if (at < parts[i].second) k = i;
    if (k < 0) return {};
    int first = k, last = k;
    auto count = [&](int a, int b) { return int(wordsOf(sentence.mid(parts[a].first, parts[b].second - parts[a].first)).size()); };
    while (count(first, last) < 5) {
        if (last + 1 < parts.size() && count(first, last + 1) <= kMaxWords) ++last;
        else if (first > 0 && count(first - 1, last) <= kMaxWords) --first;
        else break;
    }
    const int n = count(first, last);
    if (n < kMinWords || n > kMaxWords) return {};
    return trimmedSentence(sentence.mid(parts[first].first, parts[last].second - parts[first].first));
}

QString text(const QJsonObject& o, const char* key) { return o.value(QLatin1String(key)).toString().simplified(); }

QJsonObject object(const QJsonObject& props)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                       {QStringLiteral("properties"), props},
                       {QStringLiteral("required"), QJsonArray::fromStringList(props.keys())},
                       {QStringLiteral("additionalProperties"), false}};
}
QJsonObject type(const char* name) { return QJsonObject{{QStringLiteral("type"), QLatin1String(name)}}; }

QJsonObject textPart(const QString& s) { return QJsonObject{{QStringLiteral("text"), s}}; }
QJsonObject soundPart(const QByteArray& pcm)
{
    return QJsonObject{{QStringLiteral("inlineData"), QJsonObject{{QStringLiteral("mimeType"), QStringLiteral("audio/wav")},
                                                                  {QStringLiteral("data"), QString::fromLatin1(wavFile(pcm).toBase64())}}}};
}
QJsonObject message(const char* role, const QJsonArray& parts)
{
    return QJsonObject{{QStringLiteral("role"), QLatin1String(role)}, {QStringLiteral("parts"), parts}};
}

}  // namespace

// ---------------------------------------------------------------- the sentences

QList<SpokenWord> wordsOf(const QString& sentence)
{
    // Letters with their accents, and the apostrophes and hyphens inside a word ("don't", "ex-marido").
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}][\\p{L}\\p{M}\\p{N}]*(?:['’\\-][\\p{L}\\p{N}][\\p{L}\\p{M}\\p{N}]*)*"));
    QList<SpokenWord> out;
    for (auto it = word.globalMatch(sentence); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        SpokenWord w;
        w.start = int(m.capturedStart());
        w.length = int(m.capturedLength());
        out << w;
    }
    return out;
}

QList<SpeakSentence> speakSentences(const QList<WordEntry>& words, const QString& language, quint32 seed)
{
    QList<SpeakSentence> out;
    QSet<QString> seen;
    for (const WordEntry& w : words) {
        if (w.language != language) continue;
        // A passage kept is itself what is said.
        const QString whole = trimmedSentence(w.passage ? w.text : w.sentence);
        const int n = int(wordsOf(whole).size());
        if (n < kMinWords) continue;
        SpeakSentence s;
        s.wordId = w.id;
        s.word = w.passage ? QString() : w.headword();
        if (n <= kMaxWords) {
            s.text = whole;
            s.translation = w.passage ? w.translation : w.sentenceTranslation;
        } else {
            s.text = partAround(whole, qMax(0, int(whole.indexOf(w.text, 0, Qt::CaseInsensitive))));
        }
        const QString key = s.text.toLower();
        if (s.text.isEmpty() || seen.contains(key)) continue;
        seen.insert(key);
        out << s;
    }
    if (seed) {
        QRandomGenerator random(seed);
        std::shuffle(out.begin(), out.end(), random);
    }
    return out;
}

QList<SpeakSentence> starterSentences(const QString& language, const QString& readerLanguage)
{
    struct Pair {
        const char *es, *en;
    };
    static const Pair pairs[] = {
        {"Buenos días, ¿cómo está usted?", "Good morning, how are you?"},
        {"Me gusta leer antes de dormir.", "I like to read before I sleep."},
        {"El perro corre por la calle.", "The dog runs down the street."},
        {"Quiero un vaso de agua fría.", "I want a glass of cold water."},
        {"Mañana vamos a la playa con los niños.", "Tomorrow we are going to the beach with the children."},
        {"¿Dónde está la estación de tren?", "Where is the train station?"},
        {"Hoy hace mucho calor en el jardín.", "It is very hot in the garden today."},
        {"Mi hermana trabaja en una librería.", "My sister works in a bookshop."},
    };
    QList<SpeakSentence> out;
    for (const Pair& p : pairs) {
        const QString es = QString::fromUtf8(p.es), en = QString::fromUtf8(p.en);
        SpeakSentence s;
        s.text = language == QLatin1String("en") ? en : es;
        if (readerLanguage != language) s.translation = language == QLatin1String("en") ? es : en;
        out << s;
    }
    return out;
}

QString conversationOpening(const QString& language)
{
    return language == QLatin1String("en") ? QStringLiteral("Hi! What are you reading now?") : QString::fromUtf8("¡Hola! ¿Qué estás leyendo ahora?");
}

int SpokenCheck::clearWords() const
{
    return int(std::count_if(words.begin(), words.end(), [](const SpokenWord& w) { return w.clear; }));
}

// ---------------------------------------------------------------- what was heard, against the sentence

namespace {

bool isVowel(QChar c) { return QStringLiteral("aeiou").contains(c); }
QChar plain(QChar c)   // without its accent (ñ is a letter of its own)
{
    if (c == QChar(0xF1)) return c;
    const QString d = c.decomposition();
    return d.isEmpty() ? c : d.at(0);
}
QString letters(const QString& word)   // "Don't" and "dont" are one word
{
    QString out;
    for (const QChar c : word.normalized(QString::NormalizationForm_C).toLower())
        if (c.isLetterOrNumber()) out += c;
    return out;
}

// A word by its sounds: two that are said alike get the same letters. Spanish as said by most: b and v, s, z and soft c,
// ll and y are one sound each, h is none.
QString soundOf(const QString& word, const QString& language)
{
    const QString w = letters(word);
    QString out;
    if (language != QLatin1String("es")) {
        for (const QChar c : w) out += plain(c);
        return out;
    }
    auto at = [&](qsizetype i) { return i < w.size() ? plain(w[i]) : QChar(); };
    auto soft = [&](qsizetype i) { return at(i) == u'e' || at(i) == u'i'; };
    for (qsizetype i = 0; i < w.size(); ++i) {
        const QChar c = at(i), next = at(i + 1);
        if (c == u'c' && next == u'h') {
            out += u'C';
            ++i;
        } else if (c == u'l' && next == u'l') {
            out += u'y';
            ++i;
        } else if (c == u'r' && (next == u'r' || i == 0)) {   // at the start of a word it is the strong one
            out += u'R';
            if (next == u'r') ++i;
        } else if (c == u'q' && next == u'u') {
            out += u'k';
            ++i;
        } else if (c == u'g' && next == u'u' && w[i + 1] == u'u' && soft(i + 2)) {   // guerra; not pingüino
            out += u'g';
            ++i;
        } else if (c == u'g' && soft(i + 1)) {
            out += u'j';
        } else if (c == u'c') {
            out += soft(i + 1) ? u's' : u'k';
        } else if (c == u'z') {
            out += u's';
        } else if (c == u'v') {
            out += u'b';
        } else if (c == u'y' && i == w.size() - 1) {
            out += u'i';
        } else if (c != u'h') {
            out += c;
        }
    }
    return out;
}

// Where a Spanish word is stressed: the place of its vowel among the word's letters; -1 for a word of one syllable. By its
// accent mark, or by the rule when it has none.
int stressOf(const QString& word)
{
    const QString w = letters(word);
    int marked = -1;
    QList<int> syllables;   // each one's vowel
    for (int i = 0; i < w.size(); ++i) {
        const QChar c = plain(w[i]);
        if (!isVowel(c)) continue;
        // The u of que, qui, gue and gui isn't said.
        if (w[i] == u'u' && i > 0 && i + 1 < w.size() && (w[i - 1] == u'q' || w[i - 1] == u'g') && (plain(w[i + 1]) == u'e' || plain(w[i + 1]) == u'i')) continue;
        const bool accent = c != w[i] && w[i] != QChar(0xFC);
        const bool weak = (c == u'i' || c == u'u') && !accent;
        if (accent) marked = i;
        const bool joined = !syllables.isEmpty() && syllables.last() == i - 1;
        if (joined) {
            const QChar before = w[i - 1];
            const bool weakBefore = before == u'i' || before == u'u' || before == QChar(0xFC);
            if (weak && plain(before) == before) continue;   // aire: its vowel stays the a
            if (weakBefore) {                                // tiene: its vowel is the e
                syllables.last() = i;
                continue;
            }
            if (weak) continue;                              // también's é, then a weak one
        }
        syllables << i;
    }
    if (syllables.size() < 2) return -1;
    if (marked >= 0) return marked;
    const QChar last = w.back();
    return isVowel(last) || last == u'n' || last == u's' ? syllables[syllables.size() - 2] : syllables.last();
}

bool soundsLike(const QString& word, const QString& heard, const QString& language)
{
    if (soundOf(word, language) != soundOf(heard, language)) return false;
    if (language != QLatin1String("es") || letters(word).size() != letters(heard).size()) return true;
    // Another stress is another word (trabajo, trabajó), when it was written down with its accent: one left out by whoever
    // wrote it says nothing.
    const QString h = letters(heard);
    const bool written = std::any_of(h.begin(), h.end(), [](QChar c) { return isVowel(plain(c)) && plain(c) != c && c != QChar(0xFC); });
    const int a = stressOf(word), b = stressOf(heard);
    return !written || a < 0 || b < 0 || a == b;
}

// 0 (the same letters) to 1 (nothing in common).
double apart(const QString& a, const QString& b)
{
    if (a.isEmpty() || b.isEmpty()) return 1;
    QList<int> row(b.size() + 1);
    for (int j = 0; j < row.size(); ++j) row[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        int corner = row[0];
        row[0] = i;
        for (int j = 1; j <= b.size(); ++j) {
            const int up = row[j];
            row[j] = std::min({up + 1, row[j - 1] + 1, corner + (a[i - 1] == b[j - 1] ? 0 : 1)});
            corner = up;
        }
    }
    return double(row.last()) / double(std::max(a.size(), b.size()));
}

}  // namespace

SpokenCheck compareHeard(const QString& sentence, const QString& heard, const QString& language)
{
    SpokenCheck out;
    out.heard = heard.simplified();
    out.words = wordsOf(sentence);
    QStringList a, b;
    for (const SpokenWord& w : out.words) a << sentence.mid(w.start, w.length);
    for (const SpokenWord& w : wordsOf(out.heard)) b << out.heard.mid(w.start, w.length);
    out.speech = !b.isEmpty();
    const int n = int(a.size()), m = int(b.size());
    // The cheapest way to turn one into the other, word by word. Another word in a word's place costs less than one left out
    // and one too many; what was said besides costs little.
    constexpr double kLeftOut = 0.8, kBesides = 0.5;
    enum Step { None, Pair, LeftOut, Besides, TwoAsOne, OneAsTwo };
    struct Cell {
        double cost = 0;
        Step step = None;
    };
    QList<QList<Cell>> t(n + 1, QList<Cell>(m + 1));
    for (int i = 0; i <= n; ++i)
        for (int j = 0; j <= m; ++j) {
            if (i == 0 && j == 0) continue;
            Cell best{1e9, None};
            auto offer = [&](double cost, Step step) {
                if (cost < best.cost - 1e-9) best = {cost, step};
            };
            if (i && j) offer(t[i - 1][j - 1].cost + (soundsLike(a[i - 1], b[j - 1], language) ? 0 : 0.5 + 0.5 * apart(soundOf(a[i - 1], language), soundOf(b[j - 1], language))), Pair);
            if (i > 1 && j && soundsLike(a[i - 2] + a[i - 1], b[j - 1], language)) offer(t[i - 2][j - 1].cost, TwoAsOne);
            if (i && j > 1 && soundsLike(a[i - 1], b[j - 2] + b[j - 1], language)) offer(t[i - 1][j - 2].cost, OneAsTwo);
            if (i) offer(t[i - 1][j].cost + kLeftOut, LeftOut);
            if (j) offer(t[i][j - 1].cost + kBesides, Besides);
            t[i][j] = best;
        }
    for (int i = n, j = m; i > 0 || j > 0;) {
        switch (t[i][j].step) {
        case Pair:
            --i, --j;
            if (!soundsLike(a[i], b[j], language)) {
                out.words[i].clear = false;
                out.words[i].heard = b[j];
            }
            break;
        case TwoAsOne: i -= 2, --j; break;
        case OneAsTwo: --i, j -= 2; break;
        case LeftOut: out.words[--i].clear = false; break;
        default: --j; break;
        }
    }
    return out;
}

// ---------------------------------------------------------------- sound

QByteArray wavFile(const QByteArray& pcm, int rate)
{
    QByteArray out;
    out.reserve(pcm.size() + 44);
    auto u16 = [&](quint32 v) { out.append(char(v & 0xff)); out.append(char((v >> 8) & 0xff)); };
    auto u32 = [&](quint32 v) { u16(v & 0xffff); u16(v >> 16); };
    out += "RIFF";
    u32(quint32(36 + pcm.size()));
    out += "WAVEfmt ";
    u32(16);
    u16(1);               // PCM
    u16(1);               // one channel
    u32(quint32(rate));
    u32(quint32(rate) * 2);
    u16(2);
    u16(16);
    out += "data";
    u32(quint32(pcm.size()));
    out += pcm;
    return out;
}

double loudest(const QByteArray& pcm)
{
    int top = 0;
    for (qsizetype i = 0; i + 1 < pcm.size(); i += 2) {
        const auto v = qint16(quint16(quint8(pcm[i])) | quint16(quint8(pcm[i + 1])) << 8);
        top = std::max(top, std::abs(int(v)));
    }
    return top / 32768.0;
}

QByteArray louder(const QByteArray& pcm)
{
    // As if spoken right into it: the loudest moment at 0.8, up to 12 times louder.
    const double top = loudest(pcm);
    if (top <= 0 || top >= 0.5) return pcm;
    const double by = std::min(0.8 / top, 12.0);
    QByteArray out(pcm.size(), 0);
    for (qsizetype i = 0; i + 1 < pcm.size(); i += 2) {
        const auto v = qint16(quint16(quint8(pcm[i])) | quint16(quint8(pcm[i + 1])) << 8);
        const auto w = quint16(qint16(std::clamp(double(v) * by, -32768.0, 32767.0)));
        out[i] = char(w & 0xff);
        out[i + 1] = char(w >> 8);
    }
    return out;
}

// ---------------------------------------------------------------- the questions

SpeakCoach::SpeakCoach(QObject* parent) : QObject(parent), m_net(new QNetworkAccessManager(this))
{
    m_base = ai::localOverride("FREEREADER_GEMINI_URL");
    if (!m_base.isValid()) m_base = QUrl(QStringLiteral("https://generativelanguage.googleapis.com"));
}

QString SpeakCoach::listenPrompt(const QString& language, const QString& to)
{
    // Nothing of the sentence: what it is told to expect is what it hears.
    const QString spoken = languages::englishName(language), mine = languages::englishName(to);
    return QStringLiteral("Someone whose own language is %2 speaks %1 in this recording. Fill in this JSON:\n"
                          "- speech: false when nobody speaks in the recording (silence, noise), otherwise true.\n"
                          "- heard: every word that is said, in %1 spelling, the way it sounds. Don't correct anything: a wrong word stays the "
                          "wrong word, a word said wrongly is spelled the way it sounded, a word left out stays left out, and it may make no sense.")
        .arg(spoken, mine);
}

QString SpeakCoach::tipsPrompt(const SpokenCheck& check, const QString& sentence, const QString& language, const QString& to)
{
    const QString spoken = languages::englishName(language), mine = languages::englishName(to);
    QStringList words;
    for (int i = 0; i < check.words.size() && words.size() < kTips; ++i) {
        const SpokenWord& w = check.words[i];
        if (w.clear) continue;
        const QString word = sentence.mid(w.start, w.length);
        words << (w.heard.isEmpty() ? QStringLiteral("- n %1: «%2», not heard at all").arg(QString::number(i + 1), word)
                                    : QStringLiteral("- n %1: «%2», heard as «%3»").arg(QString::number(i + 1), word, w.heard));
    }
    QString p = QStringLiteral("A learner of %1, whose own language is %2, read this %1 sentence aloud: «%3»\n"
                               "Someone who didn't know the sentence wrote down what they heard: «%4»\n"
                               "These words were heard as something else:\n%5\n\n").arg(spoken, mine, sentence, check.heard, words.join(QLatin1Char('\n')));
    p += QStringLiteral("Fill in this JSON, with one entry in words for each of them:\n"
                        "- n: its number.\n"
                        "- same: true only when what was heard is said exactly like the word and just written in another way (a number in digits, "
                        "an abbreviation, two spellings of one sound); otherwise false.\n"
                        "- tip: one or two short sentences in %2, to the learner: which sound or stress to change and how to make it, comparing with a "
                        "sound of %2 when that helps, and the word in syllables with the stressed one in capitals; for a word that wasn't heard, how to "
                        "say it so that it is; \"\" when same is true.\n").arg(mine);
    return p;
}

void SpeakCoach::addTips(SpokenCheck& check, const QJsonObject& answer)
{
    for (const QJsonValue& v : answer.value(QLatin1String("words")).toArray()) {
        const QJsonObject o = v.toObject();
        const int n = o.value(QLatin1String("n")).toInt();
        // Only about the words that were heard as something else.
        if (n < 1 || n > check.words.size() || check.words[n - 1].clear) continue;
        SpokenWord& w = check.words[n - 1];
        if (o.value(QLatin1String("same")).toBool() && !w.heard.isEmpty()) {
            w.clear = true;
            w.heard.clear();
        } else {
            w.tip = text(o, "tip");
        }
    }
}

QString SpeakCoach::talkSystemPrompt(const SpeakTopic& topic, const QString& to)
{
    const QString spoken = languages::englishName(topic.language), mine = languages::englishName(to);
    QString p = QStringLiteral("You are a good friend of the learner's, a native speaker of %1, and the two of you are talking out loud. The learner's own language "
                               "is %2; they talk with you to get better at %1. Talk the way friends do: react to what they just said, have opinions and small "
                               "stories of your own, joke, remember what was said before, go where they want to go, and answer whatever they ask, about "
                               "anything. One to three sentences. A question only when you are curious, never one that could follow any answer. "
                               "Follow their level: simple words while they struggle, richer ones as they manage. "
                               "The recording can be noisy or cut off, and their accent strong: work out what they most likely mean from what you two are talking "
                               "about, and go on. Only when you really can't tell, say what you did understand and ask about the rest. "
                               "Asked something in %2, or stuck for a word, they get the %1 for it in your answer.").arg(spoken, mine);
    if (!topic.bookTitle.isEmpty()) {
        p += QStringLiteral(" The learner is reading «%1»%2.").arg(topic.bookTitle, topic.bookAuthor.isEmpty() ? QString() : QStringLiteral(" by ") + topic.bookAuthor);
        p += QStringLiteral(" Never tell how its story goes on.");
    }
    if (!topic.words.isEmpty())
        p += QStringLiteral(" Words the learner saved lately, to use when one fits: %1.").arg(topic.words.join(QStringLiteral(", ")));
    p += QStringLiteral(" Your words are read aloud by a computer voice: no emoji, no lists, no formatting. Answer only with the requested JSON object.");
    return p;
}

void SpeakCoach::check(const QString& sentence, const QString& language, const QByteArray& pcm, Checked done)
{
    const QString to = languages::readerLanguage();
    auto body = [](const char* system, const QJsonArray& parts) {
        return QJsonObject{{QStringLiteral("systemInstruction"), QJsonObject{{QStringLiteral("parts"), QJsonArray{textPart(QString::fromLatin1(system))}}}},
                           {QStringLiteral("contents"), QJsonArray{message("user", parts)}}};
    };
    const QJsonObject heard = object({{QStringLiteral("speech"), type("boolean")}, {QStringLiteral("heard"), type("string")}});
    const QString model = checkModel(), other = model.contains(QLatin1String("lite")) ? QStringLiteral("gemini-3.5-flash") : QStringLiteral("gemini-3.5-flash-lite");
    Question listen;
    listen.model = model;
    listen.other = other;
    listen.body = body("You write down recordings word for word. You write what is really said, never what would make more sense. "
                       "Answer only with the requested JSON object.",
                       {soundPart(louder(pcm)), textPart(listenPrompt(language, to))});
    listen.schema = heard;
    listen.done = [this, body, model, other, sentence, language, to, done](const QJsonObject& answer, const QString& problem) {
            if (!problem.isEmpty()) return done({}, problem);
            SpokenCheck c = compareHeard(sentence, text(answer, "heard"), language);
            c.speech = c.speech && answer.value(QLatin1String("speech")).toBool(true);
            if (!c.speech || c.clearWords() == c.words.size()) return done(c, {});
            const QJsonObject word = object({{QStringLiteral("n"), type("integer")}, {QStringLiteral("same"), type("boolean")}, {QStringLiteral("tip"), type("string")}});
            const QJsonObject tips = object({{QStringLiteral("words"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), word}}}});
            Question how;
            how.model = model;
            how.other = other;
            how.quiet = true;
            how.body = body("You are a pronunciation coach. Answer only with the requested JSON object.", {textPart(tipsPrompt(c, sentence, language, to))});
            how.schema = tips;
            how.done = [c, done](const QJsonObject& answer, const QString& problem) mutable {
                // Without tips (Gemini busy just now) the words are still marked, with what was heard.
                if (problem.isEmpty()) addTips(c, answer);
                done(c, {});
            };
            ask(how);
            // The words marked now, their tips when they come.
            c.tipsComing = true;
            done(c, {});
        };
    ask(listen);
}

void SpeakCoach::answer(const SpeakTopic& topic, const QList<SpokenTurn>& before, const QByteArray& pcm, Answered done)
{
    const QString to = languages::readerLanguage();
    const QString spoken = languages::englishName(topic.language), mine = languages::englishName(to);
    QJsonArray contents;
    // The conversation so far, in words (only the last recording is sent). Gemini's side comes after a question, so the
    // opening is asked for first.
    contents.append(message("user", {textPart(QStringLiteral("Start the conversation."))}));
    for (const SpokenTurn& t : before.mid(qMax(0, int(before.size()) - kTurnsKept)))
        contents.append(message(t.mine ? "user" : "model", {textPart(t.text)}));
    QString p = QStringLiteral("The learner's answer is in this recording. Fill in this JSON:\n"
                               "- speech: false when nobody speaks in it (silence, noise), otherwise true.\n"
                               "- heard: what the learner said, in the words they meant. Where a sound isn't clear, take the words that fit what you two are "
                               "talking about; keep their own mistakes of grammar, and words of %2 they mixed in.\n").arg(spoken, mine);
    p += QStringLiteral("- note: the one thing most worth fixing in how it was said (a sound, a stress; or a mistake of grammar when the "
                        "pronunciation was clear), as one short sentence in %1 that starts with the %2 word it is about and a colon; \"\" when "
                        "everything was clear and right. A foreign accent is fine.\n").arg(mine, spoken);
    p += QStringLiteral("- reply: what you say next, in %1.\n"
                        "- reply_translation: your reply in %2.\n").arg(spoken, mine);
    contents.append(message("user", {soundPart(louder(pcm)), textPart(p)}));
    const QJsonObject schema = object({{QStringLiteral("speech"), type("boolean")}, {QStringLiteral("heard"), type("string")},
                                       {QStringLiteral("note"), type("string")}, {QStringLiteral("reply"), type("string")},
                                       {QStringLiteral("reply_translation"), type("string")}});
    const QJsonObject body{{QStringLiteral("systemInstruction"), QJsonObject{{QStringLiteral("parts"), QJsonArray{textPart(talkSystemPrompt(topic, to))}}}},
                           {QStringLiteral("contents"), contents}};
    Question q;
    q.model = QString::fromLatin1(kTalkModel);
    q.other = QString::fromLatin1(kTalkOther);
    q.thinking = QStringLiteral("low");
    q.hedgeMs = kHedgeTalkMs;
    q.maxTokens = 2048;   // its thinking counts too
    q.body = body;
    q.schema = schema;
    q.done = [done](const QJsonObject& answer, const QString& problem) {
        if (!problem.isEmpty()) return done({}, {}, problem);
        SpokenTurn mine{true, text(answer, "heard"), text(answer, "note"), {}};
        SpokenTurn reply{false, text(answer, "reply"), {}, text(answer, "reply_translation")};
        if (!answer.value(QLatin1String("speech")).toBool(true) || mine.text.isEmpty())
            return done({}, {}, tr("Nothing was heard. Try again a little closer to the microphone."));
        if (reply.text.isEmpty()) return done({}, {}, tr("Gemini gave no usable answer. Try again."));
        done(mine, reply, {});
    };
    ask(q);
}

void SpeakCoach::cancel()
{
    ++m_question;   // its answer doesn't count any more
    m_asking = false;
    const QList<QPointer<QNetworkReply>> replies = std::exchange(m_replies, {});
    for (const QPointer<QNetworkReply>& r : replies)
        if (r && r->isRunning()) r->abort();
}

QString SpeakCoach::checkModel() const { return m_model.isEmpty() ? QString::fromLatin1(GeminiProvider::kDefaultModel) : m_model; }

void SpeakCoach::ask(Question question)
{
    cancel();
    auto q = std::make_shared<Question>(std::move(question));
    q->number = m_question;
    if (!hasKey()) {
        QTimer::singleShot(0, this, [this, q] {
            if (q->number == m_question) q->done({}, tr("Speak needs a Gemini key (Settings > Translation)."));
        });
        return;
    }
    m_asking = !q->quiet;
    send(q, q->model);
}

void SpeakCoach::send(const std::shared_ptr<Question>& q, const QString& model)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (q->running == 0 && now - m_lastUsed > kIdleMs) m_net->clearConnectionCache();
    m_lastUsed = now;
    QUrl url = m_base;
    url.setPath(QStringLiteral("/v1beta/models/%1:generateContent").arg(model));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("x-goog-api-key", m_key.toUtf8());
    req.setTransferTimeout(kTimeoutMs);
    QJsonObject gen{{QStringLiteral("responseMimeType"), QStringLiteral("application/json")}, {QStringLiteral("maxOutputTokens"), q->maxTokens}};
    if (!q->simple) {
        gen[QLatin1String("responseJsonSchema")] = q->schema;
        gen[QLatin1String("thinkingConfig")] = QJsonObject{{QStringLiteral("thinkingLevel"), q->thinking}};
    }
    QJsonObject whole = q->body;
    whole[QLatin1String("generationConfig")] = gen;
    // Every time after the first on a connection of its own: the one before may hang on a dead one.
    QNetworkAccessManager* net = q->tries ? new QNetworkAccessManager(this) : m_net;
    QNetworkReply* reply = net->post(req, QJsonDocument(whole).toJson(QJsonDocument::Compact));
    if (net != m_net) connect(reply, &QObject::destroyed, net, &QObject::deleteLater);
    ++q->tries;
    ++q->running;
    m_replies << reply;
    const QString next = model == q->model ? q->other : q->model;
    QTimer::singleShot(s_hedgeMs > 0 ? s_hedgeMs : q->hedgeMs, reply, [this, q, reply, next] {
        if (q->number == m_question && reply->isRunning() && q->running == 1 && q->tries < kMaxTries) send(q, next);
    });
    connect(reply, &QNetworkReply::finished, this, [this, q, reply, model, next] {
        reply->deleteLater();
        --q->running;
        if (q->number != m_question) return;   // canceled, answered, or another question asked meanwhile
        m_lastUsed = QDateTime::currentMSecsSinceEpoch();
        const QByteArray raw = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(raw).object();
        auto end = [&](const QJsonObject& answer, const QString& problem) {
            cancel();   // the same question still on its way
            q->done(answer, problem);
        };
        // Asked again when it may help: `to` (another model has its own room at Google), or the same one. The same question
        // on its way already: that one decides.
        auto again = [&](const QString& to, int most, const QString& problem) {
            if (q->running > 0) return;
            if (q->tries < most) return send(q, to);
            end({}, problem);
        };
        if (status == 200) {
            QString said;
            for (const QJsonValue& part : o.value(QLatin1String("candidates")).toArray().at(0).toObject().value(QLatin1String("content")).toObject().value(QLatin1String("parts")).toArray())
                if (!part.toObject().value(QLatin1String("thought")).toBool()) said += part.toObject().value(QLatin1String("text")).toString();
            const qsizetype a = said.indexOf(QLatin1Char('{')), b = said.lastIndexOf(QLatin1Char('}'));
            const QJsonObject answer = a >= 0 && b > a ? QJsonDocument::fromJson(said.mid(a, b - a + 1).toUtf8()).object() : QJsonObject();
            if (!answer.isEmpty()) return end(answer, {});
            return again(model, kMaxTries, tr("Gemini gave no usable answer. Try again."));
        }
        if (status == 0)
            return again(model, reply->error() == QNetworkReply::HostNotFoundError ? 0 : 2, tr("Gemini can't be reached. Speak needs the internet."));
        if (status == 429)
            return again(model, 0, raw.contains("PerDay") ? tr("Today's Gemini allowance is used up. It renews at midnight Pacific time.")
                                                          : tr("Too many questions to Gemini this minute. Try again in a moment."));
        if (status == 401 || status == 403 || raw.contains("API_KEY_INVALID")) return end({}, tr("Google didn't accept the Gemini key (Settings > Translation)."));
        if (status == 400 && !q->simple) {   // a model that doesn't take the answer's shape
            q->simple = true;
            return again(model, kMaxTries, tr("Gemini gave no usable answer. Try again."));
        }
        if (status >= 500 || status == 404)
            return again(next, kMaxTries, status >= 500 ? tr("Gemini is busy at the moment. Try again in a minute.") : tr("Gemini gave no usable answer. Try again."));
        end({}, tr("Gemini gave no usable answer. Try again."));
    });
}

}  // namespace core
