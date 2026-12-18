#include "TranslationPopup.h"

#include "FlipAnimation.h"
#include "HeadButtons.h"
#include "Icons.h"
#include "SlowMoments.h"

#include <QApplication>
#include <QHash>
#include <QClipboard>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "ResizeGrips.h"

namespace {

QString languageTitle(const QString& code)
{
    if (code.isEmpty()) return QObject::tr("DEFINITION");
    const QLocale l(code);
    QString name = l.nativeLanguageName();
    // "español de España", "English (United States)": the language alone.
    const QString territory = l.nativeTerritoryName();
    if (name.contains(QLatin1Char('('))) name = name.left(name.indexOf(QLatin1Char('('))).trimmed();
    if (!territory.isEmpty() && name.endsWith(territory, Qt::CaseInsensitive)) {
        name.chop(territory.size());
        name = name.trimmed();
        for (const char* joiner : {" de", " do", " da", " di", " du", " von", " of"})
            if (name.endsWith(QLatin1String(joiner))) name.chop(int(qstrlen(joiner)));
    }
    if (name.trimmed().isEmpty()) name = QLocale::languageToString(l.language());
    return name.trimmed().toUpper();
}

// The answer's part: as tall as it is given (place() works out how tall that is); it asks for no room of its own, so
// the pop-up's height decides, not the scroll area's usual size.
class BodyScroll : public QScrollArea {
public:
    QSize sizeHint() const override { return QSize(QScrollArea::sizeHint().width(), 0); }
    QSize minimumSizeHint() const override { return QSize(0, 0); }
};

}  // namespace

TranslationPopup::TranslationPopup(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("Pop"));
    setAttribute(Qt::WA_StyledBackground);
    setFocusPolicy(Qt::NoFocus);
    setProperty("testId", "translationPopup");
    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(32);
    shadow->setOffset(0, 12);
    shadow->setColor(QColor(0, 0, 0, 90));
    setGraphicsEffect(shadow);

    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(18, 14, 18, 12);
    m_lay->setSpacing(6);

    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    m_word = label("tpWord");
    QFont wf(QStringLiteral("Literata"));
    wf.setPixelSize(22);
    wf.setWeight(QFont::DemiBold);
    m_word->setFont(wf);
    m_detail = label("tpDetail", "Muted");
    m_detail->setStyleSheet(QStringLiteral("font-size: 12px;"));
    m_speak = new QToolButton;
    m_speak->setObjectName(QStringLiteral("Icon"));
    m_speak->setFixedSize(32, 32);
    m_speak->setIconSize(QSize(18, 18));
    m_speak->setToolTip(tr("Hear Pronunciation"));
    m_speak->setCursor(Qt::PointingHandCursor);
    m_speak->setFocusPolicy(Qt::NoFocus);
    m_speak->setProperty("testId", "tpSpeak");
#ifndef HAVE_TEXT_TO_SPEECH
    m_speak->hide();
