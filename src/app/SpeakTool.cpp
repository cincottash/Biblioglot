#include "SpeakTool.h"

#include "Icons.h"
#include "SegmentedTabs.h"
#include "SpeakSession.h"

#include <QAbstractButton>
#include <QBoxLayout>
#include <QEvent>
#include <QFrame>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>

#include <functional>

namespace {

constexpr int kColumn = 680;   // the widest the column gets in the whole window

QLabel* wrapped(const char* testId, int px, const char* object = nullptr)
{
    auto* l = new QLabel;
    l->setWordWrap(true);
    l->setProperty("testId", testId);
    if (object) l->setObjectName(QString::fromLatin1(object));
    QFont f = l->font();
    f.setPixelSize(px);
    l->setFont(f);
    return l;
}

QFrame* card(QVBoxLayout** lay)
{
    auto* f = new QFrame;
    f->setObjectName(QStringLiteral("TranslateResult"));
    *lay = new QVBoxLayout(f);
    (*lay)->setContentsMargins(16, 14, 16, 14);
    (*lay)->setSpacing(10);
    return f;
}

QPushButton* plainButton(const QString& text, const char* testId)
{
    auto* b = new QPushButton(text);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    b->setProperty("testId", testId);
    return b;
}

// A column no wider than kColumn, in the middle of what it is given, that scrolls up and down.
QScrollArea* column(QWidget* inside)
{
    auto* outer = new QWidget;
    auto* lay = new QHBoxLayout(outer);
    lay->setContentsMargins(0, 0, 0, 0);
    inside->setMaximumWidth(kColumn);
    lay->addStretch(0);
    lay->addWidget(inside, 1);
    lay->addStretch(0);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setWidget(outer);
    outer->setAutoFillBackground(false);
    return scroll;
}

}  // namespace

// The round button, with a ring around it that grows with the voice while it listens or talks. Space presses it.
class SpeakTool::MicButton : public QAbstractButton {
public:
    static constexpr int kFace = 68, kRing = 12;

