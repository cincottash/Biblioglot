#include "AudiobookPage.h"

#include "Icons.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>

using core::audio::Audiobook;
using core::audio::clock;

// ---------------------------------------------------------------- TimeLine

TimeLine::TimeLine(QWidget* parent) : QWidget(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void TimeLine::setTheme(const Theme& t)
{
    m_theme = t;
    update();
}

void TimeLine::setTime(qint64 ms, qint64 length)
{
    if (ms == m_ms && length == m_length) return;
    m_ms = ms;
    m_length = length;
    update();
}

qint64 TimeLine::at(double x) const { return m_length <= 0 ? 0 : qint64(qBound(0.0, x / qMax(1, width()), 1.0) * double(m_length)); }

void TimeLine::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double y = height() / 2.0, h = 6;
    const qint64 ms = m_drag >= 0 ? m_drag : m_ms;
    const double done = m_length > 0 ? qBound(0.0, double(ms) / double(m_length), 1.0) * width() : 0;
    p.setPen(Qt::NoPen);
    p.setBrush(m_theme.line);
    p.drawRoundedRect(QRectF(0, y - h / 2, width(), h), h / 2, h / 2);
    p.setBrush(m_theme.accent);
    if (done > 0) p.drawRoundedRect(QRectF(0, y - h / 2, qMax(h, done), h), h / 2, h / 2);
    if (m_drag >= 0 || hasFocus()) p.drawEllipse(QPointF(qBound(7.0, done, width() - 7.0), y), 7, 7);
}

void TimeLine::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || m_length <= 0) return;
    m_drag = at(e->position().x());
    update();
}
void TimeLine::mouseMoveEvent(QMouseEvent* e)
{
    if (m_drag < 0) return;
    m_drag = at(e->position().x());
    setToolTip(clock(m_drag));
    update();
}
void TimeLine::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_drag < 0 || e->button() != Qt::LeftButton) return;
    const qint64 to = std::exchange(m_drag, -1);
    m_ms = to;
    update();
    emit moved(to);
}
void TimeLine::keyPressEvent(QKeyEvent* e)
{
    const int step = e->key() == Qt::Key_Left ? -5000 : e->key() == Qt::Key_Right ? 5000 : 0;
    if (!step || m_length <= 0) return QWidget::keyPressEvent(e);
    emit moved(qBound(qint64(0), m_ms + step, m_length));
}

// ---------------------------------------------------------------- AudiobookControls

AudiobookControls::AudiobookControls(AudiobookPlayer* player, QWidget* parent) : QWidget(parent), m_player(player)
{
    connect(player, &AudiobookPlayer::changed, this, [this] {
        showPlaying();
        showAll();
        showTime();
    });
    connect(player, &AudiobookPlayer::moved, this, [this] {
        if (isVisible()) showTime();
    });
}

void AudiobookControls::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    showTime();
}

void AudiobookControls::setBook(const QString& title, const QString& author)
{
    m_title = title;
    m_author = author;
    showAll();
    showTime();
}

QString AudiobookControls::title() const { return m_title.isEmpty() ? m_player->book().title : m_title; }
QString AudiobookControls::author() const { return m_author.isEmpty() && m_title.isEmpty() ? m_player->book().author : m_author; }

QString AudiobookControls::chapterName(const Audiobook& b, int chapter)
{
    const QString t = b.chapters.value(chapter).title;
    return t.isEmpty() ? tr("Chapter %1").arg(QLocale().toString(chapter + 1)) : t;
}

QString AudiobookControls::timeLeft(qint64 ms)
{
    const qint64 min = (ms + 30000) / 60000;
    const QLocale loc;
    if (min < 1) return tr("Less than a minute left");
    if (min < 60) return tr("%1 min left").arg(loc.toString(min));
    if (min % 60 == 0) return tr("%1 h left").arg(loc.toString(min / 60));
    return tr("%1 h %2 min left").arg(loc.toString(min / 60), loc.toString(min % 60));
}

