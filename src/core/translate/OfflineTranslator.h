// The offline sentence translator: Mozilla's Bergamot (the engine Firefox translates with), downloaded on request
// as a small separate program with its Spanish -> English model. Biblioglot starts the program for each lookup,
// sends the text and reads the English back (about 0.15 s for a sentence, 0.3 s for a page of paragraphs, on one
// CPU thread). Used for sentences and passages, and for the bilingual view's paragraphs, when Gemini and LM Studio
// can't answer; never for Explain This Sentence (it translates, it doesn't explain).
//
// Its folder (in the app data folder): the program (freereader-translator[.exe]), and one folder per language
// pair ("es-en", from the program's own download; "en-es", a model downloaded with the English pack for Spanish
// readers, or from Translate) with model.*.intgemm.alphas.bin, lex.*.bin, vocab.*.spm and nonbreaking_prefix.<lang>.
#pragma once

#include "DictionaryDownload.h"
#include "Translation.h"

#include <QHash>
#include <QString>
#include <QStringList>

namespace core {

class OfflineTranslator : public TranslationProvider {
    Q_OBJECT
public:
    explicit OfflineTranslator(QObject* parent = nullptr);

    // The folder the pack was unpacked into; looks for the program and the models there.
    void setFolder(const QString& folder);
    QString folder() const { return m_folder; }
    bool isInstalled() const;                   // the program and at least one model are there
    bool hasProgram() const;
    bool hasPair(const QString& from, const QString& to) const;   // the model for "es" -> "en" is there
    QStringList pairs() const;                  // the models there: "es-en", "en-es"
    QString program() const;
    void setEnabled(bool on) { m_enabled = on; }

    QString name() const override { return tr("Offline translator"); }
    bool isSetUp() const override { return m_enabled && isInstalled(); }
    bool handles(const TranslationRequest& request) const override;
    bool cacheable() const override { return false; }
    void translate(const TranslationRequest& request, Done done) override;

    // The settings file Bergamot reads for a language pair (written next to the model). Empty when not installed.
    QString configFor(const QString& from, const QString& to = QStringLiteral("en")) const;

    // The translator's own folder in the app data folder ("…/translator"), the only one the app ever replaces or
    // removes as a whole; empty when the path isn't one (then nothing is written or removed).
    QString ownFolder() const;
    // One more model ("en-es"): downloaded, checked and put beside the others. One at a time, whoever asked for it
    // (Settings' packs, or Translate); modelFinished tells them all.
    DictionaryDownload::Source modelSource(const QString& pair) const;   // size 0: none is published for this pair
    void setModelSource(const QString& pair, const DictionaryDownload::Source& s) { m_modelSources.insert(pair, s); }   // tests
    bool downloadModel(const QString& pair);     // false: nothing to download, or another one is on its way
    void cancelModelDownload();
    QString downloadingModel() const { return m_modelPair; }   // the pair on its way, or empty

signals:
    void modelProgress(const QString& pair, qint64 received, qint64 total);
    void modelFinished(const QString& pair, const QString& error);   // error empty: installed

private:
    QString installModel(const QString& pair, const QString& unpacked);

    QString m_folder;
    bool m_enabled = true;
    DictionaryDownload* m_modelDownload = nullptr;
    QString m_modelPair;
    QHash<QString, DictionaryDownload::Source> m_modelSources;
};

}  // namespace core
