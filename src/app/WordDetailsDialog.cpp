#include "WordDetailsDialog.h"

#include "core/services/WordLog.h"
#include "core/translate/LanguagePacks.h"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString countText(int n, const QString& one, const QString& many) { return n == 1 ? one : many.arg(QLocale().toString(n)); }

}  // namespace

WordDetailsDialog::WordDetailsDialog(core::WordLog* log, bool interactive, QWidget* parent)
    : QDialog(parent), m_log(log), m_interactive(interactive)
{
    setProperty("testId", "wordDetails");
    setWindowTitle(tr("Word Details"));
    resize(640, 760);
    setMinimumSize(420, 360);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 12);
    outer->setSpacing(8);
    // Hear and Star at the top right, by the word (all seven buttons in one row cut the Spanish labels short).
    auto* top = new QHBoxLayout;
    top->setContentsMargins(20, 12, 20, 0);
    top->setSpacing(8);
    top->addStretch(1);
    outer->addLayout(top);
    // Everything about the word, in a part that scrolls; the actions stay below it.
    m_scroll = new QScrollArea;
    m_scroll->setProperty("testId", "wdScroll");
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    outer->addWidget(m_scroll, 1);
    m_status = new QLabel;
    m_status->setObjectName(QStringLiteral("Muted"));
    m_status->setProperty("testId", "wdStatus");
    m_status->setWordWrap(true);
    m_status->setContentsMargins(20, 0, 20, 0);
    m_status->hide();
    outer->addWidget(m_status);
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(20, 0, 20, 0);
    buttons->setSpacing(8);
    // Each button in one row only (one moved from a row to another kept its room in the first).
    auto button = [&](const QString& label, const char* id, const QString& tip = QString(), QBoxLayout* row = nullptr) {
        auto* b = new QPushButton(label);
        b->setProperty("testId", id);
        b->setAutoDefault(false);
        if (!tip.isEmpty()) b->setToolTip(tip);
        (row ? row : buttons)->addWidget(b);
        return b;
    };
    m_hear = button(tr("Hear"), "wdHear", tr("Hear the word read aloud"), top);
    m_star = button(tr("Star"), "wdStar", QString(), top);
    QPushButton* change = button(tr("Change Meaning…"), "wdChangeMeaning",
                                 tr("Type a meaning, or choose one from your Word List, the dictionaries or the translation engines."));
    QPushButton* copy = button(tr("Copy"), "wdCopy", tr("Copy the word and its meaning"));
    QPushButton* again = button(tr("Start Over"), "wdStartOver", tr("The word's cards become new again."));
    QPushButton* del = button(tr("Delete…"), "wdDelete");
    buttons->addStretch(1);
    QPushButton* closeButton = button(tr("Close"), "wdClose");
    outer->addLayout(buttons);

    connect(m_hear, &QPushButton::clicked, this, [this] {
        const core::WordEntry w = m_log->word(m_id);
        if (w.id) emit speakRequested(w.text, w.language.isEmpty() ? QStringLiteral("es") : w.language);
    });
    connect(m_star, &QPushButton::clicked, this, [this] {
        core::WordEntry w = m_log->word(m_id);
        if (!w.id) return;
        w.starred = !w.starred;
        m_log->update(w);
        emit wordsChanged();
        fill();
    });
    connect(change, &QPushButton::clicked, this, [this] { emit changeMeaningRequested(m_id); });
    connect(copy, &QPushButton::clicked, this, [this] {
        const core::WordEntry w = m_log->word(m_id);
        if (!w.id) return;
        QApplication::clipboard()->setText(w.text + QLatin1Char('\t') + w.translation);
        m_status->setText(tr("Copied."));
        m_status->show();
    });
    connect(again, &QPushButton::clicked, this, [this] {
        m_log->resetCards(m_id);
        emit wordsChanged();
        m_status->setText(tr("The word's cards are new again."));
        m_status->show();
    });
    connect(del, &QPushButton::clicked, this, [this] {
        const core::WordEntry w = m_log->word(m_id);
        if (!w.id) return;
        if (m_interactive &&
            QMessageBox::question(this, tr("Delete Word"), tr("Delete «%1» from the word log? Its practice history goes too.").arg(w.text)) !=
                QMessageBox::Yes)
            return;
        m_log->remove(m_id);
        m_id = 0;
        emit wordsChanged();
        close();
    });
    connect(closeButton, &QPushButton::clicked, this, &QDialog::close);
}

QString WordDetailsDialog::sentenceWithWord(const QString& sentence, const QStringList& forms)
{
    return core::sentenceWithWordHtml(sentence, forms);   // the phone's Word Details uses the same
}

void WordDetailsDialog::showWord(int wordId)
{
    m_id = wordId;
    m_status->hide();
    fill();
    if (!m_id) return;
    show();
    raise();
    activateWindow();
}

void WordDetailsDialog::refresh()
{
    if (m_id && isVisible()) fill();
}