QPixmap AudiobookControls::cover(const Audiobook& b, const QString& title, const QString& author, int side, const Theme& t, qreal dpr)
{
    QPixmap pm(QSize(qRound(side * dpr), qRound(side * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double round = side > 100 ? 10 : 8;
    const QRectF r(0.5, 0.5, side - 1, side - 1);
    QPainterPath path;
    path.addRoundedRect(r, round, round);
    QImage img;
    if (!b.cover.isEmpty()) img.loadFromData(b.cover);
    if (!img.isNull()) {
        QSizeF s = img.size();
        s.scale(r.size(), Qt::KeepAspectRatioByExpanding);
        p.setClipPath(path);
        p.drawImage(QRectF(r.center().x() - s.width() / 2, r.center().y() - s.height() / 2, s.width(), s.height()), img);
        p.setClipping(false);
    } else if (side > 60 && side < 200) {
        // A small one is the large one made smaller, with all its words.
        p.drawPixmap(QRectF(0, 0, side, side), cover(b, title, author, 260, t, dpr), QRectF(0, 0, 260 * dpr, 260 * dpr));
        p.end();
        return pm;
    } else {
        // Drawn from the title, in the color its tile in the library has.
        p.fillPath(path, QColor::fromHsl(int(qHash(title) % 360), 70, t.dark ? 70 : 170));
        if (side > 100) {
            p.setPen(t.dark ? QColor(0xF2, 0xEE, 0xE6) : QColor(0x1E, 0x1B, 0x16));
            QFont f(QStringLiteral("Literata"));
            f.setWeight(QFont::DemiBold);
            const QRectF room = r.adjusted(22, 22, -18, -54);
            // As large as a long title fits in.
            for (int px = side / 8; px >= 12; px -= 2) {
                f.setPixelSize(px);
                const QRectF need = QFontMetricsF(f).boundingRect(room, Qt::TextWordWrap, title);
                if (need.height() <= room.height() && need.width() <= room.width()) break;
            }
            p.setFont(f);
            p.setClipRect(room);
            p.drawText(room, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, title);
            p.setClipping(false);
            f.setPixelSize(qMax(12, side / 17));
            f.setWeight(QFont::Normal);
            p.setFont(f);
            p.drawText(r.adjusted(22, 0, -18, -20), Qt::AlignBottom | Qt::AlignLeft, QFontMetrics(f).elidedText(author, Qt::ElideRight, side - 42));
        }
    }
    p.setPen(QPen(t.line, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r, round, round);
    return pm;
}

QToolButton* AudiobookControls::button(const char* icon, const QString& tip, const char* testId, int iconSize)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("Icon"));
    b->setFixedSize(44, 44);
    b->setIconSize(QSize(iconSize, iconSize));
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::TabFocus);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setProperty("testId", testId);
    m_buttons << qMakePair(b, QByteArray(icon));
    return b;
}

namespace {
// The number of seconds stands under the arrow, as the drawing has it.
class SkipButton : public QToolButton {
public:
    QString seconds;
    QColor color;

protected:
    void paintEvent(QPaintEvent* e) override
    {
        QToolButton::paintEvent(e);
        QPainter p(this);
        QFont f = font();
        f.setPixelSize(11);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(color);
        p.drawText(QRect(0, height() - 17, width(), 14), Qt::AlignCenter, seconds);
    }
};
}  // namespace

QToolButton* AudiobookControls::skipButton(bool back, const char* testId)
{
    auto* b = new SkipButton;
    const int s = back ? 15 : 30;
    b->seconds = QLocale().toString(s);
    b->setObjectName(QStringLiteral("Icon"));
    b->setFixedSize(44, 48);
    b->setIconSize(QSize(22, 22));
    b->setStyleSheet(QStringLiteral("QToolButton { padding-bottom: 14px; }"));
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::TabFocus);
    const QString tip = back ? tr("%1 Seconds Back").arg(b->seconds) : tr("%1 Seconds On").arg(b->seconds);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setProperty("testId", testId);
    m_buttons << qMakePair(static_cast<QToolButton*>(b), QByteArray(back ? "skipBack" : "skipOn"));
    connect(b, &QToolButton::clicked, this, [this, back, s] { m_player->skip(back ? -s * 1000 : s * 1000); });
    return b;
}