#endif
    // Highlight at the top right, beside Hear Pronunciation (the owner's request, 2026-11-24), and Ask Gemini beside
    // it in the same look (the owner's request, 2026-11-28).
    m_highlight = HeadButtons::button(tr("Highlight"), "tpHighlight");
    m_askGemini = HeadButtons::button(tr("Ask Gemini"), "tpAskGemini");
    m_askGemini->setIcon(icons::sparkle());
    m_askGemini->setToolTip(tr("Translate this again with Gemini (Gemini is otherwise kept for Explain This Sentence)"));
    m_headButtons = new HeadButtons;
    m_headButtons->add(m_askGemini);
    m_headButtons->add(m_highlight);
    m_headButtons->hide();
    head->addWidget(m_word, 0, Qt::AlignBaseline);
    head->addWidget(m_detail, 1, Qt::AlignBaseline);
    head->addWidget(m_headButtons, 0, Qt::AlignTop | Qt::AlignRight);
    head->addWidget(m_speak, 0, Qt::AlignTop);
    // Beside the speaker: its settings (speed, volume, voice), opened inside the pop-up (the owner's request, 2026-12-06).
    m_voiceButton = new QToolButton;
    m_voiceButton->setObjectName(QStringLiteral("Icon"));
    m_voiceButton->setFixedSize(32, 32);
    m_voiceButton->setIconSize(QSize(18, 18));
    m_voiceButton->setCheckable(true);
    m_voiceButton->setToolTip(tr("Read Aloud Settings"));
    m_voiceButton->setCursor(Qt::PointingHandCursor);
    m_voiceButton->setFocusPolicy(Qt::NoFocus);
    m_voiceButton->setProperty("testId", "tpVoiceOptions");
    m_voiceButton->hide();
    head->addWidget(m_voiceButton, 0, Qt::AlignTop);
    m_head = head;
    // A long word leaves no room beside it: the buttons go on a line of their own just below.
    m_belowHead = new QHBoxLayout;
    m_belowHead->setContentsMargins(0, 0, 0, 0);
    m_belowHead->addStretch(1);
    auto* top = new QVBoxLayout;
    top->setSpacing(6);
    top->addLayout(head);
    top->addLayout(m_belowHead);
    m_lay->addLayout(top);
    m_speechNote = label("tpSpeechNote", "Muted");
    m_speechNote->setStyleSheet(QStringLiteral("font-size: 12px;"));
    m_speechNote->hide();
    m_lay->addWidget(m_speechNote);
    m_speechSettings = new QPushButton(tr("Open Speech Settings"));
    m_speechSettings->setObjectName(QStringLiteral("Link"));
    m_speechSettings->setFocusPolicy(Qt::NoFocus);
    m_speechSettings->setCursor(Qt::PointingHandCursor);
    m_speechSettings->setProperty("testId", "tpSpeechSettings");
    m_speechSettings->hide();
    m_lay->addWidget(m_speechSettings, 0, Qt::AlignLeft);
    connect(m_speechSettings, &QPushButton::clicked, this, &TranslationPopup::speechSettingsRequested);

    // The answer, in a part of its own that scrolls when the pop-up is made shorter than it (its edges dragged) or the
    // window is too short for it; the word above and the buttons below stay.
    m_body = new QWidget;
    m_body->setAutoFillBackground(false);
    m_bodyLay = new QVBoxLayout(m_body);
    m_bodyLay->setContentsMargins(0, 0, 0, 0);
    m_bodyLay->setSpacing(6);
    m_translation = label("tpTranslation");
    m_translation->setStyleSheet(QStringLiteral("font-size: 17px;"));
    m_bodyLay->addWidget(m_translation);
    m_alternatives = label("tpAlternatives", "Muted");
    m_bodyLay->addWidget(m_alternatives);
    m_note = label("tpNote", "Muted");
    m_note->setStyleSheet(QStringLiteral("font-size: 13px;"));
    m_bodyLay->addWidget(m_note);

    m_rule = new QFrame;
    m_rule->setFixedHeight(1);
    m_rule->setObjectName(QStringLiteral("Rule"));
    m_bodyLay->addSpacing(2);
    m_bodyLay->addWidget(m_rule);
    m_bodyLay->addSpacing(2);

    auto title = [this](const char* id) {
        QLabel* l = label(id, "PanelTitle");
        l->setStyleSheet(QStringLiteral("padding: 4px 0 0 0;"));
        return l;
    };
    m_definitionTitle = title("tpDefinitionTitle");
    m_bodyLay->addWidget(m_definitionTitle);
    m_definition = label("tpDefinition");
    m_bodyLay->addWidget(m_definition);
    m_bodyLay->setAlignment(Qt::AlignTop);   // a pop-up dragged taller than its answer: the room left stays below it
    m_scroll = new BodyScroll;
    m_scroll->setProperty("testId", "tpScroll");
    m_scroll->setWidget(m_body);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    m_lay->addWidget(m_scroll, 1);
    // No "in this sentence": the whole sentence translated is Explain This Sentence's job (the owner's request,
    // 2026-11-25). The answer still has it, for the Word List and Practice.

    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(0, 6, 0, 0);
    m_copy = new QPushButton(tr("Copy"));
    m_copy->setFocusPolicy(Qt::NoFocus);
    m_copy->setCursor(Qt::PointingHandCursor);
    m_copy->setToolTip(tr("Copy the translation"));
    m_copy->setProperty("testId", "tpCopy");
    m_settings = new QPushButton(tr("Translation Settings…"));
    m_settings->setObjectName(QStringLiteral("Link"));
    m_settings->setFocusPolicy(Qt::NoFocus);
    m_settings->setCursor(Qt::PointingHandCursor);
    m_settings->setProperty("testId", "tpSettings");
    // Flip (the Dictionary's two sides): at the bottom right (the owner's sketch, 2026-11-23).
    m_flip = new QPushButton;
    m_flip->setFocusPolicy(Qt::NoFocus);
    m_flip->setCursor(Qt::PointingHandCursor);
    m_flip->setProperty("testId", "tpFlip");
    m_flip->hide();
    // A question that didn't come back in time: Retry, or Go Back to the answer before (the owner's request,
    // 2026-12-16: "if it times out there should be displayed a retry or go back option").
    m_retry = new QPushButton(tr("Retry"));
    m_retry->setObjectName(QStringLiteral("Primary"));
    m_retry->setFocusPolicy(Qt::NoFocus);
    m_retry->setCursor(Qt::PointingHandCursor);
    m_retry->setProperty("testId", "tpRetry");
    m_retry->hide();
    m_goBack = new QPushButton(tr("Go Back"));
    m_goBack->setFocusPolicy(Qt::NoFocus);
    m_goBack->setCursor(Qt::PointingHandCursor);
    m_goBack->setToolTip(tr("The answer that was there before"));
    m_goBack->setProperty("testId", "tpGoBack");
    m_goBack->hide();
    actions->addWidget(m_retry);
    actions->addWidget(m_goBack);
    actions->addWidget(m_copy);
    actions->addWidget(m_settings);
    actions->addStretch(1);
    actions->addWidget(m_flip);
    m_lay->addLayout(actions);
    // "Asking Gemini… 6 s", and Stop beside it while a question is on its way (the owner's request, 2026-12-16: "add the
    // option to stop a translation that's in progress").
    auto* sourceRow = new QHBoxLayout;
    sourceRow->setContentsMargins(0, 0, 0, 0);
    m_source = label("tpSource", "Muted");
    m_source->setStyleSheet(QStringLiteral("font-size: 11px;"));
    sourceRow->addWidget(m_source, 1);
    m_stop = new QPushButton(tr("Stop"));
    m_stop->setFocusPolicy(Qt::NoFocus);
    m_stop->setCursor(Qt::PointingHandCursor);
    m_stop->setToolTip(tr("Stop asking, and show the answer that was there before"));
    m_stop->setProperty("testId", "tpStop");
    m_stop->hide();
    sourceRow->addWidget(m_stop, 0, Qt::AlignVCenter);
    m_lay->addLayout(sourceRow);
    connect(m_stop, &QPushButton::clicked, this, &TranslationPopup::stopRequested);
    connect(m_retry, &QPushButton::clicked, this, &TranslationPopup::retryRequested);
    connect(m_goBack, &QPushButton::clicked, this, &TranslationPopup::goBackRequested);

    connect(m_copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(copyText());
        m_copy->setText(tr("Copied"));
    });
    connect(m_flip, &QPushButton::clicked, this, &TranslationPopup::flipSide);
    connect(m_settings, &QPushButton::clicked, this, &TranslationPopup::settingsRequested);
    connect(m_askGemini, &QPushButton::clicked, this, &TranslationPopup::askGeminiRequested);
    connect(m_highlight, &QPushButton::clicked, this, &TranslationPopup::highlightRequested);
    connect(m_speak, &QToolButton::clicked, this, [this] { emit speakRequested(m_text, m_language); });
    connect(m_voiceButton, &QToolButton::toggled, this, [this](bool on) {
        if (!m_voiceOptions) return;
        if (on) emit voiceOptionsShown();
        m_voiceOptions->setVisible(on);
        if (isVisible()) place();
    });
    // Its edges and corner, dragged to make it bigger or smaller (the owner's request, 2026-12-10); the size is kept
    // for the next lookups (the reader saves it).
    m_grips = new PopupGrips(this, "tpResize");
    m_grips->apply = [this](const QRect& r) {
        m_held = r;
        place();
    };
    m_grips->done = [this](const QSize& s) {
        m_chosen = s;
        emit sizeChosen(s);
    };
    m_grips->reset = [this] {
        m_chosen = QSize();
        m_held = QRect();
        if (isVisible()) place();
        emit sizeChosen(QSize());
    };
    hide();
}