    MicButton()
    {
        setFixedSize(kFace + 2 * kRing, kFace + 2 * kRing);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setProperty("testId", "speakMic");
    }
    void show(const Theme& t, bool recording, bool asking, double level)
    {
        m_theme = t;
        m_recording = recording;
        m_asking = asking;
        m_level = level;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF middle = QRectF(rect()).center();
        const double r = kFace / 2.0;
        if (m_recording) {
            QColor ring = m_theme.accent;
            ring.setAlphaF(0.28f);
            p.setPen(Qt::NoPen);
            p.setBrush(ring);
            const double grown = r + 3 + (kRing - 3) * qBound(0.0, m_level, 1.0);
            p.drawEllipse(middle, grown, grown);
        } else if (hasFocus()) {
            p.setPen(QPen(m_theme.accent, 2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(middle, r + 4, r + 4);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(!isEnabled() ? m_theme.line : underMouse() || isDown() ? m_theme.accentHover : m_theme.accent);
        p.drawEllipse(middle, r, r);
        const QColor ink = isEnabled() ? m_theme.accentFg : m_theme.muted;
        if (m_recording) {   // a square: ends the recording, or the conversation
            p.setBrush(ink);
            p.drawRoundedRect(QRectF(middle.x() - 11, middle.y() - 11, 22, 22), 5, 5);
        } else if (m_asking) {   // three dots: it is being listened to
            p.setBrush(ink);
            for (int i = -1; i <= 1; ++i) p.drawEllipse(middle + QPointF(i * 14, 0), 4, 4);
        } else {
            icons::icon("mic", ink, 32).paint(&p, QRectF(middle.x() - 16, middle.y() - 16, 32, 32).toRect());
        }
    }

private:
    Theme m_theme = Theme::midnight();
    bool m_recording = false, m_asking = false;
    double m_level = 0;
};

// One side's words in the conversation, growing while they are said. The other side's: a click shows what they mean.
class SpeakTool::Bubble : public QFrame {
public:
    std::function<void()> clicked, hear;

    Bubble(bool mine, const Theme& theme) : m_mine(mine)
    {
        setProperty("testId", mine ? "speakMine" : "speakTheirs");
        setObjectName(mine ? QStringLiteral("SpeakMine") : QStringLiteral("TranslateResult"));
        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(14, 10, 14, 10);
        lay->setSpacing(6);
        auto* top = new QHBoxLayout;
        top->setSpacing(6);
        m_words = wrapped("speakBubbleText", 16);
        m_words->setTextFormat(Qt::PlainText);
        top->addWidget(m_words, 1);
        lay->addLayout(top);
        if (mine) {
            m_rule = new QFrame;
            m_rule->setObjectName(QStringLiteral("Rule"));
            m_rule->setFixedHeight(1);
            lay->addWidget(m_rule);
        } else {
            m_hear = new QToolButton;
            m_hear->setObjectName(QStringLiteral("Icon"));
            m_hear->setFixedSize(30, 30);
            m_hear->setIconSize(QSize(16, 16));
            m_hear->setIcon(icons::icon("speaker", theme.muted));
            m_hear->setToolTip(SpeakTool::tr("Hear It"));
            m_hear->setCursor(Qt::PointingHandCursor);
            m_hear->setFocusPolicy(Qt::NoFocus);
            m_hear->setProperty("testId", "speakHearTurn");
            connect(m_hear, &QToolButton::clicked, this, [this] { if (hear) hear(); });
            top->addWidget(m_hear, 0, Qt::AlignTop);
            setCursor(Qt::PointingHandCursor);
            setToolTip(SpeakTool::tr("Click to See What It Means"));
        }
        m_under = wrapped(mine ? "speakBubbleNote" : "speakBubbleMeaning", 13, mine ? nullptr : "Muted");
        m_under->setTextFormat(mine ? Qt::RichText : Qt::PlainText);
        lay->addWidget(m_under);
    }
    bool isMine() const { return m_mine; }
    void fill(const core::SpokenTurn& t, bool talking)
    {
        m_words->setText(t.text);
        m_under->setText(m_mine ? SpeakSession::noteHtml(t.note) : t.translation.isEmpty() ? QStringLiteral("…") : t.translation);
        m_under->setVisible(m_mine ? !t.note.isEmpty() : t.meaning);
        if (m_rule) m_rule->setVisible(!t.note.isEmpty());
        if (m_hear) m_hear->setEnabled(!talking);   // the microphone would hear it
    }

protected:
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        QFrame::mouseReleaseEvent(e);
        if (clicked) clicked();
    }

private:
    bool m_mine;
    QLabel *m_words, *m_under;
    QFrame* m_rule = nullptr;
    QToolButton* m_hear = nullptr;
};

SpeakTool::SpeakTool(QWidget* parent) : QWidget(parent)
{
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 12, 16, 12);
    lay->setSpacing(10);

    m_modes = new SegmentedTabs;
    m_modes->addTab("", tr("Repeat After Me"), "speakRepeat");
    m_modes->addTab("", tr("Conversation"), "speakConversation");
    lay->addWidget(m_modes, 0, Qt::AlignHCenter);
    connect(m_modes, &SegmentedTabs::currentChanged, this, [this](int i) {
        if (m_session) m_session->setMode(i == 1 ? SpeakSession::Conversation : SpeakSession::Repeat);
    });

    m_pages = new QStackedWidget;
    m_repeatScroll = column(buildRepeat());
    m_talkScroll = column(buildTalk());
    connect(m_talkScroll->verticalScrollBar(), &QScrollBar::actionTriggered, this, [this] {   // by hand: a wheel, a drag
        const QScrollBar* bar = m_talkScroll->verticalScrollBar();
        m_newest = bar->sliderPosition() > bar->maximum() - 40;
    });
    m_pages->addWidget(m_repeatScroll);
    m_pages->addWidget(m_talkScroll);
    lay->addWidget(m_pages, 1);

    // What went wrong, or what is missing, and the way to put it right.
    m_problem = wrapped("speakProblem", 13);
    m_problem->setAlignment(Qt::AlignHCenter);
    lay->addWidget(m_problem);
    m_settings = plainButton(tr("Translation Settings"), "speakSettings");
    lay->addWidget(m_settings, 0, Qt::AlignHCenter);
    connect(m_settings, &QPushButton::clicked, this, &SpeakTool::translationSettingsRequested);

    m_mic = new MicButton;
    lay->addWidget(m_mic, 0, Qt::AlignHCenter);
    m_micText = wrapped("speakMicText", 13, "Muted");
    m_micText->setAlignment(Qt::AlignHCenter);
    lay->addWidget(m_micText);
    m_privacy = wrapped("speakPrivacy", 11, "Muted");
    m_privacy->setAlignment(Qt::AlignHCenter);
    lay->addWidget(m_privacy);
    connect(m_mic, &QAbstractButton::clicked, this, [this] {
        if (m_session) m_session->toggle();
    });
    refresh();
}

QWidget* SpeakTool::buildRepeat()
{
    auto* page = new QWidget;
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(12);

    QVBoxLayout* in = nullptr;
    QFrame* said = card(&in);
    m_from = wrapped("speakFrom", 12, "Muted");
    QFont strong = m_from->font();
    strong.setWeight(QFont::DemiBold);
    m_from->setFont(strong);
    m_sentence = wrapped("speakSentence", 22);
    m_sentence->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_sentence->setTextFormat(Qt::RichText);
    QFont serif(QStringLiteral("Literata"));
    serif.setPixelSize(22);
    m_sentence->setFont(serif);
    m_translation = wrapped("speakTranslation", 14, "Muted");
    m_translation->setTextInteractionFlags(Qt::TextSelectableByMouse);
    in->addWidget(m_from);
    in->addWidget(m_sentence);
    in->addWidget(m_translation);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    m_hearIt = plainButton(tr("Hear It"), "speakHearIt");
    m_hearIt->setToolTip(tr("The sentence read aloud, with the voice of Settings > Audio"));
    m_hearMe = plainButton(tr("Hear Me"), "speakHearMe");
    m_hearMe->setToolTip(tr("Your last recording of this sentence"));
    m_next = plainButton(tr("Next Sentence"), "speakNext");
    row->addWidget(m_hearIt);
    row->addWidget(m_hearMe);
    row->addStretch(1);
    row->addWidget(m_next);
    in->addLayout(row);
    lay->addWidget(said);

    QVBoxLayout* out = nullptr;
    m_result = card(&out);
    m_result->setProperty("testId", "speakResult");
    auto* head = new QHBoxLayout;
    head->setSpacing(8);
    m_resultIcon = new QLabel;
    m_resultTitle = wrapped("speakResultTitle", 16);
    QFont bold = m_resultTitle->font();
    bold.setWeight(QFont::DemiBold);
    m_resultTitle->setFont(bold);
    head->addWidget(m_resultIcon);
    head->addWidget(m_resultTitle, 1);
    out->addLayout(head);
    m_resultNotes = wrapped("speakResultNotes", 15);
    m_resultNotes->setTextFormat(Qt::RichText);
    m_resultNotes->setTextInteractionFlags(Qt::TextSelectableByMouse);
    out->addWidget(m_resultNotes);
    lay->addWidget(m_result);
    lay->addStretch(1);

    connect(m_hearIt, &QPushButton::clicked, this, [this] {
        if (m_session) m_session->hearSentence();
    });
    connect(m_hearMe, &QPushButton::clicked, this, [this] {
        if (m_session) m_session->hearMe();
    });
    connect(m_next, &QPushButton::clicked, this, [this] {
        if (m_session) m_session->nextSentence();
    });
    return page;
}

QWidget* SpeakTool::buildTalk()
{
    auto* page = new QWidget;
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(12);
    QVBoxLayout* in = nullptr;
    m_talkIntro = card(&in);
    m_talkIntro->setProperty("testId", "speakTalkIntro");
    QLabel* title = wrapped("speakTalkTitle", 18);
    QFont strong = title->font();
    strong.setWeight(QFont::DemiBold);
    title->setFont(strong);
    title->setText(tr("A Live Conversation"));
    QLabel* how = wrapped("speakTalkHow", 15);
    how->setText(tr("Talk with Gemini as on the phone: it answers at once, and you can break in at any time. What you both say is written here."));
    QLabel* cost = wrapped("speakTalkCost", 13, "Muted");
    cost->setText(tr("With a paid Gemini key, a minute costs a few cents. Headphones help it hear you while it speaks."));
    in->addWidget(title);
    in->addWidget(how);
    in->addWidget(cost);
    lay->addWidget(m_talkIntro);
    m_bubbles = new QVBoxLayout;
    m_bubbles->setSpacing(12);
    lay->addLayout(m_bubbles);
    m_startOver = plainButton(tr("Start Over"), "speakStartOver");
    m_startOver->setObjectName(QStringLiteral("Link"));
    lay->addWidget(m_startOver, 0, Qt::AlignHCenter);
    lay->addStretch(1);
    connect(m_startOver, &QPushButton::clicked, this, [this] {
        if (m_session) m_session->startOver();
    });
    return page;
}

void SpeakTool::setSession(SpeakSession* session)
{
    if (m_session) m_session->disconnect(this);
    m_session = session;
    if (session) {
        connect(session, &SpeakSession::changed, this, &SpeakTool::refresh);
        connect(session, &SpeakSession::levelChanged, this, [this] {
            if (isVisible()) showMic();
        });
    }
    refresh();
}

void SpeakTool::setTheme(const Theme& t)
{
    m_theme = t;
    m_modes->setTheme(t);
    m_resultIcon->setPixmap(icons::icon("check", t.accent, 20).pixmap(20, 20));
    while (QLayoutItem* i = m_bubbles->takeAt(0)) {   // the bubbles take the theme's colors
        delete i->widget();
        delete i;
    }
    m_shownTurns.clear();
    m_shown.clear();
    refresh();
}

void SpeakTool::setCompact(bool on)
{
    // Beside the book the panel may be low: a smaller gap at the bottom. (The widths fit themselves.)
    layout()->setContentsMargins(on ? 12 : 16, on ? 8 : 12, on ? 12 : 16, on ? 8 : 12);
}

void SpeakTool::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (m_session) m_session->open();
    refresh();
    m_mic->setFocus();   // Space starts and ends a recording or the conversation
}