QToolButton* AudiobookControls::playButton(int side)
{
    m_play = new QToolButton;
    m_play->setFixedSize(side, side);
    m_play->setIconSize(QSize(side * 7 / 16, side * 7 / 16));
    m_play->setCursor(Qt::PointingHandCursor);
    m_play->setFocusPolicy(Qt::TabFocus);
    m_play->setProperty("testId", "audioPlay");
    connect(m_play, &QToolButton::clicked, m_player, &AudiobookPlayer::toggle);
    return m_play;
}

void AudiobookControls::showPlaying()
{
    const bool on = m_player->isPlaying();
    m_play->setIcon(icons::icon(on ? "pause" : "play", m_theme.accentFg, 28));
    m_play->setToolTip(on ? tr("Pause") : tr("Play"));
    m_play->setAccessibleName(m_play->toolTip());
    m_play->setEnabled(m_player->isOpen());
}

void AudiobookControls::setTheme(const Theme& t)
{
    m_theme = t;
    for (const auto& [b, icon] : std::as_const(m_buttons)) {
        b->setIcon(icons::icon(icon.constData(), t.fg, b->iconSize().width()));
        if (auto* s = dynamic_cast<SkipButton*>(b)) s->color = t.fg;
    }
    m_play->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 0; border-radius: %3px; } QToolButton:hover { background: %2; } "
                                         "QToolButton:disabled { background: %4; }")
                              .arg(t.accent.name(), t.accent.lighter(110).name())
                              .arg(m_play->width() / 2)
                              .arg(t.line.name()));
    showPlaying();
    showAll();
    showTime();
}

QString AudiobookControls::speedText() const { return QLocale().toString(m_player->speed() / 100.0, 'f', m_player->speed() % 10 ? 2 : 1); }

QString AudiobookControls::sleepText() const
{
    if (!m_player->isSleepSet()) return {};
    if (m_player->sleepsAtChapterEnd()) return tr("End of Chapter");
    return tr("%1 min").arg(QLocale().toString((m_player->sleepLeftMs() + 59999) / 60000));
}

void AudiobookControls::fillSpeedMenu(QMenu* menu)
{
    menu->clear();
    for (int s : {75, 90, 100, 110, 125, 150, 175, 200, 250, 300}) {
        QAction* a = menu->addAction(QLocale().toString(s / 100.0, 'f', s % 10 ? 2 : 1), this, [this, s] { m_player->setSpeed(s); });
        a->setCheckable(true);
        a->setChecked(m_player->speed() == s);
    }
}

void AudiobookControls::fillSleepMenu(QMenu* menu)
{
    menu->clear();
    QAction* off = menu->addAction(tr("Off"), m_player, &AudiobookPlayer::stayAwake);
    off->setCheckable(true);
    off->setChecked(!m_player->isSleepSet());
    for (int min : {5, 10, 15, 30, 45, 60, 90}) menu->addAction(tr("%1 Minutes").arg(QLocale().toString(min)), this, [this, min] { m_player->sleepAfter(min); });
    QAction* end = menu->addAction(tr("End of Chapter"), m_player, &AudiobookPlayer::sleepAtChapterEnd);
    end->setCheckable(true);
    end->setChecked(m_player->sleepsAtChapterEnd());
}

// ---------------------------------------------------------------- AudiobookPage