void TranslationPopup::setChosenSize(const QSize& s)
{
    m_chosen = s.isValid() && !s.isEmpty() ? s : QSize();
    m_held = QRect();
    if (isVisible()) place();
}

void TranslationPopup::setVoiceOptions(QWidget* options)
{
    m_voiceOptions = options;
    options->hide();
    m_lay->insertWidget(m_lay->indexOf(m_speechNote), options);
}

QLabel* TranslationPopup::label(const char* testId, const char* object)
{
    auto* l = new QLabel;
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->setFocusPolicy(Qt::NoFocus);
    l->setProperty("testId", testId);
    if (object) l->setObjectName(QString::fromLatin1(object));
    return l;
}

void TranslationPopup::setTheme(const Theme& t)
{
    m_theme = t;
    m_speak->setIcon(icons::icon("speaker", t.fg));
    m_voiceButton->setIcon(icons::icon("tune", t.fg));
    m_rule->setStyleSheet(QStringLiteral("background: %1;").arg(t.line.name()));
    m_grips->setColor(t.muted);
    colorPopupScrollBar(m_scroll, t.muted);
}

void TranslationPopup::wheelEvent(QWheelEvent* e) { keepPopupWheel(e, m_scroll); }

void TranslationPopup::setHead(const QString& word, const QString& detail)
{
    m_word->setText(word);
    m_word->setVisible(!word.isEmpty());
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
}

