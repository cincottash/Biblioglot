#include "FoldCards.h"

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

FoldCard::FoldCard(const QString& id, const QString& title, QWidget* parent) : QFrame(parent), m_id(id)
{
    setObjectName(QStringLiteral("SettingsCard"));   // the framed card of the Settings pages
    setAttribute(Qt::WA_StyledBackground);
    setProperty("testId", (QStringLiteral("card-") + id).toLatin1());
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 6, 14, 6);
    lay->setSpacing(0);
    m_bar = new QWidget;
    m_bar->setProperty("testId", (QStringLiteral("cardBar-") + id).toLatin1());
    m_bar->setCursor(Qt::OpenHandCursor);
    m_bar->setToolTip(tr("Drag to move this section"));
    auto* bar = new QHBoxLayout(m_bar);
    bar->setContentsMargins(0, 4, 0, 4);
    bar->setSpacing(10);
    m_title = new QLabel(title);
    m_title->setObjectName(QStringLiteral("Muted"));
    m_title->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 600; letter-spacing: 1px;"));
    bar->addWidget(m_title);
    m_summary = new QLabel;
    m_summary->setObjectName(QStringLiteral("Muted"));
    m_summary->setStyleSheet(QStringLiteral("font-size: 12px;"));
    m_summary->setProperty("testId", (QStringLiteral("cardSummary-") + id).toLatin1());
    m_summary->hide();
    bar->addWidget(m_summary, 1);
    bar->addStretch(0);
    m_fold = new QPushButton;
    m_fold->setObjectName(QStringLiteral("Link"));
    m_fold->setCursor(Qt::PointingHandCursor);
    m_fold->setFocusPolicy(Qt::NoFocus);
    m_fold->setProperty("testId", (QStringLiteral("cardFold-") + id).toLatin1());
    bar->addWidget(m_fold);
    lay->addWidget(m_bar);
    m_body = new QWidget;
    m_bodyLay = new QVBoxLayout(m_body);
    m_bodyLay->setContentsMargins(0, 6, 0, 8);
    m_bodyLay->setSpacing(8);
    lay->addWidget(m_body);
    connect(m_fold, &QPushButton::clicked, this, [this] { setFolded(!m_folded); });
    m_folded = true;
    setFolded(false);
}

void FoldCard::setSummary(const QString& text)
{
    m_summary->setText(text);
    m_summary->setVisible(m_folded && !text.isEmpty());
}

void FoldCard::setFolded(bool on)
{
    // The arrows as in the owner's other apps: Hide ▾ on an open card, Show ▴ on a folded one.
    m_fold->setText(on ? tr("Show ▴") : tr("Hide ▾"));
    m_fold->setToolTip(on ? tr("Show this section") : tr("Fold this section to its title"));
    if (on == m_folded) return;
    m_folded = on;
    m_body->setVisible(!on);
    m_summary->setVisible(on && !m_summary->text().isEmpty());
    emit foldedChanged(on);
}

CardColumn::CardColumn(QWidget* parent) : QWidget(parent)
{
    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(0, 0, 0, 0);
    m_lay->setSpacing(12);
}

void CardColumn::addCard(FoldCard* card)
{
    m_cards << card;
    m_lay->addWidget(card);
    card->titleBar()->installEventFilter(this);
}

FoldCard* CardColumn::card(const QString& id) const
{
    for (FoldCard* c : m_cards)
        if (c->id() == id) return c;
    return nullptr;
}

QStringList CardColumn::order() const
{
    QStringList ids;
    for (const FoldCard* c : m_cards) ids << c->id();
    return ids;
}

void CardColumn::setOrder(const QStringList& ids)
{
    int at = 0;
    for (const QString& id : ids)
        if (FoldCard* c = card(id)) place(c, at++, false);
}

void CardColumn::moveCard(const QString& id, int to)
{
    FoldCard* c = card(id);
    if (!c) return;
    const QStringList before = order();
    place(c, qBound(0, to, int(m_cards.size()) - 1), isVisible());
    if (order() != before) emit orderChanged(order());
}