void SpeakTool::hideEvent(QHideEvent* e)
{
    QWidget::hideEvent(e);
    if (m_session) m_session->leave();
}

void SpeakTool::refresh()
{
    const SpeakSession* s = m_session;
    const bool talk = s && s->mode() == SpeakSession::Conversation;
    m_modes->setCurrent(talk ? 1 : 0);
    m_pages->setCurrentIndex(talk ? 1 : 0);
    const SpeakSession::State state = s ? s->state() : SpeakSession::Ready;
    const QString missing = s ? s->missing() : QString();

    // Repeat After Me.
    const core::SpeakSentence sentence = s ? s->sentence() : core::SpeakSentence();
    m_from->setText(sentence.wordId == 0 ? tr("A sentence to start with")
                    : sentence.word.isEmpty() ? tr("From your word list") : tr("From your word list: %1").arg(sentence.word));
    m_sentence->setText(s ? s->sentenceHtml(m_theme.accent) : QString());
    m_translation->setText(sentence.translation);
    m_translation->setVisible(!sentence.translation.isEmpty());
    m_hearMe->setText(s && s->isPlaying() ? tr("Stop") : tr("Hear Me"));
    m_hearMe->setEnabled(s && s->canHearMe());
    m_hearIt->setEnabled(state != SpeakSession::Recording);
    m_next->setEnabled(state != SpeakSession::Recording);
    const bool checked = s && s->check().has_value();
    m_result->setVisible(checked);
    if (checked) {
        const QStringList notes = s->checkNotes();
        m_resultTitle->setText(s->checkTitle());
        QString html;
        for (const QString& n : notes) html += QStringLiteral("<p style=\"margin: 0 0 8px 0\">%1</p>").arg(n);
        if (s->check()->tipsComing) html += QStringLiteral("<p style=\"margin: 0; color: %1\">%2</p>").arg(m_theme.muted.name(), tr("Tips are on their way…"));
        m_resultNotes->setText(html);
        m_resultNotes->setVisible(!notes.isEmpty());
        m_resultIcon->setVisible(notes.isEmpty() || s->check()->clearWords() > 0);
    }

    // Conversation.
    fillTalk();
    m_startOver->setVisible(s && !s->turns().isEmpty() && !s->isTalking());

    // The button and what is under it.
    const QString problem = !missing.isEmpty() ? missing : s ? s->problem() : QString();
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    m_settings->setVisible(!missing.isEmpty());
    m_mic->setEnabled(s && missing.isEmpty());
    showMic();
    m_micText->setText(s ? s->buttonText() : QString());
    m_mic->setToolTip(m_micText->text());
    m_mic->setAccessibleName(m_micText->text());
    m_privacy->setText(talk ? tr("While you talk, what the microphone hears goes to Google's Gemini. Biblioglot doesn't keep it.")
                            : tr("Your recordings go to Google's Gemini to be checked. Biblioglot doesn't keep them."));
}