void TranslationPopup::showLoading(const QString& text, const QString& language, const QRect& anchor)
{
    m_text = text.trimmed();
    m_language = language;
    m_anchor = anchor;
    m_held = QRect();   // a new lookup: the size chosen, beside its words
    m_scroll->verticalScrollBar()->setValue(0);
    m_result = {};
    m_loading = true;
    const bool word = !m_text.contains(QLatin1Char(' ')) && m_text.size() <= 40;
    setHead(word ? m_text : QString(), QString());
    m_speak->setVisible(false);
    m_speechNote->hide();
    m_speechSettings->hide();
    m_translation->setText(tr("Translating…"));
    m_translation->setObjectName(QStringLiteral("Muted"));
    m_translation->style()->polish(m_translation);
    for (QWidget* w : {static_cast<QWidget*>(m_alternatives), static_cast<QWidget*>(m_note), static_cast<QWidget*>(m_rule),
                       static_cast<QWidget*>(m_definitionTitle), static_cast<QWidget*>(m_definition),
                       static_cast<QWidget*>(m_copy), static_cast<QWidget*>(m_settings),
                       static_cast<QWidget*>(m_highlight), static_cast<QWidget*>(m_flip), static_cast<QWidget*>(m_askGemini)})
        w->hide();
    m_canHighlight = false;   // the reader says again for these words
    m_twoSides = false;
    m_askingProvider.clear();
    if (m_askingTick) m_askingTick->stop();
    m_source->setText(QString());
    m_source->hide();
    m_stop->hide();
    m_retry->hide();
    m_goBack->hide();
    place();
}

void TranslationPopup::hideEvent(QHideEvent* e)
{
    QFrame::hideEvent(e);
    if (!m_loading || e->spontaneous()) return;   // the window minimized: still waiting for it
    // Not waiting for it any more: the question stops (it went on unseen before).
    m_loading = false;
    if (m_askingTick) m_askingTick->stop();
    m_stop->hide();
    emit closedWhileAsking();
}

void TranslationPopup::showFailed(const QString& title, const QString& why, bool canGoBack)
{
    showNothing(why);
    m_translation->setText(title);
    m_settings->hide();
    m_retry->show();
    m_goBack->setVisible(canGoBack);
    place();
}

void TranslationPopup::showNotice(const QString& text)
{
    if (!isVisible()) return;
    m_speechNote->setText(text);
    m_speechNote->show();
    m_speechSettings->hide();
    place();
}