namespace {

// The chapters: a small play sign and the accent color at the one that plays, each one's length at the right.
class ChapterDelegate : public QStyledItemDelegate {
public:
    const Theme* theme;
    ChapterDelegate(const Theme* t, QObject* p) : QStyledItemDelegate(p), theme(t) {}
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex& i) const override { return {QStyledItemDelegate::sizeHint(o, i).width(), 44}; }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i) const override
    {
        const bool now = i.data(Qt::UserRole + 1).toBool();
        p->save();
        const QRect r = opt.rect;
        if (now) p->fillRect(r, theme->hl);
        else if (opt.state & QStyle::State_MouseOver) {
            QColor c = theme->fg;
            c.setAlphaF(0.05f);
            p->fillRect(r, c);
        }
        if (i.row() > 0) {
            p->setPen(theme->line);
            p->drawLine(r.topLeft(), r.topRight());
        }
        if (now) icons::icon("play", theme->accent, 14).paint(p, QRect(r.left() + 16, r.center().y() - 7, 14, 14));
        QFont f = opt.font;
        const QString time = i.data(Qt::UserRole).toString();
        p->setFont(f);
        const int w = p->fontMetrics().horizontalAdvance(time);
        p->setPen(theme->muted);
        p->drawText(r.adjusted(0, 0, -14, 0), Qt::AlignVCenter | Qt::AlignRight, time);
        if (now) f.setWeight(QFont::DemiBold);
        p->setFont(f);
        p->setPen(now ? theme->accent : theme->fg);
        const QRect name = r.adjusted(44, 0, -14 - w - 12, 0);
        p->drawText(name, Qt::AlignVCenter | Qt::AlignLeft, p->fontMetrics().elidedText(i.data().toString(), Qt::ElideRight, name.width()));
        if (opt.state & QStyle::State_HasFocus) {
            p->setPen(QPen(theme->accent, 1, Qt::DotLine));
            p->drawRect(r.adjusted(2, 2, -3, -3));
        }
        p->restore();
    }
};

}  // namespace