void SpeakTool::showMic()
{
    const SpeakSession::State state = m_session ? m_session->state() : SpeakSession::Ready;
    const bool waits = state == SpeakSession::Asking || state == SpeakSession::Connecting;
    m_mic->show(m_theme, state != SpeakSession::Ready && !waits, waits, m_session ? m_session->level() : 0);
}

void SpeakTool::fillTalk()
{
    const QList<core::SpokenTurn> turns = m_session ? m_session->turns() : QList<core::SpokenTurn>();
    const bool talking = m_session && m_session->isTalking();
    m_talkIntro->setVisible(turns.isEmpty());
    if (turns == m_shownTurns && talking == m_shownTalking) return;
    // Only what changed: while the two talk, a word or two several times a second.
    int same = 0;
    while (same < turns.size() && same < m_shownTurns.size() && turns[same].mine == m_shownTurns[same].mine) ++same;
    m_shown.resize(same);
    while (m_bubbles->count() > same) {
        QLayoutItem* i = m_bubbles->takeAt(m_bubbles->count() - 1);
        if (QWidget* w = i->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete i;
    }
    for (int k = 0; k < turns.size(); ++k) {
        const core::SpokenTurn& t = turns[k];
        if (k < same) {
            if (t != m_shownTurns[k] || talking != m_shownTalking) m_shown[k]->fill(t, talking);
            continue;
        }
        auto* row = new QWidget;
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        auto* b = new Bubble(t.mine, m_theme);
        b->fill(t, talking);
        m_shown << b;
        if (!t.mine) {
            b->hear = [this, k] { if (m_session) m_session->hearTurn(k); };
            b->clicked = [this, k] { if (m_session) m_session->toggleMeaning(k); };
        }
        // Mine on the right, theirs on the left, each at most four fifths wide.
        if (t.mine) rl->addStretch(1);
        rl->addWidget(b, 4);
        if (!t.mine) rl->addStretch(1);
        m_bubbles->addWidget(row);
    }
    m_shownTurns = turns;
    m_shownTalking = talking;
    if (!m_newest) return;   // earlier ones are being read
    // The newest one in view, once it is laid out.
    QTimer::singleShot(0, this, [this] {
        if (QWidget* w = m_talkScroll->widget(); w && w->layout()) w->layout()->activate();
        QScrollBar* bar = m_talkScroll->verticalScrollBar();
        bar->setValue(bar->maximum());
        m_newest = true;
    });
}
