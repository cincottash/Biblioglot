#include "DictionaryPopup.h"

#include "SlowMoments.h"

#include "FlipAnimation.h"
#include "HeadButtons.h"
#include "Icons.h"
#include "ResizeGrips.h"

#include <QLocale>

#include "core/translate/DictionaryCardHtml.h"
#include "core/translate/LanguagePacks.h"

#include <QApplication>
#include <QClipboard>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QTimer>
#include <QPushButton>
#include <QScrollArea>
#include <QHash>
#include <QScrollBar>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>


DictionaryPopup::DictionaryPopup(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("DictCard"));
    setAttribute(Qt::WA_StyledBackground);
    setFocusPolicy(Qt::NoFocus);
    setProperty("testId", "dictionaryCard");
    auto* shadow = new QGraphicsDropShadowEffect(this);
    shadow->setBlurRadius(32);
    shadow->setOffset(0, 12);
    shadow->setColor(QColor(0, 0, 0, 90));
    setGraphicsEffect(shadow);

    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(20, 14, 20, 12);
    m_lay->setSpacing(6);

    // The title, and Highlight at the top right (the owner's request, 2026-11-24: as in the translation pop-up).
    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    m_title = new QLabel;
    m_title->setProperty("testId", "dcTitle");
    m_title->setWordWrap(true);
    head->addWidget(m_title, 1);
    // Ask Gemini beside Highlight, in the same look (the owner's request, 2026-11-28).
    m_highlight = HeadButtons::button(tr("Highlight"), "dcHighlight");
    m_askGemini = HeadButtons::button(tr("Ask Gemini"), "dcAskGemini");
    m_askGemini->setIcon(icons::sparkle());
    m_askGemini->setToolTip(tr("Translate this again with Gemini (Gemini is otherwise kept for Explain This Sentence)"));
    m_headButtons = new HeadButtons;
    m_headButtons->add(m_askGemini);
    m_headButtons->add(m_highlight);
    m_headButtons->hide();
    head->addWidget(m_headButtons, 0, Qt::AlignTop | Qt::AlignRight);
    m_head = head;
    // Hear Pronunciation beside Highlight, as in the translation pop-up (the word's card took its place for words).
    m_speak = new QToolButton;
    m_speak->setObjectName(QStringLiteral("Icon"));
    m_speak->setFixedSize(32, 32);
    m_speak->setIconSize(QSize(18, 18));
    m_speak->setToolTip(tr("Hear Pronunciation"));
    m_speak->setCursor(Qt::PointingHandCursor);
    m_speak->setFocusPolicy(Qt::NoFocus);
    m_speak->setProperty("testId", "dcSpeak");
    m_speak->hide();
    head->addWidget(m_speak, 0, Qt::AlignTop);
    // Beside the speaker: its settings (speed, volume, voice), opened inside the card (the owner's request, 2026-12-06).
    m_voiceButton = new QToolButton;
    m_voiceButton->setObjectName(QStringLiteral("Icon"));
    m_voiceButton->setFixedSize(32, 32);
    m_voiceButton->setIconSize(QSize(18, 18));
    m_voiceButton->setCheckable(true);
    m_voiceButton->setToolTip(tr("Read Aloud Settings"));
    m_voiceButton->setCursor(Qt::PointingHandCursor);
    m_voiceButton->setFocusPolicy(Qt::NoFocus);
    m_voiceButton->setProperty("testId", "dcVoiceOptions");
    m_voiceButton->hide();
    head->addWidget(m_voiceButton, 0, Qt::AlignTop);
    // A long title leaves no room beside it: the buttons go on a line of their own just below.
    m_belowHead = new QHBoxLayout;
    m_belowHead->setContentsMargins(0, 0, 0, 0);
    m_belowHead->addStretch(1);
    auto* top = new QVBoxLayout;
    top->setSpacing(6);
    top->addLayout(head);
    top->addLayout(m_belowHead);
    m_lay->addLayout(top);
    m_speechNote = new QLabel;
    m_speechNote->setObjectName(QStringLiteral("Muted"));
    m_speechNote->setProperty("testId", "dcSpeechNote");
    m_speechNote->setWordWrap(true);
    m_speechNote->setStyleSheet(QStringLiteral("font-size: 12px;"));
    m_speechNote->hide();
    m_lay->addWidget(m_speechNote);
    m_speechSettings = new QPushButton(tr("Open Speech Settings"));
    m_speechSettings->setObjectName(QStringLiteral("Link"));
    m_speechSettings->setFocusPolicy(Qt::NoFocus);
    m_speechSettings->setCursor(Qt::PointingHandCursor);
    m_speechSettings->setProperty("testId", "dcSpeechSettings");
    m_speechSettings->hide();
    m_lay->addWidget(m_speechSettings, 0, Qt::AlignLeft);
    connect(m_speechSettings, &QPushButton::clicked, this, &DictionaryPopup::speechSettingsRequested);
    connect(m_speak, &QToolButton::clicked, this, [this] { emit speakRequested(m_speakText, m_speakLanguage); });
    connect(m_voiceButton, &QToolButton::toggled, this, [this](bool on) {
        if (!m_voiceOptions) return;
        if (on) emit voiceOptionsShown();
        m_voiceOptions->setVisible(on);
        if (isVisible()) place();
    });

    // Back to the card a word was looked up from (lookUpRequested).
    m_back = new QPushButton;
    m_back->setObjectName(QStringLiteral("Link"));
    m_back->setFocusPolicy(Qt::NoFocus);
    m_back->setCursor(Qt::PointingHandCursor);
    m_back->setProperty("testId", "dcBack");
    m_back->hide();
    m_lay->addWidget(m_back, 0, Qt::AlignLeft);
    connect(m_back, &QPushButton::clicked, this, &DictionaryPopup::goBack);

    // A word of the entry, right-click > Look Up: that word's card (the owner's request, 2026-12-15: a word of a
    // Spanish definition one didn't know, "I want to get used to looking up words in the spanish dictionary"). As on
    // the page (the owner's request, 2026-12-16): a double-click only selects a word, and a right-click selects the word
    // under the pointer for its menu; before, a double-click looked the word up at once.
    m_body = new QLabel;
    m_body->setProperty("testId", "dcBody");
    m_body->setWordWrap(true);
    m_body->setTextFormat(Qt::RichText);
    m_body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_body->setFocusPolicy(Qt::NoFocus);
    m_body->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_body->setToolTip(tr("Right-click a word to look it up"));
    m_body->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_body, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        menuAt(at)->popup(m_body->mapToGlobal(at));
    });
    m_scroll = new QScrollArea;
    m_scroll->setWidget(m_body);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_body->setAutoFillBackground(false);
    m_lay->addWidget(m_scroll, 1);

    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(0, 4, 0, 0);
    auto link = [](const QString& text, const char* id) {
        auto* b = new QPushButton(text);
        b->setObjectName(QStringLiteral("Link"));
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        b->setProperty("testId", id);
        return b;
    };
    m_full = link(tr("Full Definition"), "dcFull");
    m_full->setToolTip(tr("The whole entry on Wiktionary, in your browser"));
    m_translate = link(tr("Translate"), "dcTranslate");
    m_translate->setToolTip(tr("The translation pop-up for this word"));
    m_getDefinitions = link(tr("Get Definitions…"), "dcGetDefinitions");
    m_getDefinitions->setToolTip(tr("A dictionary of definitions in the book's language is an optional download in Settings"));
    actions->addWidget(m_full);
    actions->addWidget(m_translate);
    actions->addWidget(m_getDefinitions);
    actions->addStretch(1);
    m_flip = new QPushButton;
    m_flip->setFocusPolicy(Qt::NoFocus);
    m_flip->setCursor(Qt::PointingHandCursor);
    m_flip->setProperty("testId", "dcFlip");
    m_flip->hide();
    actions->addWidget(m_flip);
    m_lay->addLayout(actions);
    m_source = new QLabel;
    m_source->setObjectName(QStringLiteral("Muted"));
    m_source->setProperty("testId", "dcSource");
    m_source->setWordWrap(true);
    m_source->setStyleSheet(QStringLiteral("font-size: 11px;"));
    m_lay->addWidget(m_source);

    connect(m_full, &QPushButton::clicked, this, [this] { emit fullDefinitionRequested(m_url); });
    connect(m_askGemini, &QPushButton::clicked, this, [this] {
        hide();
        emit askGeminiRequested();
    });
    connect(m_translate, &QPushButton::clicked, this, [this] {
        hide();
        emit translateRequested();
    });
    connect(m_highlight, &QPushButton::clicked, this, &DictionaryPopup::highlightRequested);
    connect(m_flip, &QPushButton::clicked, this, &DictionaryPopup::flipSide);
    connect(m_getDefinitions, &QPushButton::clicked, this, [this] {
        hide();
        emit settingsRequested();
    });
    // Its edges and corner, dragged to make it bigger or smaller (the owner's request, 2026-12-10, as the translation
    // pop-up's); the size is kept for the next cards (the reader saves it).
    m_grips = new PopupGrips(this, "dcResize");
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

