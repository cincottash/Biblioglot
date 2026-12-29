#include "LanguagePacks.h"

#include <QCoreApplication>
#include <QHash>
#include <QLocale>

namespace core::languages {

namespace {
QString g_reader = QStringLiteral("en");

QString tr(const char* text) { return QCoreApplication::translate("LanguagePacks", text); }
}  // namespace

qint64 LanguagePack::downloadSize() const
{
    qint64 n = 0;
    for (const PackPart& p : parts) n += p.source.size;
    return n;
}

QString LanguagePack::contents() const
{
    QStringList what;
    const QString name = displayName(language);
    bool translator = false;
    for (const PackPart& p : parts) {
        if (p.kind == PackPart::Dictionary)
            what << QCoreApplication::translate("LanguagePacks", "%1 → %2 dictionary").arg(name, displayName(reader));
        else if (p.kind == PackPart::Definitions)
            what << QCoreApplication::translate("LanguagePacks", "%1 definitions").arg(name);
        else if (!translator) {
            translator = true;   // the program and its model: one item
            what << tr("the offline translator");
        }
    }
    if (what.size() <= 1) return what.join(QString());
    const QString last = what.takeLast();
    return what.join(QStringLiteral(", ")) + tr(" and ") + last;
}

QStringList readerLanguages() { return {QStringLiteral("en"), QStringLiteral("es")}; }

QList<LanguagePack> packsFor(const QString& reader)
{
    QList<LanguagePack> out;
    const DictionaryDownload::Source translator = DictionaryDownload::offlineTranslator();
    // Complete only with the translator: where no translator is built (another processor), a language read in another
    // language isn't offered as a pack (its dictionaries stay downloadable one by one in Settings > Translation).
    if (reader == QLatin1String("en")) {
        if (translator.size > 0) {
            LanguagePack es;
            es.language = QStringLiteral("es");
            es.reader = reader;
            es.parts << PackPart{PackPart::Dictionary, QStringLiteral("es"), DictionaryDownload::spanishEnglish()};
            es.parts << PackPart{PackPart::Definitions, QStringLiteral("es-es"), DictionaryDownload::spanishDefinitions()};
            es.parts << PackPart{PackPart::Translator, QStringLiteral("translator"), translator};   // with its Spanish -> English model
            out << es;
        }
        LanguagePack en;   // English books for an English reader: definitions only (nothing to translate)
        en.language = QStringLiteral("en");
        en.reader = reader;
        en.parts << PackPart{PackPart::Definitions, QStringLiteral("en"), DictionaryDownload::englishDefinitions()};
        out << en;
    } else if (reader == QLatin1String("es")) {
        const DictionaryDownload::Source model = DictionaryDownload::translatorModel(QStringLiteral("en-es"));
        if (translator.size > 0 && model.size > 0) {
            LanguagePack en;
            en.language = QStringLiteral("en");
            en.reader = reader;
            en.parts << PackPart{PackPart::Dictionary, QStringLiteral("en-es"), DictionaryDownload::englishSpanish()};
            en.parts << PackPart{PackPart::Definitions, QStringLiteral("en"), DictionaryDownload::englishDefinitions()};
            en.parts << PackPart{PackPart::Translator, QStringLiteral("translator"), translator};
            en.parts << PackPart{PackPart::TranslatorModel, QStringLiteral("model-en-es"), model};
            out << en;
        }
        LanguagePack es;   // Spanish books for a Spanish reader: definitions only
        es.language = QStringLiteral("es");
        es.reader = reader;
        es.parts << PackPart{PackPart::Definitions, QStringLiteral("es-es"), DictionaryDownload::spanishDefinitions()};
        out << es;
    }
    return out;
}

std::optional<LanguagePack> packFor(const QString& reader, const QString& language)
{
    for (const LanguagePack& p : packsFor(reader))
        if (p.language == language) return p;
    return std::nullopt;
}

QString englishName(const QString& code)
{
    const QLocale l(code);
    return l.language() == QLocale::C ? code : QLocale::languageToString(l.language());
}

QString displayName(const QString& code)
{
    // The languages Biblioglot reads, by name in the interface's language (Spanish writes them in lower case).
    static const QHash<QString, const char*> names = {
        {QStringLiteral("en"), QT_TRANSLATE_NOOP("LanguagePacks", "English")}, {QStringLiteral("es"), QT_TRANSLATE_NOOP("LanguagePacks", "Spanish")},
        {QStringLiteral("fr"), QT_TRANSLATE_NOOP("LanguagePacks", "French")},  {QStringLiteral("de"), QT_TRANSLATE_NOOP("LanguagePacks", "German")},
        {QStringLiteral("it"), QT_TRANSLATE_NOOP("LanguagePacks", "Italian")}, {QStringLiteral("pt"), QT_TRANSLATE_NOOP("LanguagePacks", "Portuguese")},
        // Those of Project Gutenberg's other books, some of which Qt has no name for.
        {QStringLiteral("af"), QT_TRANSLATE_NOOP("LanguagePacks", "Afrikaans")}, {QStringLiteral("ar"), QT_TRANSLATE_NOOP("LanguagePacks", "Arabic")},
        {QStringLiteral("arp"), QT_TRANSLATE_NOOP("LanguagePacks", "Arapaho")}, {QStringLiteral("bg"), QT_TRANSLATE_NOOP("LanguagePacks", "Bulgarian")},
        {QStringLiteral("bo"), QT_TRANSLATE_NOOP("LanguagePacks", "Tibetan")}, {QStringLiteral("br"), QT_TRANSLATE_NOOP("LanguagePacks", "Breton")},
        {QStringLiteral("ca"), QT_TRANSLATE_NOOP("LanguagePacks", "Catalan")}, {QStringLiteral("ceb"), QT_TRANSLATE_NOOP("LanguagePacks", "Cebuano")},
        {QStringLiteral("cs"), QT_TRANSLATE_NOOP("LanguagePacks", "Czech")}, {QStringLiteral("cy"), QT_TRANSLATE_NOOP("LanguagePacks", "Welsh")},
        {QStringLiteral("da"), QT_TRANSLATE_NOOP("LanguagePacks", "Danish")}, {QStringLiteral("el"), QT_TRANSLATE_NOOP("LanguagePacks", "Greek")},
        {QStringLiteral("enm"), QT_TRANSLATE_NOOP("LanguagePacks", "Middle English")}, {QStringLiteral("eo"), QT_TRANSLATE_NOOP("LanguagePacks", "Esperanto")},
        {QStringLiteral("et"), QT_TRANSLATE_NOOP("LanguagePacks", "Estonian")}, {QStringLiteral("fa"), QT_TRANSLATE_NOOP("LanguagePacks", "Persian")},
        {QStringLiteral("fi"), QT_TRANSLATE_NOOP("LanguagePacks", "Finnish")}, {QStringLiteral("fur"), QT_TRANSLATE_NOOP("LanguagePacks", "Friulian")},
        {QStringLiteral("fy"), QT_TRANSLATE_NOOP("LanguagePacks", "Frisian")}, {QStringLiteral("ga"), QT_TRANSLATE_NOOP("LanguagePacks", "Irish")},
        {QStringLiteral("gl"), QT_TRANSLATE_NOOP("LanguagePacks", "Galician")}, {QStringLiteral("gla"), QT_TRANSLATE_NOOP("LanguagePacks", "Scottish Gaelic")},
        {QStringLiteral("he"), QT_TRANSLATE_NOOP("LanguagePacks", "Hebrew")}, {QStringLiteral("hu"), QT_TRANSLATE_NOOP("LanguagePacks", "Hungarian")},
        {QStringLiteral("ia"), QT_TRANSLATE_NOOP("LanguagePacks", "Interlingua")}, {QStringLiteral("ilo"), QT_TRANSLATE_NOOP("LanguagePacks", "Ilocano")},
        {QStringLiteral("is"), QT_TRANSLATE_NOOP("LanguagePacks", "Icelandic")}, {QStringLiteral("iu"), QT_TRANSLATE_NOOP("LanguagePacks", "Inuktitut")},
        {QStringLiteral("ja"), QT_TRANSLATE_NOOP("LanguagePacks", "Japanese")}, {QStringLiteral("ko"), QT_TRANSLATE_NOOP("LanguagePacks", "Korean")},
        {QStringLiteral("la"), QT_TRANSLATE_NOOP("LanguagePacks", "Latin")}, {QStringLiteral("mi"), QT_TRANSLATE_NOOP("LanguagePacks", "Maori")},
        {QStringLiteral("myn"), QT_TRANSLATE_NOOP("LanguagePacks", "Mayan")}, {QStringLiteral("nah"), QT_TRANSLATE_NOOP("LanguagePacks", "Nahuatl")},
        {QStringLiteral("nap"), QT_TRANSLATE_NOOP("LanguagePacks", "Neapolitan")}, {QStringLiteral("nl"), QT_TRANSLATE_NOOP("LanguagePacks", "Dutch")},
        {QStringLiteral("no"), QT_TRANSLATE_NOOP("LanguagePacks", "Norwegian")}, {QStringLiteral("oc"), QT_TRANSLATE_NOOP("LanguagePacks", "Occitan")},
        {QStringLiteral("oji"), QT_TRANSLATE_NOOP("LanguagePacks", "Ojibwe")}, {QStringLiteral("pl"), QT_TRANSLATE_NOOP("LanguagePacks", "Polish")},
        {QStringLiteral("rmq"), QT_TRANSLATE_NOOP("LanguagePacks", "Caló")}, {QStringLiteral("ro"), QT_TRANSLATE_NOOP("LanguagePacks", "Romanian")},
        {QStringLiteral("ru"), QT_TRANSLATE_NOOP("LanguagePacks", "Russian")}, {QStringLiteral("sa"), QT_TRANSLATE_NOOP("LanguagePacks", "Sanskrit")},
        {QStringLiteral("sco"), QT_TRANSLATE_NOOP("LanguagePacks", "Scots")}, {QStringLiteral("sl"), QT_TRANSLATE_NOOP("LanguagePacks", "Slovenian")},
        {QStringLiteral("sr"), QT_TRANSLATE_NOOP("LanguagePacks", "Serbian")}, {QStringLiteral("sv"), QT_TRANSLATE_NOOP("LanguagePacks", "Swedish")},
        {QStringLiteral("te"), QT_TRANSLATE_NOOP("LanguagePacks", "Telugu")}, {QStringLiteral("tl"), QT_TRANSLATE_NOOP("LanguagePacks", "Tagalog")},
        {QStringLiteral("tr"), QT_TRANSLATE_NOOP("LanguagePacks", "Turkish")}, {QStringLiteral("uk"), QT_TRANSLATE_NOOP("LanguagePacks", "Ukrainian")},
        {QStringLiteral("zh"), QT_TRANSLATE_NOOP("LanguagePacks", "Chinese")}};
    const QString base = code.section(QLatin1Char('-'), 0, 0).toLower();
    if (const auto it = names.constFind(base); it != names.constEnd()) return tr(it.value());
    return englishName(base);
}

QString displayTitle(const QString& code)
{
    QString n = displayName(code);
    if (!n.isEmpty()) n[0] = n[0].toUpper();
    return n;
}

QString nativeName(const QString& code)
{
    // The languages Biblioglot has hyphenation for, by name (Qt says "American English" for en).
    static const QHash<QString, QString> known = {{QStringLiteral("en"), QStringLiteral("English")}, {QStringLiteral("es"), QStringLiteral("Español")},
                                                  {QStringLiteral("fr"), QStringLiteral("Français")}, {QStringLiteral("de"), QStringLiteral("Deutsch")},
                                                  {QStringLiteral("it"), QStringLiteral("Italiano")}, {QStringLiteral("pt"), QStringLiteral("Português")}};
    if (known.contains(code)) return known.value(code);
    const QLocale l(code);
    QString n = l.nativeLanguageName();
    if (n.isEmpty()) return englishName(code);
    // "español de España", "English (United States)": the language alone, with a capital ("Español").
    if (n.contains(QLatin1Char('('))) n = n.left(n.indexOf(QLatin1Char('('))).trimmed();
    const QString territory = l.nativeTerritoryName();
    if (!territory.isEmpty() && n.endsWith(territory, Qt::CaseInsensitive)) {
        n.chop(territory.size());
        n = n.trimmed();
        for (const char* joiner : {" de", " do", " da", " di", " du", " von", " of"})
            if (n.endsWith(QLatin1String(joiner))) n.chop(int(qstrlen(joiner)));
    }
    n = n.trimmed();
    if (!n.isEmpty()) n[0] = n[0].toUpper();
    return n;
}

QString readerLanguage() { return g_reader; }

void setReaderLanguage(const QString& code)
{
    g_reader = readerLanguages().contains(code) ? code : QStringLiteral("en");
}

QString suggestedReaderLanguage()
{
    const QString own = QLocale::system().name().section(QLatin1Char('_'), 0, 0);
    return readerLanguages().contains(own) ? own : QStringLiteral("en");
}

}  // namespace core::languages