QLabel* WordDetailsDialog::text(const QString& s, const char* testId, const char* style, bool rich)
{
    auto* l = new QLabel;
    l->setWordWrap(true);
    l->setTextFormat(rich ? Qt::RichText : Qt::PlainText);
    l->setText(s);
    l->setProperty("testId", testId);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (style) l->setStyleSheet(QString::fromLatin1(style));
    m_lay->addWidget(l);
    return l;
}

void WordDetailsDialog::fill()
{
    const core::WordEntry w = m_id ? m_log->word(m_id) : core::WordEntry();
    if (!w.id) {
        // Gone (deleted here or elsewhere): nothing to show.
        m_id = 0;
        close();
        return;
    }
    setWindowTitle(QStringLiteral("%1 — %2").arg(tr("Word Details"), w.text));
    // A new page each time: the word's data may have changed anywhere.
    if (QWidget* old = m_scroll->takeWidget()) old->deleteLater();
    m_body = new QWidget;
    m_lay = new QVBoxLayout(m_body);
    m_lay->setContentsMargins(20, 0, 20, 12);
    m_lay->setSpacing(6);
    auto title = [this](const QString& s, const char* id) {
        QLabel* l = text(s, id);
        l->setObjectName(QStringLiteral("PanelTitle"));
        l->setStyleSheet(QStringLiteral("padding: 12px 0 2px 0;"));   // the panels' padding, without its left inset
        return l;
    };
    auto muted = [](QLabel* l) {
        l->setObjectName(QStringLiteral("Muted"));
        return l;
    };

    // The word: as read, its dictionary form, its part of speech and language.
    QLabel* word = text(w.text, "wdWord", "font-family: 'Literata'; font-size: 26px; font-weight: 600;");
    word->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QStringList detail;
    if (!w.lemma.isEmpty() && w.lemma.compare(w.text, Qt::CaseInsensitive) != 0) detail << tr("Dictionary form: %1").arg(w.lemma);
    if (!w.partOfSpeech.isEmpty()) detail << w.partOfSpeech;
    detail << core::languages::displayName(w.language.isEmpty() ? QStringLiteral("es") : w.language);
    if (w.starred) detail << tr("★ Starred");
    muted(text(detail.join(QStringLiteral(" · ")), "wdDetail"));

    // Its meanings: the one shown (the flashcard's), then the others.
    title(tr("MEANING"), "wdMeaningTitle");
    if (w.translation.trimmed().isEmpty()) muted(text(tr("No meaning yet: Change Meaning… gives it one."), "wdMeaning"));
    else text(w.translation, "wdMeaning", "font-size: 18px;");
    if (w.edited) muted(text(tr("Chosen by hand."), "wdChosen"));
    if (!w.alternatives.isEmpty()) {
        title(countText(int(w.alternatives.size()), tr("1 OTHER MEANING"), tr("%1 OTHER MEANINGS")), "wdOthersTitle");
        QStringList lines;
        for (const QString& a : w.alternatives) lines << QStringLiteral("• ") + a;
        text(lines.join(QLatin1Char('\n')), "wdOthers");
    }
    if (!w.definition.trimmed().isEmpty()) {
        title(tr("DEFINITION"), "wdDefinitionTitle");
        text(w.definition, "wdDefinition");
    }
    if (!w.note.trimmed().isEmpty() || !w.userNote.trimmed().isEmpty()) {
        title(tr("NOTES"), "wdNotesTitle");
        if (!w.note.trimmed().isEmpty()) text(w.note, "wdNote");
        if (!w.userNote.trimmed().isEmpty()) text(tr("Your note: %1").arg(w.userNote), "wdUserNote");
    }

    // Every place it was read in, book by book (the latest first): the whole sentence, what it means there, the
    // sentence in the reader's language, and a way there.
    const QList<core::WordSeenAt> places = m_log->places(w.id);
    QStringList books;
    for (const core::WordSeenAt& p : places)
        if (!books.contains(p.bookTitle)) books << p.bookTitle;
    title(tr("IN CONTEXT"), "wdContextTitle");
    if (places.isEmpty())
        muted(text(tr("No place in a book was kept for this word."), "wdPlacesCount"));
    else
        muted(text(tr("Read in %1, in %2.")
                       .arg(countText(int(places.size()), tr("1 place"), tr("%1 places")),
                            countText(int(books.size()), tr("1 book"), tr("%1 books"))),
                   "wdPlacesCount"));
    int notAsked = 0, counted = 0;
    for (const core::WordSeenAt& p : places) {
        notAsked += p.contextChecked.isEmpty() && p.meaning.isEmpty() ? 1 : 0;
        counted += p.times;
    }
    // Looked up before every place was kept (2026-12-08): those lookups' places are unknown.
    if (!places.isEmpty() && counted < w.lookups) muted(text(tr("Earlier lookups: no place kept."), "wdEarlier"));
    if (notAsked > 0)
        muted(text(tr("Redefine in Context (under the Word List) finds what the word means in the sentences not asked yet."),
                   "wdContextNote"));
    const QStringList forms{w.text, w.lemma};
    auto placeCard = [&](const QString& where, const QString& sentence, const QString& meaning, const QString& pos,
                         const QString& translation, bool asked, const core::WordSeenAt* p) {
        auto* card = new QFrame;
        card->setObjectName(QStringLiteral("Pop"));
        card->setProperty("testId", p ? "wdPlace" : "wdOwnSentence");
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(14, 10, 14, 10);
        lay->setSpacing(4);
        QVBoxLayout* outerLay = m_lay;
        m_lay = lay;
        if (!where.isEmpty()) muted(text(where, "wdPlaceWhere"))->setStyleSheet(QStringLiteral("font-size: 12px;"));
        if (sentence.trimmed().isEmpty())
            muted(text(tr("No sentence was kept for this place."), "wdPlaceSentence"));
        else
            text(sentenceWithWord(sentence, forms), "wdPlaceSentence", "font-family: 'Literata'; font-size: 16px;", true);
        if (!meaning.isEmpty()) {
            QString here = tr("Meaning here: <b>%1</b>").arg(meaning.toHtmlEscaped());
            if (!pos.isEmpty()) here += QStringLiteral(" · ") + pos.toHtmlEscaped();
            text(here, "wdPlaceMeaning", nullptr, true);
        } else if (!asked) {
            muted(text(tr("Meaning here: not asked yet"), "wdPlaceMeaning"));
        }
        if (!translation.trimmed().isEmpty())
            muted(text(translation, "wdPlaceTranslation"))->setStyleSheet(QStringLiteral("font-style: italic;"));
        if (p && !p->bookId) {
            muted(text(tr("This book isn't in the library on this device."), "wdPlaceMissing"))->setStyleSheet(QStringLiteral("font-size: 12px;"));
        } else if (p) {
            auto* go = new QPushButton(tr("Go to This Place"));
            go->setObjectName(QStringLiteral("Link"));
            go->setProperty("testId", "wdPlaceGo");
            go->setCursor(Qt::PointingHandCursor);
            go->setAutoDefault(false);
            const core::WordSeenAt at = *p;
            connect(go, &QPushButton::clicked, this, [this, at] { emit placeRequested(at.bookId, at.cfi, at.spine, at.start, at.end); });
            lay->addWidget(go, 0, Qt::AlignLeft);
        }
        m_lay = outerLay;
        m_lay->addWidget(card);
    };
    bool ownIsPlace = false;
    for (const QString& book : std::as_const(books)) {
        text(book.isEmpty() ? tr("A book no longer in the library") : book, "wdBook", "font-size: 15px; font-weight: 600; padding-top: 6px;");
        for (const core::WordSeenAt& p : places) {
            if (p.bookTitle != book) continue;
            if (!w.sentence.isEmpty() && p.sentence.simplified() == w.sentence.simplified()) ownIsPlace = true;
            QStringList where;
            if (!p.pageLabel.isEmpty()) where << tr("Page %1").arg(p.pageLabel);
            if (!p.chapter.isEmpty()) where << p.chapter;
            if (p.times > 1) where << tr("Looked Up %1 Times").arg(p.times);
            placeCard(where.join(QStringLiteral(" · ")), p.sentence, p.meaning, p.partOfSpeech, p.sentenceTranslation,
                      !p.contextChecked.isEmpty(), &p);
        }
    }
    // The sentence saved with the word when it is no place's (a word from the Translate tool, or saved before places
    // were kept).
    if (!w.sentence.trimmed().isEmpty() && !ownIsPlace) {
        text(tr("Saved Sentence"), "wdBook", "font-size: 15px; font-weight: 600; padding-top: 6px;");
        placeCard(QString(), w.sentence, w.contextChecked.isEmpty() ? QString() : w.translation, QString(), w.sentenceTranslation,
                  !w.contextChecked.isEmpty(), nullptr);
    }

    // Practice: how often it was looked up, when it came, the decks it is in.
    title(tr("PRACTICE"), "wdPracticeTitle");
    QStringList practice;
    practice << countText(w.lookups, tr("Looked up once"), tr("Looked up %1 times"));
    if (w.added.isValid()) practice << tr("Added %1").arg(QLocale().toString(w.added.toLocalTime().date(), QLocale::LongFormat));
    if (w.lastSeen.isValid()) practice << tr("Last seen %1").arg(QLocale().toString(w.lastSeen.toLocalTime().date(), QLocale::LongFormat));
    QStringList decks;
    for (const core::Deck& d : m_log->decks())
        if (m_log->deckWords(d.id).contains(w.id)) decks << d.name;
    practice << (decks.isEmpty() ? tr("In no deck") : tr("In %1: %2").arg(countText(int(decks.size()), tr("1 deck"), tr("%1 decks")),
                                                                          decks.join(QStringLiteral(", "))));
    text(practice.join(QLatin1Char('\n')), "wdPractice");
    m_lay->addStretch(1);
    m_scroll->setWidget(m_body);
    m_star->setText(w.starred ? tr("Unstar") : tr("Star"));
}