void TranslationPopup::showAsking(const QString& provider)
{
    if (!m_loading || !isVisible()) return;   // closed meanwhile (page turned, Esc): stays closed
    m_askingProvider = provider;
    if (!m_askingTick) {
        m_askingTick = new QTimer(this);
        m_askingTick->setInterval(1000);
        connect(m_askingTick, &QTimer::timeout, this, &TranslationPopup::updateAsking);
    }
    m_askingSince.start();
    m_askingTick->start();
    m_stop->show();
    updateAsking();
}

QString TranslationPopup::askingText() const { return m_loading ? m_source->text() : QString(); }

void TranslationPopup::updateAsking()
{
    if (!m_loading || !isVisible() || m_askingProvider.isEmpty()) {
        if (m_askingTick) m_askingTick->stop();
        return;
    }
    const qint64 secs = (m_askingClock ? m_askingClock() : m_askingSince.elapsed()) / 1000;
    QString text = secs < 3 ? tr("Asking %1…").arg(m_askingProvider) : tr("Asking %1… %2 s").arg(m_askingProvider).arg(secs);
    // Google keeps a question to a busy model a while before answering it: still on, not stuck.
    if (secs >= 10 && m_askingProvider == QLatin1String("Gemini"))
        text += QLatin1Char('\n') + tr("Google is busy right now: an answer can take up to a minute.");
    if (text == m_source->text() && m_source->isVisible()) return;
    m_source->setText(text);
    m_source->show();
    place();
}

void TranslationPopup::showResult(const core::TranslationResult& r, bool dictionaryFirst)
{
    m_loading = false;
    m_stop->hide();
    m_retry->hide();
    m_goBack->hide();
    m_result = r;
    // Two sides when there is a definition in the book's language, for a book not in the reader's language: the
    // translation all in the reader's language (no word of the book's: the owner's request, 2026-11-25), the
    // definition behind Flip. Dictionary starts on the definition, Translate on the translation.
    const QString lang = m_language.section(QLatin1Char('-'), 0, 0).toLower();
    m_twoSides = !r.definition.trimmed().isEmpty() && !lang.isEmpty() && lang != readerLanguage();
    m_bookSide = dictionaryFirst;
    m_flip->setVisible(m_twoSides);
    const bool word = !m_text.contains(QLatin1Char(' ')) && m_text.size() <= 40;
    QString detail = r.partOfSpeech;
    if (!r.lemma.isEmpty()) detail += (detail.isEmpty() ? QString() : QStringLiteral(" · ")) + tr("from %1").arg(r.lemma);
    setHead(word ? m_text : QString(), detail);
#ifdef HAVE_TEXT_TO_SPEECH
    m_speak->setVisible(true);
#endif
    m_translation->setObjectName(QString());
    m_translation->style()->polish(m_translation);
    m_translation->setText(r.translation);
    m_translation->setVisible(!r.translation.isEmpty());
    m_alternatives->setText(r.alternatives.isEmpty() ? QString() : tr("Also: %1").arg(r.alternatives.join(QStringLiteral(", "))));
    m_alternatives->setVisible(!r.alternatives.isEmpty());
    m_note->setText(r.note);
    m_note->setVisible(!r.note.isEmpty());

    m_definitionTitle->setText(languageTitle(m_language));
    m_definition->setText(r.definition);
    // Beside the translation only when it is in the reader's own language (a book in it); else behind Flip.
    const bool showDefinition = !r.definition.isEmpty() && !m_twoSides;
    m_definitionTitle->setVisible(showDefinition);
    m_definition->setVisible(showDefinition);
    m_rule->setVisible(showDefinition);
    if (dictionaryFirst && showDefinition) {
        // Dictionary: the definition comes right after the word.
        m_bodyLay->removeWidget(m_definitionTitle);
        m_bodyLay->removeWidget(m_definition);
        m_bodyLay->insertWidget(0, m_definitionTitle);
        m_bodyLay->insertWidget(1, m_definition);
    } else if (m_bodyLay->indexOf(m_definitionTitle) < m_bodyLay->indexOf(m_rule)) {
        m_bodyLay->removeWidget(m_definitionTitle);
        m_bodyLay->removeWidget(m_definition);
        const int at = m_bodyLay->indexOf(m_rule) + 2;
        m_bodyLay->insertWidget(at, m_definitionTitle);
        m_bodyLay->insertWidget(at + 1, m_definition);
    }
    m_copy->setText(tr("Copy"));
    m_copy->setVisible(!r.translation.isEmpty());
    m_settings->hide();
    QString source = tr("Source: %1").arg(r.provider.isEmpty() ? tr("unknown") : r.provider);
    if (r.fromCache) source += tr(" (looked up before)");
    m_source->setText(source);
    m_source->show();
    if (m_twoSides) applySide();
    m_scroll->verticalScrollBar()->setValue(0);
    place();
}