void CardColumn::place(FoldCard* card, int to, bool animate)
{
    const int from = int(m_cards.indexOf(card));
    if (from < 0 || from == to) return;
    // Where each card is now (one still sliding: where it has got to), then where the layout puts it.
    QHash<FoldCard*, QPoint> was;
    for (FoldCard* c : std::as_const(m_cards)) was.insert(c, c->pos());
    m_cards.move(from, to);
    m_lay->removeWidget(card);
    m_lay->insertWidget(to, card);
    m_lay->activate();
    for (FoldCard* c : std::as_const(m_cards)) {
        if (QPropertyAnimation* running = m_anims.value(c)) running->stop();
        if (!animate || c == m_drag || c == card || c->pos() == was.value(c)) continue;
        auto* slide = new QPropertyAnimation(c, "pos", c);
        slide->setDuration(kSlideMs);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->setStartValue(was.value(c));
        slide->setEndValue(c->pos());
        m_anims.insert(c, slide);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    }
}

bool CardColumn::eventFilter(QObject* o, QEvent* e)
{
    auto* bar = qobject_cast<QWidget*>(o);
    auto* card = bar ? qobject_cast<FoldCard*>(bar->parentWidget()) : nullptr;
    if (!card) return QWidget::eventFilter(o, e);
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* m = static_cast<QMouseEvent*>(e);
        if (m->button() != Qt::LeftButton) break;
        m_press = card;
        m_pressGlobal = m->globalPosition().toPoint();
        m_pressOffset = card->mapFromGlobal(m_pressGlobal);
        break;
    }
    case QEvent::MouseMove: {
        auto* m = static_cast<QMouseEvent*>(e);
        if (!m_press || !(m->buttons() & Qt::LeftButton)) break;
        const QPoint at = m->globalPosition().toPoint();
        if (!m_drag && (at - m_pressGlobal).manhattanLength() >= QApplication::startDragDistance()) startDrag();
        if (m_drag) dragTo(at);
        return m_drag != nullptr;
    }
    case QEvent::MouseButtonRelease:
        if (m_drag) {
            finishDrag();
            m_press = nullptr;
            return true;
        }
        m_press = nullptr;
        break;
    default:
        break;
    }
    return QWidget::eventFilter(o, e);
}

void CardColumn::startDrag()
{
    if (!m_press || m_cards.size() < 2) return;
    m_drag = m_press;
    m_orderBefore = order();
    // A see-through copy follows the pointer; the card itself, faint, marks where it will land.
    const QPixmap picture = m_drag->grab();
    QPixmap faint(picture.size());
    faint.setDevicePixelRatio(picture.devicePixelRatio());
    faint.fill(Qt::transparent);
    {
        QPainter p(&faint);
        p.setOpacity(0.85);
        p.drawPixmap(0, 0, picture);
    }
    m_ghost = new QLabel(this);
    m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_ghost->setPixmap(faint);
    m_ghost->setFixedSize(m_drag->size());
    m_ghost->move(m_drag->pos());
    m_ghost->show();
    m_ghost->raise();
    auto* dim = new QGraphicsOpacityEffect(m_drag);
    dim->setOpacity(0.3);
    m_drag->setGraphicsEffect(dim);
    m_drag->titleBar()->setCursor(Qt::ClosedHandCursor);
}

void CardColumn::dragTo(const QPoint& global)
{
    if (!m_drag || !m_ghost) return;
    const int y = qBound(-m_ghost->height() / 2, mapFromGlobal(global).y() - m_pressOffset.y(), height() - m_ghost->height() / 2);
    m_ghost->move(m_drag->x(), y);
    // Its place: before every other card whose middle (as the others stack without it) is below the pointer; by the
    // pointer, not the copy's middle, so a tall card goes above a short one too, and by the others alone, so the cards
    // don't flip back and forth as they make room.
    const int pointer = mapFromGlobal(global).y();
    int to = 0, top = 0;
    for (const FoldCard* c : std::as_const(m_cards)) {
        if (c == m_drag) continue;
        if (top + c->height() / 2 < pointer) ++to;
        top += c->height() + m_lay->spacing();
    }
    place(m_drag, to, true);
    m_ghost->raise();
    // Near the top or bottom of a page that scrolls: it scrolls along.
    for (QWidget* w = parentWidget(); w; w = w->parentWidget())
        if (auto* scroll = qobject_cast<QScrollArea*>(w)) {
            const QPoint in = m_ghost->mapTo(scroll->widget(), QPoint(0, m_ghost->height() / 2));
            scroll->ensureVisible(in.x(), in.y(), 0, 60);
            break;
        }
}

void CardColumn::finishDrag()
{
    if (!m_drag) return;
    m_drag->setGraphicsEffect(nullptr);
    m_drag->titleBar()->setCursor(Qt::OpenHandCursor);
    delete m_ghost;
    m_ghost = nullptr;
    m_drag = nullptr;
    if (order() != m_orderBefore) emit orderChanged(order());
}