void DictionaryPopup::setChosenSize(const QSize& s)
{
    m_chosen = s.isValid() && !s.isEmpty() ? s : QSize();
    m_held = QRect();
    if (isVisible()) place();
}

void DictionaryPopup::wheelEvent(QWheelEvent* e) { keepPopupWheel(e, m_scroll); }

void DictionaryPopup::setTheme(const Theme& t)
{
    m_theme = t;
    // The page's own colors, as a dictionary page beside the book.
    setStyleSheet(QStringLiteral("#DictCard { background: %1; border: 1px solid %2; border-radius: 10px; }")
                      .arg(t.bg.name(), t.line.name()));
    m_title->setStyleSheet(QStringLiteral("color: %1; font-size: 11px; letter-spacing: 1px;").arg(t.muted.name()));
    m_speak->setIcon(icons::icon("speaker", t.fg));
    m_voiceButton->setIcon(icons::icon("tune", t.fg));
    m_grips->setColor(t.muted);
    colorPopupScrollBar(m_scroll, t.muted);
    if (!m_card.isEmpty()) {
        m_html = toHtml(m_card, m_theme);
        m_body->setText(m_html);
    }
}

void DictionaryPopup::setVoiceOptions(QWidget* options)
{
    m_voiceOptions = options;
    options->hide();
    m_lay->insertWidget(m_lay->indexOf(m_speechNote), options);
}