void TranslationPopup::setGeminiButton(GeminiButton mode, const QString& original)
{
    if (mode == GeminiButton::Hidden && m_askGemini->isHidden()) return;
    HeadButtons::setGemini(m_askGemini, mode, original, m_theme.fg);
    if (isVisible()) place();
}

void TranslationPopup::applySide()
{
    const core::TranslationResult& r = m_result;
    const QString lang = m_language.section(QLatin1Char('-'), 0, 0).toLower();
    const bool word = !m_text.contains(QLatin1Char(' ')) && m_text.size() <= 40;
    const QString bookName = core::languages::displayName(lang);
    const QString readerName = core::languages::displayName(readerLanguage());
    if (m_bookSide) {
        // All in the book's language: the words and their definition.
        setHead(word ? m_text : QString(), !r.lemma.isEmpty() && lang == QLatin1String("es")   ? QStringLiteral("de ") + r.lemma
                                           : !r.lemma.isEmpty() && lang == QLatin1String("en") ? QStringLiteral("from ") + r.lemma
                                                                                               : QString());
        for (QWidget* w : {static_cast<QWidget*>(m_translation), static_cast<QWidget*>(m_alternatives), static_cast<QWidget*>(m_note)}) w->hide();
        m_definitionTitle->setText(languageTitle(m_language));
        m_definitionTitle->show();
        m_definition->setText(r.definition);
        m_definition->show();
        m_rule->hide();
        m_flip->setText(tr("Flip to %1").arg(readerName));
        m_flip->setToolTip(tr("Turn the card over: everything in %1").arg(readerName));
    } else {
        // All in the reader's language: the meaning, other meanings, the note.
        QString detail = r.partOfSpeech;
        if (!r.lemma.isEmpty()) detail += (detail.isEmpty() ? QString() : QStringLiteral(" · ")) + tr("from %1").arg(r.lemma);
        setHead(word ? m_text : QString(), detail);
        m_translation->setText(r.translation);
        m_translation->setVisible(!r.translation.isEmpty());
        m_alternatives->setVisible(!r.alternatives.isEmpty());
        m_note->setVisible(!r.note.isEmpty());
        m_definitionTitle->hide();
        m_definition->hide();
        m_rule->hide();
        m_flip->setText(tr("Flip to %1").arg(bookName));
        m_flip->setToolTip(tr("Turn the card over: everything in %1").arg(bookName));
    }
    m_copy->setText(tr("Copy"));
    m_copy->setVisible(!copyText().isEmpty());
}

QString TranslationPopup::copyText() const
{
    if (m_twoSides && m_bookSide) return m_result.definition;
    return m_result.translation;
}

void TranslationPopup::flipSide()
{
    if (!m_twoSides || m_loading) return;
    flip::turn(this, [this] {
        m_bookSide = !m_bookSide;
        applySide();
        place();
    }, m_theme.pop, 14);
}

void TranslationPopup::showNothing(const QString& why)
{
    m_loading = false;
    m_stop->hide();
    m_retry->hide();
    m_goBack->hide();
    m_result = {};
    m_twoSides = false;
    m_flip->hide();
    m_speak->setVisible(false);
    m_translation->setObjectName(QString());
    m_translation->style()->polish(m_translation);
    m_translation->setText(tr("No translation."));
    m_note->setText(why.isEmpty() ? tr("No translation service is set up.") : why);
    m_note->show();
    m_settings->show();
    m_source->hide();
    m_speechNote->hide();
    m_speechSettings->hide();
    place();
}