AudiobookPage::AudiobookPage(AudiobookPlayer* player, QWidget* parent) : AudiobookControls(player, parent)
{
    setProperty("testId", "audiobookPage");
    setFocusPolicy(Qt::StrongFocus);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    m_scroll = new QScrollArea;
    m_scroll->setObjectName(QStringLiteral("AudioScroll"));
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea#AudioScroll, QWidget#AudioBody { background: transparent; border: 0; }"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    auto* body = new QWidget;
    body->setObjectName(QStringLiteral("AudioBody"));
    m_scroll->setWidget(body);
    outer->addWidget(m_scroll);
    m_lay = new QBoxLayout(QBoxLayout::LeftToRight, body);
    m_lay->setContentsMargins(24, 24, 24, 24);
    m_lay->setSpacing(36);

    m_left = new QWidget;
    m_left->setMaximumWidth(460);
    auto* l = new QVBoxLayout(m_left);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(8);
    m_cover = new QLabel;
    m_cover->setAlignment(Qt::AlignCenter);
    m_cover->setProperty("testId", "audioCover");
    l->addWidget(m_cover);
    l->addSpacing(8);
    m_name = new QLabel;
    m_name->setAlignment(Qt::AlignCenter);
    m_name->setWordWrap(true);
    m_name->setTextFormat(Qt::PlainText);
    m_name->setStyleSheet(QStringLiteral("font-size: 19px; font-weight: 600;"));
    m_name->setProperty("testId", "audioTitle");
    l->addWidget(m_name);
    m_what = new QLabel;
    m_what->setObjectName(QStringLiteral("Muted"));
    m_what->setAlignment(Qt::AlignCenter);
    m_what->setWordWrap(true);
    m_what->setTextFormat(Qt::PlainText);
    m_what->setProperty("testId", "audioWhat");
    l->addWidget(m_what);
    l->addSpacing(8);
    m_line = new TimeLine;
    m_line->setAccessibleName(tr("Place in the Chapter"));
    m_line->setProperty("testId", "audioLine");
    l->addWidget(m_line);
    auto* times = new QHBoxLayout;
    m_at = new QLabel;
    m_length = new QLabel;
    for (QLabel* t : {m_at, m_length}) t->setObjectName(QStringLiteral("Muted"));
    m_at->setProperty("testId", "audioAt");
    m_length->setProperty("testId", "audioLength");
    times->addWidget(m_at);
    times->addStretch(1);
    times->addWidget(m_length);
    l->addLayout(times);
    l->addSpacing(8);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(12);
    QToolButton* previous = button("previousChapter", tr("Previous Chapter"), "audioPrevious", 22);
    QToolButton* next = button("nextChapter", tr("Next Chapter"), "audioNext", 22);
    connect(previous, &QToolButton::clicked, player, &AudiobookPlayer::previousChapter);
    connect(next, &QToolButton::clicked, player, &AudiobookPlayer::nextChapter);
    buttons->addStretch(1);
    buttons->addWidget(previous);
    buttons->addWidget(skipButton(true, "audioBack"));
    buttons->addWidget(playButton(64));
    buttons->addWidget(skipButton(false, "audioOn"));
    buttons->addWidget(next);
    buttons->addStretch(1);
    l->addLayout(buttons);
    l->addSpacing(12);
    auto* more = new QHBoxLayout;
    more->setSpacing(10);
    m_speed = new QPushButton;
    m_speed->setProperty("testId", "audioSpeed");
    auto* speeds = new QMenu(m_speed);
    m_speed->setMenu(speeds);
    connect(speeds, &QMenu::aboutToShow, this, [this, speeds] { fillSpeedMenu(speeds); });
    m_sleep = new QPushButton;
    m_sleep->setProperty("testId", "audioSleep");
    m_sleep->setIconSize(QSize(16, 16));
    auto* sleeps = new QMenu(m_sleep);
    m_sleep->setMenu(sleeps);
    connect(sleeps, &QMenu::aboutToShow, this, [this, sleeps] { fillSleepMenu(sleeps); });
    more->addStretch(1);
    more->addWidget(m_speed);
    more->addWidget(m_sleep);
    more->addStretch(1);
    l->addLayout(more);
    m_problem = new QLabel;
    m_problem->setObjectName(QStringLiteral("Warning"));
    m_problem->setAlignment(Qt::AlignCenter);
    m_problem->setWordWrap(true);
    m_problem->setProperty("testId", "audioProblem");
    m_problem->hide();
    l->addWidget(m_problem);
    l->addStretch(1);

    m_right = new QWidget;
    auto* r = new QVBoxLayout(m_right);
    r->setContentsMargins(0, 0, 0, 0);
    r->setSpacing(8);
    auto* head = new QLabel(tr("CHAPTERS"));
    head->setObjectName(QStringLiteral("Muted"));
    head->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; letter-spacing: 1px;"));
    r->addWidget(head);
    m_chapters = new QListWidget;
    m_chapters->setObjectName(QStringLiteral("FramedList"));
    m_chapters->setFrameShape(QFrame::StyledPanel);
    m_chapters->setItemDelegate(new ChapterDelegate(&m_theme, m_chapters));
    m_chapters->setMouseTracking(true);
    m_chapters->setUniformItemSizes(true);
    m_chapters->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_chapters->setCursor(Qt::PointingHandCursor);
    m_chapters->setProperty("testId", "audioChapters");
    m_chapters->setMinimumHeight(140);   // three of them, and the rest by scrolling
    r->addWidget(m_chapters, 1);
    m_lay->addWidget(m_left, 1);
    m_lay->addWidget(m_right, 1);

    connect(m_chapters, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        m_player->goToChapter(m_chapters->row(it));
        m_player->play();
    });
    connect(m_chapters, &QListWidget::itemActivated, this, [this](QListWidgetItem* it) {
        if (m_chapters->row(it) != m_player->chapter()) m_player->goToChapter(m_chapters->row(it));
        m_player->play();
    });
    connect(m_line, &TimeLine::moved, this, [this](qint64 ms) {
        const int c = m_player->chapter();
        const Audiobook& b = m_player->book();
        m_player->goToTime((c >= 0 ? b.timeAt(b.chapters.at(c).from) : 0) + ms);
    });
    setTheme(m_theme);
}

