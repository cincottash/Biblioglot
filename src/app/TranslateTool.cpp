#include "TranslateTool.h"

#include "Icons.h"
#include "Settings.h"

#include "core/services/Highlighting.h"
#include "core/services/WordLog.h"
#include "core/translate/LanguagePacks.h"
#include "core/translate/OfflineDictionary.h"
#include "core/translate/OfflineTranslator.h"
#include "core/translate/SavedWords.h"
#include "core/translate/TranslationService.h"

#include <QApplication>
#include <QLocale>
#include <QSignalBlocker>
#include <QStyle>
#include <QBoxLayout>
#include <QClipboard>
#include <QComboBox>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>

namespace {

QToolButton* iconButton(const QString& tip, const char* id)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("Icon"));
    b->setFixedSize(34, 34);
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    b->setProperty("testId", id);
    return b;
}

// Ctrl+Enter in the box: translate now, without waiting.
class SourceEdit : public QPlainTextEdit {
public:
    std::function<void()> now;

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && (e->modifiers() & Qt::ControlModifier)) {
            if (now) now();
            return;
        }
        QPlainTextEdit::keyPressEvent(e);
    }
};

}  // namespace

TranslateTool::TranslateTool(Settings& settings, QWidget* parent) : QWidget(parent), m_settings(settings)
{
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 12, 16, 12);
    lay->setSpacing(10);

    // The languages: from, swap, to.
    auto* langs = new QHBoxLayout;
    langs->setSpacing(8);
    m_from = new QComboBox;
    m_to = new QComboBox;
    for (QComboBox* box : {m_from, m_to}) {
        for (const QString& c : {QStringLiteral("es"), QStringLiteral("en")}) box->addItem(core::languages::displayName(c), c);
        box->setMinimumWidth(130);
        box->setFocusPolicy(Qt::NoFocus);
    }
    m_from->setProperty("testId", "translateFrom");
    m_to->setProperty("testId", "translateTo");
    m_swap = iconButton(tr("Swap Languages"), "translateSwap");
    langs->addWidget(m_from, 1);
    langs->addWidget(m_swap);
    langs->addWidget(m_to, 1);
    lay->addLayout(langs);

    // The engine: Automatic (the order of Settings > Translation), or one chosen for Translate only.
    auto* engineRow = new QHBoxLayout;
    engineRow->setSpacing(8);
    auto* engineLabel = new QLabel(tr("Engine"));
    engineLabel->setObjectName(QStringLiteral("Muted"));
    m_engine = new QComboBox;
    m_engine->setProperty("testId", "translateEngine");
    m_engine->setFocusPolicy(Qt::NoFocus);
    m_engine->setToolTip(tr("The engine Translate asks. Automatic asks them in the order of Settings > Translation; "
                            "the reader's lookups always do."));
    engineLabel->setBuddy(m_engine);
    m_engine->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_engine->setMinimumWidth(170);
    engineRow->addWidget(engineLabel);
    engineRow->addWidget(m_engine);
    engineRow->addStretch(1);
    lay->addLayout(engineRow);

    // The two boxes: what is typed, and its translation.
    m_boxes = new QBoxLayout(QBoxLayout::LeftToRight);
    m_boxes->setSpacing(10);
    m_inBox = new QFrame;
    m_inBox->setObjectName(QStringLiteral("TranslateBox"));
    auto* in = new QVBoxLayout(m_inBox);
    in->setContentsMargins(14, 10, 8, 6);
    auto* edit = new SourceEdit;
    edit->now = [this] { translateNow(); };
    m_input = edit;
    m_input->setPlaceholderText(tr("Type or Paste Text"));
    m_input->setProperty("testId", "translateInput");
    m_input->setTabChangesFocus(true);
    QFont big = m_input->font();
    big.setPixelSize(18);
    m_input->setFont(big);
    in->addWidget(m_input, 1);
    auto* inBar = new QHBoxLayout;
    m_hearIn = iconButton(tr("Hear Pronunciation"), "translateHearIn");
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("Muted"));
    m_count->setProperty("testId", "translateCount");
    m_clear = iconButton(tr("Clear"), "translateClear");
    inBar->addWidget(m_hearIn);
    inBar->addStretch(1);
    inBar->addWidget(m_count);
    inBar->addWidget(m_clear);
    in->addLayout(inBar);

    m_outBox = new QFrame;
    m_outBox->setObjectName(QStringLiteral("TranslateResult"));
    auto* out = new QVBoxLayout(m_outBox);
    out->setContentsMargins(14, 10, 8, 6);
    m_output = new QLabel;
    m_output->setWordWrap(true);
    m_output->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_output->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_output->setFont(big);
    m_output->setProperty("testId", "translateOutput");
    m_details = new QLabel;
    m_details->setObjectName(QStringLiteral("Muted"));
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details->setProperty("testId", "translateDetails");
    m_source = new QLabel;
    m_source->setObjectName(QStringLiteral("Muted"));
    m_source->setStyleSheet(QStringLiteral("font-size: 11px;"));
    m_source->setWordWrap(true);
    m_source->setProperty("testId", "translateSource");
    m_getModel = new QPushButton;
    m_getModel->setProperty("testId", "translateGetModel");
    m_getModel->setCursor(Qt::PointingHandCursor);
    m_getModel->setFocusPolicy(Qt::NoFocus);
    m_getModel->hide();
    out->addWidget(m_output);
    out->addWidget(m_details);
    out->addWidget(m_getModel, 0, Qt::AlignLeft);
    out->addStretch(1);
    out->addWidget(m_source);
    auto* outBar = new QHBoxLayout;
    m_hearOut = iconButton(tr("Hear Pronunciation"), "translateHearOut");
    m_copy = new QPushButton(tr("Copy"));
    m_copy->setProperty("testId", "translateCopy");
    m_add = new QPushButton(tr("Add to Word List"));
    m_add->setProperty("testId", "translateAdd");
    m_add->setToolTip(tr("Keep this word and its meaning, to practice as a flashcard"));
    m_askGemini = new QPushButton(tr("Ask Gemini"));
    m_askGemini->setObjectName(QStringLiteral("Link"));
    m_askGemini->setToolTip(tr("Translate this again with Gemini (Gemini is otherwise kept for Explain This Sentence)"));
    m_askGemini->setProperty("testId", "translateAskGemini");
    for (QPushButton* b : {m_copy, m_add, m_askGemini}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
    }
    outBar->addWidget(m_hearOut);
    outBar->addStretch(1);
    outBar->addWidget(m_askGemini);
    outBar->addWidget(m_add);
    outBar->addWidget(m_copy);
    out->addLayout(outBar);

    m_boxes->addWidget(m_inBox, 1);
    m_boxes->addWidget(m_outBox, 1);
    lay->addLayout(m_boxes, 1);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(kDelayMs);
    connect(m_timer, &QTimer::timeout, this, &TranslateTool::translateNow);
    connect(m_input, &QPlainTextEdit::textChanged, this, [this] {
        const int n = int(m_input->toPlainText().size());
        m_count->setText(QStringLiteral("%1 / %2").arg(QLocale().toString(n), QLocale().toString(kMaxChars)));
        m_clear->setVisible(n > 0);
        m_hearIn->setVisible(n > 0);
        if (m_input->toPlainText().trimmed().isEmpty()) {
            m_timer->stop();
            m_lookupId = 0;
            showResult({}, QString());
            return;
        }
        m_timer->start();
    });
    connect(m_clear, &QToolButton::clicked, this, [this] {
        m_input->clear();
        m_input->setFocus();
    });
    connect(m_swap, &QToolButton::clicked, this, &TranslateTool::swapLanguages);
    auto changed = [this](QComboBox* box, QComboBox* other) {
        // The same language on both sides: the other side takes the one left.
        if (code(box) == code(other)) other->setCurrentIndex(other->findData(code(box) == QLatin1String("es") ? QStringLiteral("en") : QStringLiteral("es")));
        if (!m_input->toPlainText().trimmed().isEmpty()) translateNow();
    };
    connect(m_engine, &QComboBox::activated, this, [this] {
        m_settings.practiceTranslateEngine = m_engine->currentData().toString();
        if (!m_input->toPlainText().trimmed().isEmpty()) translateNow();
    });
    connect(m_from, &QComboBox::activated, this, [this, changed] { changed(m_from, m_to); });
    connect(m_to, &QComboBox::activated, this, [this, changed] { changed(m_to, m_from); });
    connect(m_hearIn, &QToolButton::clicked, this, [this] { emit speakRequested(m_input->toPlainText().trimmed(), fromLanguage()); });
    connect(m_hearOut, &QToolButton::clicked, this, [this] { emit speakRequested(m_result.translation, toLanguage()); });
    connect(m_copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(m_result.translation);
        m_copy->setText(tr("Copied"));
    });
    connect(m_askGemini, &QPushButton::clicked, this, &TranslateTool::askGemini);
    connect(m_getModel, &QPushButton::clicked, this, [this] {
        if (!m_offline) return;
        // Canceled: modelFinished says so, and the button offers the download again.
        if (!m_offline->downloadingModel().isEmpty()) return m_offline->cancelModelDownload();
        m_offline->downloadModel(missingModel());
        showModelOffer();
    });
    connect(m_add, &QPushButton::clicked, this, [this] {
        if (!m_log || m_result.isEmpty()) return;
        core::WordPlace place;
        place.language = fromLanguage();
        place.sentence = m_asked;
        if (const int id = m_log->record(m_result, place); id > 0) {
            m_add->setText(tr("Added"));
            m_add->setEnabled(false);
            emit wordAdded(id);
        }
    });

    // The reader's language on the right, the other on the left (a Spanish reader translates English into Spanish).
    const QString mine = core::languages::readerLanguage() == QLatin1String("es") ? QStringLiteral("es") : QStringLiteral("en");
    setLanguages(mine == QLatin1String("es") ? QStringLiteral("en") : QStringLiteral("es"), mine);
    refreshEngines();
    showResult({}, QString());
    m_count->setText(QStringLiteral("0 / %1").arg(QLocale().toString(kMaxChars)));
    m_clear->hide();
    m_hearIn->hide();
}