void TranslationPopup::showExplanation(const core::TranslationResult& r)
{
    m_loading = false;
    m_stop->hide();
    m_retry->hide();
    m_goBack->hide();
    m_result = r;
    m_twoSides = false;
    m_flip->hide();
    setHead(QString(), QString());
    m_speak->setVisible(false);
    m_translation->setObjectName(QString());
    m_translation->style()->polish(m_translation);
    m_translation->setText(r.translation);
    m_translation->setVisible(!r.translation.isEmpty());
    m_alternatives->hide();
    m_note->setText(r.note);
    m_note->setVisible(!r.note.isEmpty());
    // The notes below the rule, where the definition goes.
    if (m_bodyLay->indexOf(m_definitionTitle) < m_bodyLay->indexOf(m_rule)) {
        m_bodyLay->removeWidget(m_definitionTitle);
        m_bodyLay->removeWidget(m_definition);
        const int at = m_bodyLay->indexOf(m_rule) + 2;
        m_bodyLay->insertWidget(at, m_definitionTitle);
        m_bodyLay->insertWidget(at + 1, m_definition);
    }
    m_definitionTitle->setText(tr("HOW IT WORKS"));
    m_canHighlight = false;
    m_highlight->hide();
    QStringList notes;
    for (const QString& n : r.explanation) notes << QStringLiteral("• ") + n;
    m_definition->setText(notes.join(QLatin1Char('\n')));
    const bool hasNotes = !notes.isEmpty();
    m_definitionTitle->setVisible(hasNotes);
    m_definition->setVisible(hasNotes);
    m_rule->setVisible(hasNotes);
    m_copy->setText(tr("Copy"));
    m_copy->setVisible(!r.translation.isEmpty());
    m_settings->hide();
    QString source = tr("Source: %1").arg(r.provider.isEmpty() ? tr("unknown") : r.provider);
    if (r.fromCache) source += tr(" (explained before)");
    m_source->setText(source);
    m_source->show();
    m_scroll->verticalScrollBar()->setValue(0);
    place();
}

void TranslationPopup::setHighlight(bool available, bool highlighted, const QColor& color)
{
    m_canHighlight = available;
    m_highlight->setText(highlighted ? tr("Remove Highlight") : tr("Highlight"));
    m_highlight->setIcon(icons::dot(color, highlighted ? m_theme.fg : QColor()));
    m_highlight->setToolTip(highlighted ? tr("Take the highlight away") : tr("Highlight these words in the color used last"));
    const bool show = available && !m_loading;
    if (m_highlight->isHidden() != show) return;
    m_highlight->setVisible(show);
    if (isVisible()) place();
}

void TranslationPopup::showSpeechProblem(const QString& text, bool canOpenSettings)
{
    if (!isVisible()) return;
    m_speechNote->setText(text);
    m_speechNote->show();
    m_speechSettings->setVisible(canOpenSettings);
    place();
}

int TranslationPopup::naturalHeight(int w)
{
    // Labels wrap to the width; ask the layouts how tall that makes the pop-up with all of its answer showing. Their
    // style sheets (font sizes) are applied first: measured before that, a wrapped meaning came out a line short (the
    // owner's report, 2026-11-23). The border takes room too: the text has the inside of it, not the whole width.
    ensurePolished();
    for (QWidget* c : findChildren<QWidget*>()) c->ensurePolished();
    m_bodyLay->invalidate();
    m_lay->invalidate();
    const int frame = 2 * frameWidth();
    const int inner = w - frame;
    const QMargins m = m_lay->contentsMargins();
    // The answer's part asks for no room (BodyScroll): this is everything else.
    const int chrome = m_lay->hasHeightForWidth() ? m_lay->heightForWidth(inner) : m_lay->sizeHint().height();
    const int bodyWidth = inner - m.left() - m.right();
    const int body = m_bodyLay->hasHeightForWidth() ? m_bodyLay->heightForWidth(bodyWidth) : m_bodyLay->sizeHint().height();
    return chrome + body + frame;
}