void AudiobookPage::setTheme(const Theme& t)
{
    m_shownCover = 0;
    AudiobookControls::setTheme(t);
    m_line->setTheme(t);
    m_sleep->setIcon(icons::icon("moon", t.fg, 16));
    m_chapters->viewport()->update();
}

void AudiobookPage::showAll()
{
    const Audiobook& b = m_player->book();
    m_name->setText(title());
    m_problem->setText(m_player->problem());
    m_problem->setVisible(!m_player->problem().isEmpty());
    const QString key = m_player->path() + QLatin1Char('|') + QString::number(b.chapters.size()) + QLatin1Char('|') + QString::number(b.totalMs()) + title();
    if (key != m_shownBook) {
        m_shownBook = key;
        m_shownCover = 0;
        m_chapters->clear();
        for (int i = 0; i < b.chapters.size(); ++i) {
            auto* it = new QListWidgetItem(chapterName(b, i), m_chapters);
            const qint64 ms = b.chapterMs(i);
            it->setData(Qt::UserRole, ms > 0 ? clock(ms) : QString());
        }
    }
    placeParts();
    const int now = m_player->chapter();
    for (int i = 0; i < m_chapters->count(); ++i) {
        QListWidgetItem* it = m_chapters->item(i);
        if (it->data(Qt::UserRole + 1).toBool() == (i == now)) continue;
        it->setData(Qt::UserRole + 1, i == now);
        if (i == now) m_chapters->scrollToItem(it);
    }
    m_speed->setText(tr("Speed %1").arg(speedText()));
    const bool open = m_player->isOpen();
    m_chapters->setEnabled(open);
    m_speed->setEnabled(open);
    m_sleep->setEnabled(open);
}

void AudiobookPage::showTime()
{
    const Audiobook& b = m_player->book();
    const int c = m_player->chapter();
    const qint64 start = c >= 0 ? b.timeAt(b.chapters.at(c).from) : 0, length = c >= 0 ? b.chapterMs(c) : b.totalMs();
    const qint64 at = m_player->time() - start;
    m_line->setTime(at, length);
    m_at->setText(m_player->isOpen() ? clock(at) : QString());
    m_length->setText(m_player->isOpen() ? clock(length) : QString());
    QStringList what;
    if (!author().isEmpty()) what << author();
    if (m_player->isOpening()) what << tr("Opening…");
    else if (m_player->isOpen()) {
        if (c >= 0) what << tr("Chapter %1 of %2").arg(QLocale().toString(c + 1), QLocale().toString(b.chapters.size()));
        // At the speed it is heard at.
        what << (m_player->isFinished() ? tr("Finished") : timeLeft((b.totalMs() - m_player->time()) * 100 / qMax(1, m_player->speed())));
    }
    m_what->setText(what.join(QStringLiteral(" · ")));
    const QString sleep = sleepText();
    m_sleep->setText(sleep.isEmpty() ? tr("Sleep Timer") : tr("Sleep Timer: %1").arg(sleep));
}

void AudiobookPage::placeParts()
{
    // Beside each other, or in a narrow window the chapters below.
    const bool narrow = width() < 720;
    if ((m_lay->direction() == QBoxLayout::TopToBottom) != narrow) m_lay->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_left->setMaximumWidth(narrow ? QWIDGETSIZE_MAX : 460);
    const int side = narrow ? qBound(96, height() - 540, 180) : qBound(110, height() - 380, 260);
    if (side == m_shownCover) return;
    m_shownCover = side;
    m_cover->setPixmap(cover(m_player->book(), title(), author(), side, m_theme, devicePixelRatioF()));
}

void AudiobookPage::resizeEvent(QResizeEvent* e)
{
    AudiobookControls::resizeEvent(e);
    placeParts();
}