void TranslateTool::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    refreshEngines();   // set up or switched off in Settings meanwhile, or chosen in the other Translate
}

void TranslateTool::refreshEngines()
{
    const QSignalBlocker quiet(m_engine);
    m_engine->clear();
    m_engine->addItem(tr("Automatic"), QString());
    if (m_translator) {
        const QString wordList = core::SavedWords::tr("Your Word List");   // the Word List isn't an engine to choose
        for (const QString& name : m_translator->engines()) {
            if (name == wordList) continue;
            QString shown = name;
            if (name == core::OfflineDictionary::providerName()) shown = tr("Offline Dictionary");
            else if (name == core::OfflineTranslator::tr("Offline translator")) shown = tr("Offline Translator");
            m_engine->addItem(shown, name);
        }
    }
    // The engine chosen before, while it is set up; Automatic meanwhile (the choice is kept for when it is back).
    m_engine->setCurrentIndex(qMax(0, m_engine->findData(m_settings.practiceTranslateEngine)));
}

QString TranslateTool::engine() const { return m_engine->currentData().toString(); }

void TranslateTool::setEngine(const QString& name)
{
    m_settings.practiceTranslateEngine = name;
    refreshEngines();
}

void TranslateTool::setTranslator(core::TranslationService* service)
{
    m_translator = service;
    refreshEngines();
    if (!service) return;
    connect(service, &core::TranslationService::finished, this, [this](int id, const core::TranslationResult& r, const QString& why) {
        if (id != m_lookupId || id == 0) return;
        m_lookupId = 0;
        showResult(r, why);
    });
    connect(service, &core::TranslationService::asking, this, [this](int id, const QString& provider) {
        if (id == m_lookupId && id != 0) m_source->setText(tr("Asking %1…").arg(provider));
    });
}