void DictionaryPopup::setSpeech(const QString& text, const QString& language)
{
    m_speakText = text.trimmed();
    m_speakLanguage = language;
#ifdef HAVE_TEXT_TO_SPEECH
    m_speak->setVisible(!m_speakText.isEmpty());
#endif
    m_speechNote->hide();
    m_speechSettings->hide();
}

void DictionaryPopup::showSpeechProblem(const QString& text, bool canOpenSettings)
{
    if (!isVisible()) return;
    m_speechNote->setText(text);
    m_speechNote->show();
    m_speechSettings->setVisible(canOpenSettings);
    place();
}

namespace {

// The part of speech as Gemini and LM Studio give it ("noun, masculine", "verb, preterite"), in Spanish for the
// Spanish side; empty when a word of it isn't known (never half English).
QString spanishPartOfSpeech(const QString& english)
{
    static const QHash<QString, QString> words = {
        {"noun", "sustantivo"}, {"verb", "verbo"}, {"adjective", "adjetivo"}, {"adverb", "adverbio"}, {"pronoun", "pronombre"},
        {"preposition", "preposición"}, {"conjunction", "conjunción"}, {"interjection", "interjección"}, {"article", "artículo"},
        {"determiner", "determinante"}, {"numeral", "numeral"}, {"masculine", "masculino"}, {"feminine", "femenino"},
        {"neuter", "neutro"}, {"plural", "plural"}, {"singular", "singular"}, {"preterite", "pretérito"}, {"imperfect", "imperfecto"},
        {"present", "presente"}, {"future", "futuro"}, {"conditional", "condicional"}, {"subjunctive", "subjuntivo"},
        {"indicative", "indicativo"}, {"imperative", "imperativo"}, {"infinitive", "infinitivo"}, {"participle", "participio"},
        {"gerund", "gerundio"}, {"past", "pasado"}, {"reflexive", "reflexivo"}, {"transitive", "transitivo"},
        {"intransitive", "intransitivo"}, {"pronominal", "pronominal"}, {"diminutive", "diminutivo"}, {"augmentative", "aumentativo"},
        {"proper", "propio"}, {"phrase", "locución"}, {"idiom", "modismo"}, {"expression", "expresión"}, {"first", "primera"},
        {"second", "segunda"}, {"third", "tercera"}, {"person", "persona"}, {"tense", "tiempo"}, {"form", "forma"},
        {"perfect", "perfecto"}, {"pluperfect", "pluscuamperfecto"}, {"simple", "simple"}, {"and", "y"}, {"or", "o"}};
    const QString rest = english.toLower();
    QString result;
    int i = 0;
    while (i < rest.size()) {
        if (rest[i].isLetter() || rest[i] == QLatin1Char('-')) {
            int j = i;
            while (j < rest.size() && (rest[j].isLetter() || rest[j] == QLatin1Char('-'))) ++j;
            const auto it = words.constFind(rest.mid(i, j - i));
            if (it == words.constEnd()) return {};
            result += it.value();
            i = j;
        } else {
            result += rest[i];
            ++i;
        }
    }
    return result.trimmed();
}

}  // namespace