void AudiobookPage::keyPressEvent(QKeyEvent* e)
{
    switch (e->key()) {
    case Qt::Key_Space: m_player->toggle(); break;
    case Qt::Key_Left: m_player->skip(-15000); break;
    case Qt::Key_Right: m_player->skip(30000); break;
    case Qt::Key_PageUp: m_player->previousChapter(); break;
    case Qt::Key_PageDown: m_player->nextChapter(); break;
    case Qt::Key_Escape: emit leaveRequested(); break;
    default: AudiobookControls::keyPressEvent(e); return;
    }
    e->accept();
}

// ---------------------------------------------------------------- PlayerBar

PlayerBar::PlayerBar(AudiobookPlayer* player, QWidget* parent) : AudiobookControls(player, parent)
{
    setObjectName(QStringLiteral("Footer"));
    setAttribute(Qt::WA_StyledBackground);
    setProperty("testId", "playerBar");
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(16, 10, 14, 10);
    h->setSpacing(12);
    m_book = new QWidget;
    m_book->setCursor(Qt::PointingHandCursor);
    m_book->setToolTip(tr("Show the Audiobook"));
    m_book->setProperty("testId", "playerBook");
    m_book->installEventFilter(this);
    auto* b = new QHBoxLayout(m_book);
    b->setContentsMargins(0, 0, 0, 0);
    b->setSpacing(12);
    m_cover = new QLabel;
    m_cover->setFixedSize(48, 48);
    b->addWidget(m_cover);
    auto* words = new QVBoxLayout;
    words->setSpacing(1);
    m_name = new QLabel;
    m_name->setStyleSheet(QStringLiteral("font-weight: 600;"));
    m_chapter = new QLabel;
    m_chapter->setObjectName(QStringLiteral("Muted"));
    for (QLabel* l : {m_name, m_chapter}) {
        l->setTextFormat(Qt::PlainText);
        l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        words->addWidget(l);
    }
    m_name->setProperty("testId", "playerTitle");
    m_chapter->setProperty("testId", "playerChapter");
    b->addLayout(words, 1);
    m_book->setMinimumWidth(130);
    m_book->setMaximumWidth(280);
    h->addWidget(m_book, 3);
    h->addWidget(skipButton(true, "playerBack"));
    QToolButton* play = playButton(44);
    play->setProperty("testId", "playerPlay");
    h->addWidget(play);
    h->addWidget(skipButton(false, "playerOn"));
    auto* middle = new QVBoxLayout;
    middle->setSpacing(0);
    m_line = new TimeLine;
    m_line->setAccessibleName(tr("Place in the Chapter"));
    m_line->setProperty("testId", "playerLine");
    middle->addStretch(1);
    middle->addWidget(m_line);
    auto* times = new QHBoxLayout;
    m_at = new QLabel;
    m_at->setProperty("testId", "playerAt");
    m_length = new QLabel;
    for (QLabel* t : {m_at, m_length}) t->setObjectName(QStringLiteral("Muted"));
    times->addWidget(m_at);
    times->addStretch(1);
    times->addWidget(m_length);
    middle->addLayout(times);
    middle->addStretch(1);
    h->addLayout(middle, 4);
    m_chapters = new QPushButton(tr("Chapters"));
    m_chapters->setIconSize(QSize(16, 16));
    m_chapters->setProperty("testId", "playerChapters");
    auto* list = new QMenu(m_chapters);
    m_chapters->setMenu(list);
    connect(list, &QMenu::aboutToShow, this, &PlayerBar::fillChapterMenu);
    h->addWidget(m_chapters);
    m_speed = new QPushButton;
    m_speed->setToolTip(tr("Speed"));
    m_speed->setProperty("testId", "playerSpeed");
    auto* speeds = new QMenu(m_speed);
    m_speed->setMenu(speeds);
    connect(speeds, &QMenu::aboutToShow, this, [this, speeds] { fillSpeedMenu(speeds); });
    h->addWidget(m_speed);
    m_sleep = button("moon", tr("Sleep Timer"), "playerSleep", 20);
    auto* sleeps = new QMenu(m_sleep);
    connect(m_sleep, &QToolButton::clicked, this, [this, sleeps] {
        fillSleepMenu(sleeps);
        sleeps->popup(m_sleep->mapToGlobal(QPoint(0, -sleeps->sizeHint().height())));
    });
    h->addWidget(m_sleep);
    m_close = button("close", tr("Close the Audiobook"), "playerClose", 18);
    connect(m_close, &QToolButton::clicked, this, &PlayerBar::closeRequested);
    h->addWidget(m_close);
    connect(m_line, &TimeLine::moved, this, [this](qint64 ms) {
        const int c = m_player->chapter();
        const Audiobook& book = m_player->book();
        m_player->goToTime((c >= 0 ? book.timeAt(book.chapters.at(c).from) : 0) + ms);
    });
    setTheme(m_theme);
}

