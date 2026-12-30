#include "Dialect.h"

#include "core/format/Book.h"
#include "core/format/Convert.h"
#include "core/html/Dom.h"
#include "core/html/HtmlParser.h"

#include <QCoreApplication>

#include <algorithm>
#include <iterator>

namespace core {

namespace {

QString tr(const char* text) { return QCoreApplication::translate("Dialect", text); }

enum Kind { None, ToSeveral, Ustedes, Voseo, Old };

struct Told {
    const char16_t* word;
    Kind kind;
};

// In the order of their letters, for the search below.
constexpr Told kWords[] = {
    {u"andá", Voseo},     {u"creés", Voseo},      {u"decí", Voseo},      {u"dió", Old},      {u"fuí", Old},
    {u"fué", Old},        {u"hacés", Voseo},      {u"os", ToSeveral},    {u"pensás", Voseo}, {u"podés", Voseo},
    {u"querés", Voseo},   {u"sabés", Voseo},      {u"sois", ToSeveral},  {u"tenés", Voseo},  {u"ustedes", Ustedes},
    {u"vení", Voseo},     {u"vió", Old},          {u"vosotras", ToSeveral}, {u"vosotros", ToSeveral},
};

Kind kindOf(QStringView word)
{
    static const QList<Told> sorted = [] {
        QList<Told> all(std::begin(kWords), std::end(kWords));
        std::sort(all.begin(), all.end(), [](const Told& a, const Told& b) { return QStringView(a.word) < QStringView(b.word); });
        return all;
    }();
    const auto at = std::lower_bound(sorted.begin(), sorted.end(), word, [](const Told& t, QStringView w) { return QStringView(t.word) < w; });
    if (at != sorted.end() && QStringView(at->word) == word) return at->kind;
    // The verbs: habláis, tenéis, hicisteis, estabais, teníais.
    if (word.size() < 5 || !word.endsWith(u"is")) return None;
    if (word.endsWith(u"áis") || word.endsWith(u"steis") || word.endsWith(u"abais") || word.endsWith(u"íais")) return ToSeveral;
    // Not the numbers (dieciséis, veintiséis).
    if (word.endsWith(u"éis") && word != u"dieciséis" && word != u"veintiséis") return ToSeveral;
    return None;
}

}  // namespace

QString Dialect::regionName() const
{
    switch (region) {
    case Spain: return tr("Spain");
    case LatinAmerica: return tr("Latin America");
    case Unknown: break;
    }
    return {};
}

QString Dialect::reason() const
{
    if (region == Unknown || words.isEmpty()) return {};
    QStringList quoted;
    for (const QString& w : words) quoted << tr("“%1”").arg(w);
    const QString list = quoted.join(QStringLiteral(", "));
    if (region == LatinAmerica && vosotros == 0) return tr("From its words: %1, never “vosotros”").arg(list);
    if (region == LatinAmerica) return tr("From its words: %1, hardly ever “vosotros”").arg(list);
    return tr("From its words: %1").arg(list);
}

QString Dialect::named(const QString& language) const
{
    return region == Unknown || language.isEmpty() ? language : QStringLiteral("%1 (%2)").arg(language, regionName());
}

void DialectWords::add(const QString& text)
{
    // An accent can be written as a letter of its own after the vowel's.
    const QString t = text.normalized(QString::NormalizationForm_C).toLower();
    const QChar* s = t.constData();
    const qsizetype n = t.size();
    for (qsizetype i = 0; i < n;) {
        if (!s[i].isLetter()) {
            ++i;
            continue;
        }
        const qsizetype from = i;
        while (i < n && s[i].isLetter()) ++i;
        const QStringView word(s + from, i - from);
        const Kind kind = word.size() < 2 ? None : kindOf(word);
        if (kind == None) continue;
        ++m_count[word.toString()];
        if (kind == ToSeveral) ++m_toSeveral;
        else if (kind == Voseo) ++m_voseo;
        else if (kind == Old) ++m_old;
    }
}

Dialect DialectWords::result() const
{
    Dialect d;
    if (m_old >= 5) return d;
    const int ustedes = count(QStringLiteral("ustedes"));
    d.vosotros = count(QStringLiteral("vosotros")) + count(QStringLiteral("vosotras"));
    // The most frequent words of a kind first; as often as each other, by their letters.
    auto most = [this](Kind kind, int upTo) {
        QList<std::pair<int, QString>> all;
        for (auto it = m_count.cbegin(); it != m_count.cend(); ++it)
            if (kindOf(it.key()) == kind) all << std::pair(-it.value(), it.key());
        std::sort(all.begin(), all.end());
        QStringList out;
        for (const auto& w : all.mid(0, upTo)) out << w.second;
        return out;
    };
    if (m_voseo >= 8 && m_voseo > m_toSeveral) {
        d.region = Dialect::LatinAmerica;
        d.words = most(Voseo, 3);
    } else if (m_toSeveral >= 12 && m_toSeveral >= ustedes) {
        d.region = Dialect::Spain;
        // "vosotros" says it best, then a verb, then "os".
        if (count(QStringLiteral("vosotros"))) d.words << QStringLiteral("vosotros");
        for (const QString& w : most(ToSeveral, 5)) {
            if (d.words.size() == 2) break;
            if (w != QLatin1String("os") && w != QLatin1String("sois") && !w.startsWith(QLatin1String("vosotr"))) d.words << w;
        }
        if (count(QStringLiteral("os"))) d.words << QStringLiteral("os");
    } else if (ustedes >= 15 && m_toSeveral * 100 <= ustedes * 30) {
        // (A king or a priest may say "vosotros" there too. In Spain people who hardly know each other say "ustedes":
        // novels full of them have 36 of Spain's forms to 100 "ustedes" at the least.)
        d.region = Dialect::LatinAmerica;
        d.words << QStringLiteral("ustedes");
    }
    return d;
}

Dialect dialectOf(const Book& book, const QString& language, const std::atomic<bool>* stop)
{
    const QString code = language.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0);
    if (code.compare(QLatin1String("es"), Qt::CaseInsensitive) != 0 || book.metadata.pictures) return {};
    if (book.metadata.identifier.contains(QLatin1String("gutenberg.org"), Qt::CaseInsensitive)
        || book.metadata.publisher.contains(QLatin1String("Project Gutenberg"), Qt::CaseInsensitive))
        return {};
    DialectWords words;
    for (const SpineItem& chapter : book.spine) {
        if (stop && *stop) return {};
        bool ok = false;
        QString html = convert::decodeText(book.resource(chapter.path, &ok));
        if (!ok) continue;
        html.replace(QLatin1Char('<'), QLatin1String(" <"));   // the last word of a paragraph and the next one's first stay two
        words.add(dom::parseText(html)->root->textContent());
    }
    return words.result();
}

}  // namespace core