core::DictionaryCard DictionaryPopup::cardFromResult(const core::TranslationResult& r, bool bookSide, const QString& bookLanguage)
{
    core::DictionaryCard c;
    c.text = r.text.trimmed();
    core::DictionaryHeadword w;
    w.word = r.lemma.isEmpty() ? c.text : r.lemma;
    if (!r.lemma.isEmpty()) w.formOf = c.text;   // "a form of “tener”."
    core::DictionaryEntry e;
    if (bookSide) {
        if (r.definition.trimmed().isEmpty()) return {};
        // The part of speech comes in the reader's language: put into Spanish for a Spanish book, else left out.
        e.partOfSpeech = bookLanguage == QLatin1String("es") ? spanishPartOfSpeech(r.partOfSpeech) : QString();
        if (!r.lemma.isEmpty()) {
            w.formOf.clear();   // the form's name in the book's language isn't known: the headword alone
            if (bookLanguage == QLatin1String("es") || bookLanguage == QLatin1String("en")) {
                w.formOf = c.text;
                w.formNote = bookLanguage == QLatin1String("es") ? QStringLiteral("forma de %1").arg(r.lemma)
                                                                 : QStringLiteral("a form of %1").arg(r.lemma);
            }
        }
        e.senses << core::DictionarySense{r.definition.trimmed(), {}, {}};
    } else {
        if (r.translation.trimmed().isEmpty()) return {};
        e.partOfSpeech = r.partOfSpeech;
        e.senses << core::DictionarySense{r.translation.trimmed(), {}, {}};
        for (const QString& a : r.alternatives) e.senses << core::DictionarySense{a, {}, {}};
    }
    w.entries << e;
    c.headwords << w;
    return c;
}

QString DictionaryPopup::toHtml(const core::DictionaryCard& card, const Theme& t)
{
    return core::dictionaryCardHtml(card, t.fg, t.muted, t.line);
}