void TranslationPopup::place()
{
    slow::Mark mark("TranslationPopup::place");
    QWidget* p = parentWidget();
    if (!p) return;
    const int roomW = p->width() - 32, roomH = p->height() - 32;
    // Dragged at its edges while showing: as dragged, where dragged (until the next lookup). Else the width chosen
    // before (dragged, kept in the settings), or the usual 420 px.
    const bool held = m_held.isValid();
    int w = held                ? qMin(m_held.width(), p->width())
            : m_chosen.isValid() ? qMax(qMin(m_chosen.width(), roomW), qMin(m_grips->minimum.width(), roomW))
                                 : qMin(420, roomW);
    setFixedWidth(w);
    // Shown before it is measured: a hidden widget's new size reaches its children only once shown. Nothing is painted
    // before it is moved.
    if (!isVisible()) show();
    {
        // Ask Gemini and Highlight beside the word when they fit, else on the line below it.
        const QMargins m = m_lay->contentsMargins();
        const int available = w - m.left() - m.right() - 2 * frameWidth();
        int need = 0;
        if (!m_word->isHidden()) need += QFontMetrics(m_word->font()).horizontalAdvance(m_word->text());
        if (!m_detail->isHidden())
            need += (need ? m_head->spacing() : 0) + qMin(80, QFontMetrics(m_detail->font()).horizontalAdvance(m_detail->text()));
        // The read-aloud settings go with the speaker: there when it is, closed when it isn't.
        const bool voice = m_voiceOptions && !m_speak->isHidden();
        m_voiceButton->setVisible(voice);
        if (!voice && m_voiceOptions && !m_voiceOptions->isHidden()) {
            const QSignalBlocker block(m_voiceButton);
            m_voiceButton->setChecked(false);
            m_voiceOptions->hide();
        }
        if (!m_speak->isHidden()) need += m_head->spacing() + m_speak->width();
        if (voice) need += m_head->spacing() + m_voiceButton->width();
        m_headButtons->fit(m_head, m_head->indexOf(m_speak), m_belowHead, need, available);
    }
    if (held) {
        // While dragging (and after, until the next lookup): the size and place the mouse gave it.
        const int h = qMin(m_held.height(), p->height());
        setFixedHeight(h);
        m_lay->activate();
        move(qBound(0, m_held.x(), qMax(0, p->width() - w)), qBound(0, m_held.y(), qMax(0, p->height() - h)));
        show();
        raise();
        return;
    }
    // A long answer in a short window, with no width chosen: wider (up to 640 px) before it scrolls (an explanation in a
    // 640 px tall window lost its last line, 2026-11-24).
    if (!m_chosen.isValid())
        for (int wider = w + 110; naturalHeight(w) > roomH && wider <= qMin(640, roomW); wider += 110) {
            w = wider;
            setFixedWidth(w);
        }
    // As tall as the answer, at most the height chosen (a longer answer scrolls) and the window's.
    const int most = m_chosen.isValid() ? qMax(qMin(m_chosen.height(), roomH), qMin(m_grips->minimum.height(), roomH)) : roomH;
    int h = qMin(most, qMax(80, naturalHeight(w)));
    setFixedHeight(h);
    // Then checked as really laid out: the answer and each wrapped label around it; the pop-up grows when one needs
    // more room.
    for (int pass = 0; pass < 3 && h < most; ++pass) {
        m_lay->activate();
        int missing = qMax(0, m_body->heightForWidth(m_scroll->width()) - m_scroll->height());
        for (QLabel* l : {m_word, m_detail, m_speechNote, m_source})
            if (l->isVisibleTo(this) && l->wordWrap()) missing += qMax(0, l->heightForWidth(l->width()) - l->height());
        if (missing == 0) break;
        h = qMin(most, h + missing);
        setFixedHeight(h);
    }
    m_lay->activate();
    int x = qBound(16, m_anchor.center().x() - w / 2, qMax(16, p->width() - w - 16));
    int y = m_anchor.bottom() + 10;
    if (y + h > p->height() - 16) y = m_anchor.top() - h - 10;
    if (y < 16) y = qMax(16, p->height() - h - 16);
    move(x, y);
    show();
    raise();
}
