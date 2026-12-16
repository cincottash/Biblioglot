#include "Session.h"

#include <QObject>
#include <QRegularExpression>

#include <algorithm>

namespace core::practice {

int wordIndexIn(const QString& sentence, const QString& word)
{
    if (word.isEmpty()) return -1;
    auto letter = [&](int i) { return i >= 0 && i < int(sentence.size()) && (sentence[i].isLetterOrNumber() || sentence[i].isMark()); };
    int first = -1;
    for (int at = int(sentence.indexOf(word, 0, Qt::CaseInsensitive)); at >= 0; at = int(sentence.indexOf(word, at + 1, Qt::CaseInsensitive))) {
        if (first < 0) first = at;
        if (!letter(at - 1) && !letter(at + int(word.size()))) return at;   // a whole word
    }
    return first;
}

QString withBold(const QString& sentence, const QString& word) { return withMark(sentence, word, {}); }

QString withMark(const QString& sentence, const QString& word, const SentenceMark& mark)
{
    const int at = wordIndexIn(sentence, word);
    if (at < 0) return sentence.toHtmlEscaped();
    QString open = QStringLiteral("<b>"), close = QStringLiteral("</b>");
    if (mark.text.isValid()) {
        open = QStringLiteral("<span style=\"font-weight:700; color:%1;%2\">")
                   .arg(mark.text.name(), mark.background.isValid() ? QStringLiteral(" background-color:%1;").arg(mark.background.name()) : QString());
        close = QStringLiteral("</span>");
    }
    return sentence.left(at).toHtmlEscaped() + open + sentence.mid(at, word.size()).toHtmlEscaped() + close +
           sentence.mid(at + int(word.size())).toHtmlEscaped();
}

QString withGap(const QString& sentence, const QString& word)
{
    const int at = wordIndexIn(sentence, word);
    if (at < 0) return sentence;
    return sentence.left(at) + QStringLiteral("_____") + sentence.mid(at + int(word.size()));
}

QStringList otherMeanings(const WordEntry& w)
{
    // Its other meanings, each once, without one the meaning shown already has ("to feel" beside "to feel, to touch").
    QStringList shown;
    for (const QString& part : w.translation.split(QRegularExpression(QStringLiteral("[,;/]")), Qt::SkipEmptyParts)) shown << part.simplified().toCaseFolded();
    QStringList out, seen;
    for (const QString& a : w.alternatives) {
        const QString k = a.simplified().toCaseFolded();
        if (k.isEmpty() || seen.contains(k) || k == w.translation.simplified().toCaseFolded() || shown.contains(k)) continue;
        seen << k;
        out << a.simplified();
    }
    return out;
}

CardFace cardFace(const WordEntry& w, const QString& d, bool sentenceFrontOption, bool typedOption, const QColor& muted,
                  const SentenceMark& mark)
{
    auto withBold = [&mark](const QString& sentence, const QString& word) { return withMark(sentence, word, mark); };
    CardFace f;
    const bool sentenceFront = sentenceFrontOption && !w.sentence.isEmpty() && !w.passage;
    // Front
    if (d == QLatin1String("recall")) {
        f.front = w.translation;
        f.frontDetail = w.partOfSpeech;
        if (sentenceFront && !w.sentenceTranslation.isEmpty()) f.frontSentenceHtml = w.sentenceTranslation.toHtmlEscaped();
    } else if (d == QLatin1String("definition")) {
        f.front = w.definition;
        f.frontDetail = w.partOfSpeech;
    } else if (d == QLatin1String("cloze")) {
        f.front = withGap(w.sentence, w.text);
        f.frontDetail = QObject::tr("Meaning: %1").arg(w.translation);
    } else {
        f.front = w.text;
        QStringList parts;
        if (!w.lemma.isEmpty() && w.lemma.compare(w.text, Qt::CaseInsensitive) != 0) parts << QObject::tr("from %1").arg(w.lemma);
        if (!w.partOfSpeech.isEmpty()) parts << w.partOfSpeech;
        f.frontDetail = parts.join(QStringLiteral(" · "));
        if (sentenceFront) f.frontSentenceHtml = withBold(w.sentence, w.text);
    }
    f.frontIsLong = d == QLatin1String("cloze") || f.front.size() > 60;
    // Typing a long passage's translation isn't practice: those cards are always flipped. A word with no meaning
    // yet has nothing to check a typed answer against: flipped too.
    f.typed = typedOption && !w.passage && !w.translation.isEmpty();

    // Back
    if (d == QLatin1String("recognize") && w.translation.isEmpty()) {
        // A highlighted word that no dictionary knew.
        f.needsMeaning = true;
        f.back = QObject::tr("No meaning saved yet.");
        f.backDetail << QObject::tr("Look it up, or type a meaning in the Word List.");
    } else if (d == QLatin1String("recognize")) {
        // Every other meaning it has (the owner's request, 2026-12-10: "the card should show me alternate definitions I
        // have stored").
        f.back = w.translation;
        if (const QStringList others = otherMeanings(w); !others.isEmpty())
            f.backDetail << QObject::tr("Other Meanings: %1").arg(others.join(QStringLiteral(" · ")));
        if (!w.definition.isEmpty()) f.backDetail << w.definition;
    } else {
        f.back = d == QLatin1String("cloze") ? w.text : w.headword();
        if (!w.lemma.isEmpty() && w.lemma.compare(w.text, Qt::CaseInsensitive) != 0)
            f.backDetail << (d == QLatin1String("cloze") ? QObject::tr("from %1").arg(w.lemma) : QObject::tr("As read: %1").arg(w.text));
        if (!w.partOfSpeech.isEmpty()) f.backDetail << w.partOfSpeech;
        if (d != QLatin1String("recall")) f.backDetail << w.translation;
        else if (!w.definition.isEmpty()) f.backDetail << w.definition;
        // The word's other meanings too (it was asked by one of them).
        if (d == QLatin1String("recall"))
            if (const QStringList others = otherMeanings(w); !others.isEmpty())
                f.backDetail << QObject::tr("Other Meanings: %1").arg(others.join(QStringLiteral(" · ")));
    }
    if (!w.sentence.isEmpty() && !w.passage) {
        // What the front already showed isn't repeated.
        const bool frontHasSpanish = !f.frontSentenceHtml.isEmpty() && d == QLatin1String("recognize");
        const bool frontHasEnglish = !f.frontSentenceHtml.isEmpty() && d == QLatin1String("recall");
        if (!frontHasSpanish && d != QLatin1String("cloze")) f.backSentenceHtml = withBold(w.sentence, w.text);
        if (d == QLatin1String("cloze")) f.backSentenceHtml = withBold(w.sentence, w.text);
        if (!w.sentenceTranslation.isEmpty() && !frontHasEnglish)
            f.backSentenceHtml += (f.backSentenceHtml.isEmpty() ? QString() : QStringLiteral("<br>")) +
                                  QStringLiteral("<span style='color:%1'>%2</span>").arg(muted.name(), w.sentenceTranslation.toHtmlEscaped());
    }
    f.source = w.bookTitle;
    if (!w.pageLabel.isEmpty()) f.source += (f.source.isEmpty() ? QString() : QStringLiteral(" · ")) + QObject::tr("p. %1").arg(w.pageLabel);
    return f;
}

QStringList acceptedAnswers(const WordEntry& w, const QString& d)
{
    if (d == QLatin1String("recognize")) return QStringList{w.translation} + w.alternatives;
    if (d == QLatin1String("cloze")) return {w.text, w.lemma};
    return {w.headword(), w.text};
}

QString answerLanguage(const WordEntry& w, const QString& d) { return d == QLatin1String("recognize") ? QStringLiteral("en") : w.language; }

PracticeCard answerCard(WordLog& log, const Scheduler& scheduler, QList<PracticeCard>& queue, const PracticeCard& card, Rating r,
                        const QDateTime& now)
{
    PracticeCard after = card;
    after.memory = scheduler.review(card.memory, r, now);
    log.saveReview(card, after, r, now);
    // A card forgotten again and again (8 times) is set aside: it needs a better meaning or a note, not more drill.
    const bool leech = r == Rating::Again && after.memory.lapses >= 8;
    if (leech) {
        log.setSuspended(after.id, true);
        after.suspended = true;
    }
    // Back within the next 20 minutes (Again, learning steps): later in this session.
    if (!leech && after.memory.due <= now.addSecs(20 * 60)) {
        int at = int(queue.size());
        // Not straight away: at least a few cards later when there are some.
        if (queue.size() > 3) at = std::min(int(queue.size()), 3 + int(queue.size()) / 3);
        queue.insert(at, after);
    }
    return after;
}

bool Session::start(const WordLog::Filter& filter, const QString& order, const QDateTime& now)
{
    clear();
    if (!m_log) return false;
    m_queue = m_log->allCards(filter, order, now);
    return next();
}

bool Session::next()
{
    m_card = {};
    m_word = {};
    while (!m_queue.isEmpty()) {
        m_card = m_queue.takeFirst();
        m_word = m_log->word(m_card.wordId);
        if (m_word.id != 0) return true;   // else deleted meanwhile
    }
    m_card = {};
    return false;
}

void Session::rate(Rating rating, const QDateTime& now)
{
    if (!m_log || m_card.id == 0) return;
    answerCard(*m_log, m_scheduler, m_queue, m_card, rating, now);
    ++m_done;
    ++m_ratings[int(rating)];
    next();
}

bool Session::forward()
{
    if (!m_log || m_card.id == 0) return false;
    // The next card whose word still exists; none: this one stays.
    while (!m_queue.isEmpty()) {
        const PracticeCard c = m_queue.takeFirst();
        const WordEntry w = m_log->word(c.wordId);
        if (w.id == 0) continue;
        m_seen.append(m_card);
        m_card = c;
        m_word = w;
        return true;
    }
    return false;
}

bool Session::back()
{
    if (!m_log || m_card.id == 0) return false;
    while (!m_seen.isEmpty()) {
        const PracticeCard c = m_seen.takeLast();
        const WordEntry w = m_log->word(c.wordId);
        if (w.id == 0) continue;
        m_queue.prepend(m_card);
        m_card = c;
        m_word = w;
        return true;
    }
    return false;
}

void Session::reloadWord()
{
    if (m_log && m_word.id) m_word = m_log->word(m_word.id);
}

void Session::clear()
{
    m_queue.clear();
    m_seen.clear();
    m_card = {};
    m_word = {};
    m_done = 0;
    std::fill(std::begin(m_ratings), std::end(m_ratings), 0);
}

}  // namespace core::practice