QMenu* DictionaryPopup::menuAt(const QPoint& at)
{
    // The label selects the word under a double-click itself: one is sent to it at the pointer. A pointer inside the
    // selection keeps the selection (its menu is for all of it).
    const int before = m_body->hasSelectedText() ? m_body->selectionStart() : -1;
    const int length = int(m_body->selectedText().size());
    const QPointF local(at);
    const QPointF global(m_body->mapToGlobal(at));
    QMouseEvent press(QEvent::MouseButtonDblClick, local, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(m_body, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, local, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(m_body, &release);
    const int now = m_body->hasSelectedText() ? m_body->selectionStart() : -1;
    if (before >= 0 && length > 0 && (now < 0 || (now >= before && now < before + length))) m_body->setSelection(before, length);
    return bodyMenu();
}

QMenu* DictionaryPopup::bodyMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setProperty("testId", "dcBodyMenu");
    const QString w = m_body->selectedText().simplified();
    bool letter = false;
    for (const QChar c : w) letter = letter || c.isLetter();
    const bool word = !w.isEmpty() && letter && w.split(QLatin1Char(' ')).size() <= 4;
    QAction* look = menu->addAction(word ? tr("Look Up “%1”").arg(w) : tr("Look Up"), this, &DictionaryPopup::lookUpBodySelection);
    look->setProperty("testId", "dcLookUp");
    look->setEnabled(word);
    if (!word) look->setToolTip(tr("Select a word of the entry first (a double-click selects one)."));
    menu->setToolTipsVisible(true);
    QAction* copy = menu->addAction(tr("Copy"), this, [w] { QApplication::clipboard()->setText(w); });
    copy->setProperty("testId", "dcCopy");
    copy->setEnabled(!w.isEmpty());
    return menu;
}

QString DictionaryPopup::language() const
{
    if (m_twoSides) return m_sides[m_front ? 0 : 1].language;
    return m_single.language.isEmpty() ? m_speakLanguage : m_single.language;
}

QString DictionaryPopup::headword() const
{
    if (!m_card.headwords.isEmpty() && !m_card.headwords.first().word.isEmpty()) return m_card.headwords.first().word;
    return m_speakText;
}

DictionaryPopup::Snapshot DictionaryPopup::snapshot() const
{
    Snapshot s;
    s.twoSides = m_twoSides;
    s.front = m_front;
    s.sides[0] = m_sides[0];
    s.sides[1] = m_sides[1];
    s.single = m_single;
    s.speakText = m_speakText;
    s.speakLanguage = m_speakLanguage;
    s.translateLink = m_translateLink;
    s.gemini = m_geminiMode;
    s.geminiOriginal = m_geminiOriginal;
    s.back = m_backWord;
    return s;
}

void DictionaryPopup::restore(const Snapshot& s)
{
    m_translateLink = s.translateLink;
    m_geminiMode = s.gemini;
    m_geminiOriginal = s.geminiOriginal;
    setSpeech(s.speakText, s.speakLanguage);
    setBack(s.back);
    if (s.twoSides) {
        showSides(s.sides[0], s.sides[1], m_anchor);
        if (!s.front) {
            m_front = false;
            showSide(m_sides[1]);
        }
    } else {
        showCard(s.single.card, s.single.title, s.single.source, s.single.fullDefinition, m_anchor, s.single.offerDefinitions);
        m_single.language = s.single.language;
    }
}

void DictionaryPopup::setBack(const QString& word)
{
    m_backWord = word;
    m_back->setText(QStringLiteral("‹ ") + tr("Back to %1").arg(word));
    m_back->setVisible(!word.isEmpty());
}

QString DictionaryPopup::notice() const { return m_speechNote->isVisibleTo(this) ? m_speechNote->text() : QString(); }

void DictionaryPopup::showNotice(const QString& text)
{
    if (!isVisible()) return;
    m_speechNote->setText(text);
    m_speechNote->show();
    m_speechSettings->hide();
    place();
}

void DictionaryPopup::lookUpBodySelection()
{
    // The words selected in the entry (a double-click selects one): up to four, with a letter.
    const QString w = m_body->selectedText().simplified();
    bool letter = false;
    for (const QChar c : w) letter = letter || c.isLetter();
    if (w.isEmpty() || !letter || w.split(QLatin1Char(' ')).size() > 4) return;
    lookUpWord(w, language());
}

bool DictionaryPopup::lookUpWord(const QString& word, const QString& lang)
{
    if (!m_finder || word.trimmed().isEmpty()) return false;
    const Snapshot before = snapshot();
    const QString from = headword();
    // Not the page's words: nothing to translate or highlight there.
    m_translateLink = false;
    m_geminiMode = GeminiButton::Hidden;
    setSpeech(word, lang);
    const QString error = m_finder(word.trimmed(), lang, m_anchor);
    if (!error.isEmpty()) {
        restore(before);
        showNotice(error);
        return false;
    }
    m_trail << before;
    setBack(from);
    setHighlight(false, false, QColor());
    emit wordLookedUp(word.trimmed(), lang);
    return true;
}

void DictionaryPopup::goBack()
{
    if (m_trail.isEmpty()) return;
    restore(m_trail.takeLast());
    emit cameBack(m_trail.isEmpty());
}

void DictionaryPopup::clearTrail()
{
    m_trail.clear();
    setBack(QString());
}

void DictionaryPopup::showCard(const core::DictionaryCard& card, const QString& title, const QString& source,
                               const QUrl& fullDefinition, const QRect& anchor, bool offerDefinitions)
{
    m_twoSides = false;
    m_flip->hide();
    m_single = Side{card, title, source, fullDefinition, QString(), QString(), offerDefinitions};
    m_speechNote->hide();
    m_card = card;
    m_url = fullDefinition;
    m_anchor = anchor;
    m_held = QRect();   // another word: the size chosen, beside it
    m_title->setText(title.toUpper());
    m_html = toHtml(card, m_theme);
    m_body->setText(m_html);
    m_full->setVisible(m_url.isValid());
    m_translate->setVisible(m_translateLink);
    HeadButtons::setGemini(m_askGemini, m_geminiMode, m_geminiOriginal, m_theme.fg);
    m_getDefinitions->setVisible(offerDefinitions);
    m_source->setText(source);
    m_source->setVisible(!source.isEmpty());
    m_scroll->verticalScrollBar()->setValue(0);
    place();
}

void DictionaryPopup::showSides(const Side& front, const Side& back, const QRect& anchor)
{
    slow::Mark mark("DictionaryPopup::showSides");
    m_sides[0] = front;
    m_sides[1] = back;
    m_front = true;
    m_anchor = anchor;
    m_held = QRect();
    m_twoSides = true;
    m_speechNote->hide();
    showSide(m_sides[0]);
    m_scroll->verticalScrollBar()->setValue(0);
    place();
}

void DictionaryPopup::showSide(const Side& s)
{
    m_card = s.card;
    m_url = s.fullDefinition;
    m_title->setText(s.title.toUpper());
    // A side with nothing on it says why (and offers the download where there is one).
    m_html = s.card.isEmpty() ? QStringLiteral("<p style=\"color: %1;\">%2</p>").arg(m_theme.muted.name(), s.missing.toHtmlEscaped())
                              : toHtml(s.card, m_theme);
    m_body->setText(m_html);
    m_full->setVisible(m_url.isValid());
    m_translate->setVisible(m_translateLink);
    HeadButtons::setGemini(m_askGemini, m_geminiMode, m_geminiOriginal, m_theme.fg);
    m_getDefinitions->setVisible(s.card.isEmpty() && s.offerDefinitions);
    m_source->setText(s.source);
    m_source->setVisible(!s.source.isEmpty());
    // The button names the other side's language, in the reader's language.
    const Side& other = m_sides[m_front ? 1 : 0];
    const QString name = core::languages::displayName(other.language);
    m_flip->setText(tr("Flip to %1").arg(name));
    m_flip->setToolTip(tr("Turn the card over: the %1").arg(other.title));
    m_flip->show();
}

void DictionaryPopup::flipSide()
{
    if (!m_twoSides) return;
    flip::turn(this, [this] {
        m_front = !m_front;
        showSide(m_sides[m_front ? 0 : 1]);
        m_scroll->verticalScrollBar()->setValue(0);
        place();
    }, m_theme.bg, 10);
}

void DictionaryPopup::setHighlight(bool available, bool highlighted, const QColor& color)
{
    m_highlight->setText(highlighted ? tr("Remove Highlight") : tr("Highlight"));
    m_highlight->setIcon(icons::dot(color, highlighted ? m_theme.fg : QColor()));
    m_highlight->setToolTip(highlighted ? tr("Take the highlight away") : tr("Highlight this word in the color used last"));
    if (m_highlight->isHidden() != available) return;
    m_highlight->setVisible(available);
    if (isVisible()) place();
}

void DictionaryPopup::place()
{
    slow::Mark mark("DictionaryPopup::place");
    QWidget* p = parentWidget();
    if (!p) return;
    const int roomW = p->width() - 32, roomH = p->height() - 32;
    // Dragged at its edges while showing: as dragged, where dragged (until the next card). Else the width chosen before
    // (dragged, kept in the settings), or the usual 460 px.
    const bool held = m_held.isValid();
    const int w = held                ? qMin(m_held.width(), p->width())
                  : m_chosen.isValid() ? qMax(qMin(m_chosen.width(), roomW), qMin(m_grips->minimum.width(), roomW))
                                       : qMin(460, roomW);
    setFixedWidth(w);
    {
        // Ask Gemini and Highlight beside the title when they fit beside its longest word, else on the line below.
        m_title->ensurePolished();
        const QFontMetrics fm(m_title->font());
        int need = 0;
        for (const QString& part : m_title->text().split(QLatin1Char(' '), Qt::SkipEmptyParts)) need = qMax(need, fm.horizontalAdvance(part));
        need = qMax(need, qMin(140, fm.horizontalAdvance(m_title->text())));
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
        m_headButtons->fit(m_head, m_head->indexOf(m_speak), m_belowHead, need, w - 40 - 2 * frameWidth());
    }
    // Shown before it is measured: a hidden widget's new size reaches its children only once shown, so the first
    // card's measures were stale (too tall, then cut short, 2026-11-25). Nothing is painted before it is moved.
    if (!isVisible()) show();
    if (held) {
        const int h = qMin(m_held.height(), p->height());
        setFixedHeight(h);
        m_lay->activate();
        move(qBound(0, m_held.x(), qMax(0, p->width() - w)), qBound(0, m_held.y(), qMax(0, p->height() - h)));
        raise();
        return;
    }
    // As tall as the entry needs, up to two thirds of the page or the height chosen (then it scrolls).
    const int bodyWidth = w - 40 - m_scroll->verticalScrollBar()->sizeHint().width();
    // The label's own estimate runs short for rich text: lay the text out as the label will.
    QTextDocument doc;
    doc.setDefaultFont(m_body->font());
    doc.setDocumentMargin(0);
    doc.setHtml(m_html);
    doc.setTextWidth(bodyWidth);
    const int bodyHeight = qCeil(doc.size().height()) + 8;
    m_lay->activate();
    const int chrome = m_lay->contentsMargins().top() + m_lay->contentsMargins().bottom() + m_title->sizeHint().height() +
                       (m_headButtons->isBelow() && !m_headButtons->isHidden() ? m_headButtons->sizeHint().height() + 6 : 0) +
                       m_full->sizeHint().height() + (m_source->isVisible() ? m_source->heightForWidth(w - 40) : 0) + 4 * m_lay->spacing() + 8 +
                       (m_speechNote->isVisibleTo(this) ? m_speechNote->heightForWidth(w - 40) + m_lay->spacing() : 0) +
                       (m_speechSettings->isVisibleTo(this) ? m_speechSettings->sizeHint().height() + m_lay->spacing() : 0) +
                       (m_voiceOptions && m_voiceOptions->isVisibleTo(this) ? m_voiceOptions->sizeHint().height() + m_lay->spacing() : 0);
    const int cap = m_chosen.isValid() ? qMax(qMin(m_chosen.height(), roomH), qMin(m_grips->minimum.height(), roomH))
                                       : qMin(qMax(160, p->height() * 2 / 3), roomH);
    const int least = qMin(120, cap);
    int h = qMax(least, qMin(cap, chrome + bodyHeight + 4 + 2 * frameWidth()));
    setFixedHeight(h);
    // The estimate of the rest can run long (the first card shown had a hand's width of empty space and covered the
    // word, 2026-11-25): as really laid out, the entry gets what it needs and no more.
    m_lay->activate();
    if (const int slack = m_scroll->viewport()->height() - bodyHeight; slack > 16) {
        h = qMax(least, h - slack + 12);   // a little to spare: the label lays rich text out a few pixels taller
        setFixedHeight(h);
    }
    // As really laid out: while the entry still scrolls and there is room, the card grows by what is hidden.
    for (int pass = 0; pass < 3 && h < cap; ++pass) {
        m_lay->activate();
        m_scroll->widget()->adjustSize();
        const int hidden = m_scroll->verticalScrollBar()->maximum();
        int missing = hidden;
        for (QLabel* l : {m_title, m_source, m_speechNote})
            if (l->isVisibleTo(this)) missing += qMax(0, l->heightForWidth(l->width()) - l->height());
        if (missing <= 0) break;
        h = qMin(cap, h + missing);
        setFixedHeight(h);
    }
    int x = qBound(16, m_anchor.center().x() - w / 2, qMax(16, p->width() - w - 16));
    int y = m_anchor.bottom() + 10;
    if (y + height() > p->height() - 16) y = m_anchor.top() - height() - 10;
    if (y < 16) y = qMax(16, p->height() - height() - 16);
    move(x, y);
    show();
    raise();
}