void TranslateTool::setOfflineTranslator(core::OfflineTranslator* offline)
{
    m_offline = offline;
    if (!offline) return;
    connect(offline, &core::OfflineTranslator::modelProgress, this, [this](const QString& pair, qint64 got, qint64 total) {
        if (pair != missingModel() || m_getModel->isHidden()) return;
        m_source->setText(tr("%1 of %2 MB").arg(QLocale().toString(double(got) / 1e6, 'f', 1), QLocale().toString(double(total) / 1e6, 'f', 1)));
    });
    connect(offline, &core::OfflineTranslator::modelFinished, this, [this](const QString& pair, const QString& error) {
        if (m_getModel->isHidden()) return;   // not what is shown here
        if (error.isEmpty() && missingModel().isEmpty()) return translateNow();   // it can be translated now
        showModelOffer();
        if (pair == missingModel()) m_source->setText(error);
    });
}

QString TranslateTool::missingModel() const
{
    if (!m_offline || !m_settings.useOfflineTranslator || !m_offline->hasProgram() || m_offline->hasPair(fromLanguage(), toLanguage())) return {};
    return fromLanguage() + QLatin1Char('-') + toLanguage();
}

void TranslateTool::showModelOffer()
{
    const QString pair = missingModel();
    const qint64 size = pair.isEmpty() ? 0 : m_offline->modelSource(pair).size;
    if (size <= 0) return m_getModel->hide();
    const bool busy = !m_offline->downloadingModel().isEmpty();
    // The words before the button is shown: showing it lays the panel out at once, with the width it has then.
    m_getModel->setText(busy ? tr("Cancel Download") : tr("Download (%1 MB)").arg((size + 500000) / 1000000));
    m_getModel->show();
    m_getModel->setToolTip(tr("The offline translator's model for these two languages, from Biblioglot's page on GitHub"));
    m_source->setText(busy ? tr("Connecting…") : QString());
}

