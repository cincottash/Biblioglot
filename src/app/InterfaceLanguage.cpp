#include "InterfaceLanguage.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>

#include <utility>

bool JsonTranslator::loadFile(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    return loadJson(f.readAll(), error);
}

bool JsonTranslator::loadJson(const QByteArray& json, QString* error)
{
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &e);
    if (e.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = e.error != QJsonParseError::NoError ? e.errorString() : QStringLiteral("not a JSON object");
        return false;
    }
    m_strings.clear();
    const QJsonObject o = doc.object();
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (it.key().startsWith(QLatin1Char('#'))) continue;   // "#language", "#notes": about the file
        if (it.value().isString() && !it.value().toString().isEmpty()) m_strings.insert(it.key(), it.value().toString());
        else if (it.value().isObject()) m_strings.insert(it.key(), it.value().toObject().toVariantMap());
    }
    return true;
}

QString JsonTranslator::translate(const char*, const char* sourceText, const char*, int n) const
{
    if (!sourceText) return {};
    const auto it = m_strings.constFind(QString::fromUtf8(sourceText));
    if (it == m_strings.constEnd()) return {};   // empty: Qt keeps the English
    if (it->typeId() == QMetaType::QString) return it->toString();
    const QVariantMap forms = it->toMap();
    QString s = (n == 1 ? forms.value(QStringLiteral("one")) : forms.value(QStringLiteral("other"))).toString();
    if (s.isEmpty()) s = forms.value(QStringLiteral("other")).toString();
    if (n >= 0) s.replace(QStringLiteral("%n"), QLocale().toString(n));
    return s;
}

namespace {
QString g_interface = QStringLiteral("en");
JsonTranslator* g_installed = nullptr;   // none: English

// On an iPad: every text that speaks of the phone, in the app's language, with "iPad" there.
class DeviceWords : public QTranslator {
public:
    explicit DeviceWords(const QString& device) : m_device(device) {}
    bool isEmpty() const override { return false; }
    QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
    {
        const QString english = QString::fromUtf8(sourceText);
        static const QRegularExpression phone(QStringLiteral("\\b[Pp]hone\\b"));
        // ("Talk as on the phone": a call, on an iPad too.)
        if (!english.contains(phone) || english.contains(QLatin1String("as on the phone"))) return {};
        QString s = g_installed ? g_installed->translate(context, sourceText, disambiguation, n) : QString();
        if (s.isEmpty()) s = english;
        static const QRegularExpression word(QStringLiteral("\\b([Pp]hone|[Tt]eléfono)\\b"), QRegularExpression::UseUnicodePropertiesOption);
        s.replace(word, m_device);
        // Android's settings and Apple's have other names.
        s.replace(QStringLiteral("General management › Text-to-speech"), QStringLiteral("Accessibility › Read & Speak › Voices"));
        s.replace(QStringLiteral("Administración general › Texto a voz"), QStringLiteral("Accesibilidad (las voces para leer en voz alta)"));
        s.replace(QStringLiteral("key store"), QStringLiteral("Keychain"));
        s.replace(QStringLiteral("almacén de claves"), QStringLiteral("llavero"));
        return s;
    }

private:
    const QString m_device;
};
DeviceWords* g_device = nullptr;

void askDeviceFirst()   // the translator installed last is asked first
{
    if (!g_device) return;
    QCoreApplication::removeTranslator(g_device);
    QCoreApplication::installTranslator(g_device);
}

// Numbers and dates in the app's language: this computer's own format when it is in that language (a Mexican or a
// British setup keeps its own), else the language's usual one ("1.180" and "30,6 MB" in Spanish).
void useNumbersOf(const QString& code)
{
    const QLocale system = QLocale::system();
    const QLocale wanted(code.isEmpty() ? QStringLiteral("en") : code);
    QLocale::setDefault(system.language() == wanted.language() ? system : wanted);
}
}  // namespace

QString interfaceLanguage() { return g_interface; }

void setDeviceWord(const QString& device)
{
    delete std::exchange(g_device, device.isEmpty() ? nullptr : new DeviceWords(device));   // (a deleted one uninstalls itself)
    askDeviceFirst();
}

bool installInterfaceLanguage(const QString& code, const QString& dataFolder)
{
    // The one installed before goes first (English: back to the app's own text).
    static QTranslator* qtOwn = nullptr;   // Qt's own text (Yes, No, Copy, Paste), when the build has it
    if (g_installed) {
        QCoreApplication::removeTranslator(g_installed);
        delete g_installed;
        g_installed = nullptr;
    }
    if (qtOwn) {
        QCoreApplication::removeTranslator(qtOwn);
        delete qtOwn;
        qtOwn = nullptr;
    }
    g_interface = QStringLiteral("en");
    if (code.isEmpty() || code == QLatin1String("en")) {
        useNumbersOf(QStringLiteral("en"));
        return false;
    }
    {
        auto* q = new QTranslator;
        if (q->load(QStringLiteral(":/qt/qtbase_%1.qm").arg(code))) {
            QCoreApplication::installTranslator(q);
            qtOwn = q;
        } else {
            delete q;
        }
    }
    auto* t = new JsonTranslator;
    const QString own = dataFolder.isEmpty() ? QString() : QDir(dataFolder).filePath(QStringLiteral("languages/%1.json").arg(code));
    const bool ok = (!own.isEmpty() && QFile::exists(own) && t->loadFile(own)) || t->loadFile(QStringLiteral(":/languages/%1.json").arg(code));
    if (!ok || t->isEmpty()) {
        delete t;
        useNumbersOf(QStringLiteral("en"));
        return false;
    }
    QCoreApplication::installTranslator(t);
    g_installed = t;
    askDeviceFirst();
    g_interface = code;
    useNumbersOf(code);
    return true;
}