void PlayerBar::setTheme(const Theme& t)
{
    m_shownBook.clear();
    AudiobookControls::setTheme(t);
    m_line->setTheme(t);
    m_chapters->setIcon(icons::icon("toc", t.fg, 16));
}

void PlayerBar::fillChapterMenu()
{
    QMenu* menu = m_chapters->menu();
    menu->clear();
    const Audiobook& b = m_player->book();
    for (int i = 0; i < b.chapters.size(); ++i) {
        const qint64 ms = b.chapterMs(i);
        QString name = chapterName(b, i);
        if (name.size() > 60) name = name.left(58) + QStringLiteral("…");
        QAction* a = menu->addAction(name.replace(QLatin1Char('&'), QStringLiteral("&&")) + (ms > 0 ? QStringLiteral("\t") + clock(ms) : QString()), this, [this, i] {
            m_player->goToChapter(i);
            m_player->play();
        });
        a->setCheckable(true);
        a->setChecked(i == m_player->chapter());
    }
}

void PlayerBar::showAll()
{
    const Audiobook& b = m_player->book();
    const QString key = m_player->path() + title() + QString::number(b.cover.size());
    if (key != m_shownBook) {
        m_shownBook = key;
        m_cover->setPixmap(cover(b, title(), author(), 48, m_theme, devicePixelRatioF()));
    }
    const int c = m_player->chapter();
    const QString chapter = !m_player->problem().isEmpty() ? m_player->problem() : m_player->isOpening() ? tr("Opening…") : c >= 0 ? chapterName(b, c) : author();
    auto fit = [](QLabel* l, const QString& s) { l->setText(l->fontMetrics().elidedText(s, Qt::ElideRight, qMax(40, l->width()))); };
    fit(m_name, title());
    fit(m_chapter, chapter);
    m_book->setToolTip(title() + (chapter.isEmpty() ? QString() : QStringLiteral("\n") + chapter) + QStringLiteral("\n") + tr("Show the Audiobook"));
    m_chapters->setEnabled(b.chapters.size() > 1);
    m_speed->setText(speedText());
}

void PlayerBar::showTime()
{
    const Audiobook& b = m_player->book();
    const int c = m_player->chapter();
    const qint64 start = c >= 0 ? b.timeAt(b.chapters.at(c).from) : 0, length = c >= 0 ? b.chapterMs(c) : b.totalMs();
    const qint64 at = m_player->time() - start;
    m_line->setTime(at, length);
    m_at->setText(m_player->isOpen() ? clock(at) : QString());
    m_length->setText(m_player->isOpen() ? clock(length) : QString());
    const QString sleep = sleepText();
    m_sleep->setToolTip(sleep.isEmpty() ? tr("Sleep Timer") : tr("Sleep Timer: %1").arg(sleep));
}

bool PlayerBar::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == m_book && e->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
        emit pageRequested();
        return true;
    }
    return AudiobookControls::eventFilter(watched, e);
}

void PlayerBar::resizeEvent(QResizeEvent* e)
{
    AudiobookControls::resizeEvent(e);
    // A small window: the chapters are on the page, one click away.
    m_chapters->setVisible(width() >= 820);
    m_speed->setVisible(width() >= 640);
    QTimer::singleShot(0, this, [this] { showAll(); });   // the names fitted to their new width
}