void TranslateTool::setTheme(const Theme& t)
{
    m_theme = t;
    m_swap->setIcon(icons::icon("swap", t.fg));
    m_clear->setIcon(icons::icon("close", t.muted));
    m_hearIn->setIcon(icons::icon("speaker", t.muted));
    m_hearOut->setIcon(icons::icon("speaker", t.muted));
}

void TranslateTool::setCompact(bool on)
{
    m_boxes->setDirection(on ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_input->setMinimumHeight(on ? 110 : 220);
}

QString TranslateTool::code(const QComboBox* box) const { return box->currentData().toString(); }
QString TranslateTool::fromLanguage() const { return code(m_from); }
QString TranslateTool::toLanguage() const { return code(m_to); }

void TranslateTool::setLanguages(const QString& from, const QString& to)
{
    m_from->setCurrentIndex(qMax(0, m_from->findData(from)));
    m_to->setCurrentIndex(qMax(0, m_to->findData(to)));
}

void TranslateTool::setSourceText(const QString& text) { m_input->setPlainText(text); }
QString TranslateTool::sourceText() const { return m_input->toPlainText(); }
QString TranslateTool::resultText() const { return m_output->text(); }

void TranslateTool::swapLanguages()
{
    // The languages change sides, and so does the text: the translation becomes what is translated.
    const QString from = fromLanguage(), to = toLanguage();
    const QString translated = m_result.translation;
    setLanguages(to, from);
    if (!translated.isEmpty()) {
        const QSignalBlocker quiet(m_input);
        m_input->setPlainText(translated);
        m_count->setText(QStringLiteral("%1 / %2").arg(QLocale().toString(int(translated.size())), QLocale().toString(kMaxChars)));
    }
    if (!m_input->toPlainText().trimmed().isEmpty()) translateNow();
}

void TranslateTool::translateNow() { ask(engine()); }

void TranslateTool::askGemini() { ask(QStringLiteral("Gemini")); }

void TranslateTool::ask(const QString& onlyProvider)
{
    m_timer->stop();
    QString text = m_input->toPlainText().trimmed();
    if (text.isEmpty() || !m_translator) return;
    if (text.size() > kMaxChars) text = text.left(kMaxChars);
    core::TranslationRequest r;
    r.text = text;
    r.from = fromLanguage();
    r.to = toLanguage();
    r.onlyProvider = onlyProvider;
    m_asked = text;
    m_output->setText(tr("Translating…"));
    m_output->setObjectName(QStringLiteral("Muted"));
    m_output->style()->unpolish(m_output);
    m_output->style()->polish(m_output);
    m_details->hide();
    m_source->clear();
    m_askGemini->hide();
    m_getModel->hide();
    // Only the offline translator, and it has no model for these languages: said at once, with the download (the
    // owner's report, 2026-12-28: English into Spanish only said that nothing was found).
    if (onlyProvider == core::OfflineTranslator::tr("Offline translator") && !missingModel().isEmpty()) {
        m_lookupId = 0;
        showResult({}, QString());
        return;
    }
    // Typed here, not in a book: never held back by a book's Keep This Book Offline.
    m_translator->setOfflineOnly(false);
    m_lookupId = m_translator->translate(r);
}

void TranslateTool::showResult(const core::TranslationResult& r, const QString& why)
{
    m_result = r;
    m_output->setObjectName(r.isEmpty() ? QStringLiteral("Muted") : QString());
    m_output->style()->unpolish(m_output);
    m_output->style()->polish(m_output);
    m_getModel->hide();
    if (m_input->toPlainText().trimmed().isEmpty()) {
        m_output->setText(tr("Translation"));
        m_details->hide();
        m_source->clear();
    } else if (r.isEmpty()) {
        QString text = why.isEmpty() ? tr("No translation.") : why;
        const bool offlineAsked = engine().isEmpty() || engine() == core::OfflineTranslator::tr("Offline translator");
        const bool noModel = offlineAsked && !missingModel().isEmpty();
        if (noModel) {
            const QString lacks = tr("The offline translator can't translate from %1 into %2 yet: its model for that isn't downloaded.")
                                      .arg(core::languages::displayName(fromLanguage()), core::languages::displayName(toLanguage()));
            text = why.isEmpty() ? lacks : why + QLatin1Char('\n') + lacks;
        }
        if (!engine().isEmpty())
            text += QLatin1Char('\n') + tr("Only %1 was asked: choose Automatic to ask the other engines too.").arg(m_engine->currentText());
        else if (m_settings.useGemini && m_settings.geminiExplainOnly)
            text += QLatin1Char('\n') + tr("Gemini is used only for Explain This Sentence (Settings > Translation).");
        m_output->setText(tr("No translation."));
        m_details->setText(text);
        m_details->show();
        m_source->clear();
        if (noModel) showModelOffer();
    } else {
        m_output->setText(r.translation);
        // A word: what kind of word, its dictionary form, its other meanings.
        QStringList details;
        if (!r.partOfSpeech.isEmpty()) details << r.partOfSpeech;
        if (!r.lemma.isEmpty()) details << tr("from %1").arg(r.lemma);
        QString line = details.join(QStringLiteral(" · "));
        if (!r.alternatives.isEmpty()) line += (line.isEmpty() ? QString() : QStringLiteral("\n")) + tr("Also: %1").arg(r.alternatives.join(QStringLiteral(", ")));
        m_details->setText(line);
        m_details->setVisible(!line.isEmpty());
        QString source = tr("Source: %1").arg(r.provider.isEmpty() ? tr("unknown") : r.provider);
        if (r.fromCache) source += tr(" (looked up before)");
        m_source->setText(source);
    }
    m_copy->setText(tr("Copy"));
    m_add->setText(tr("Add to Word List"));
    updateButtons();
}

bool TranslateTool::canAskGemini() const
{
    static const QString gemini = QStringLiteral("Gemini");
    return m_settings.useGemini && m_settings.geminiExplainOnly && m_translator && m_translator->canAsk(gemini) &&
           m_result.provider != gemini && !m_input->toPlainText().trimmed().isEmpty() && m_lookupId == 0;
}

void TranslateTool::updateButtons()
{
    const bool has = !m_result.isEmpty() && !m_result.translation.isEmpty();
    m_copy->setVisible(has);
    m_hearOut->setVisible(has);
    // A word or a short phrase (up to 4 words), translated into the reader's own language: kept like a lookup.
    const bool vocabulary = !core::vocabularyText(m_asked).isEmpty();
    m_add->setVisible(has && m_log && vocabulary && toLanguage() == core::languages::readerLanguage());
    m_add->setEnabled(true);
    m_askGemini->setVisible(canAskGemini());
}
