#include "HeadButtons.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>

HeadButtons::HeadButtons()
{
    setProperty("testId", "headButtons");
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(6);
    // Their own size, at the right, also with nothing beside them (a passage has no word at the left: they were
    // stretched across the whole pop-up).
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QPushButton* HeadButtons::button(const QString& text, const char* testId)
{
    auto* b = new QPushButton(text);
    b->setFocusPolicy(Qt::NoFocus);
    b->setCursor(Qt::PointingHandCursor);
    b->setProperty("testId", testId);
    b->setFixedHeight(30);
    b->setStyleSheet(QStringLiteral("QPushButton { padding: 2px 10px; font-size: 12px; }"));
    b->hide();
    return b;
}

void HeadButtons::add(QPushButton* b)
{
    m_row->addWidget(b);
}

void HeadButtons::fit(QHBoxLayout* head, int at, QHBoxLayout* below, int titleNeed, int available)
{
    bool any = false;
    for (int i = 0; i < m_row->count(); ++i)
        if (QWidget* w = m_row->itemAt(i)->widget(); w && !w->isHidden()) any = true;
    setVisible(any);
    if (!any) return;
    ensurePolished();
    for (QWidget* c : findChildren<QWidget*>()) c->ensurePolished();
    m_row->invalidate();
    const bool wantBelow = titleNeed + head->spacing() + sizeHint().width() > available;
    if (wantBelow == m_below) return;
    if (wantBelow) {
        head->removeWidget(this);
        below->addWidget(this);
    } else {
        below->removeWidget(this);
        head->insertWidget(at, this, 0, Qt::AlignTop | Qt::AlignRight);
    }
    m_below = wantBelow;
}

EngineRow::EngineRow(const QByteArray& testPrefix) : m_prefix(testPrefix)
{
    setProperty("testId", QString::fromLatin1(testPrefix + "Engines"));
    m_title = new QLabel(QObject::tr("Translate With"), this);
    m_title->setObjectName(QStringLiteral("Muted"));
    m_title->setStyleSheet(QStringLiteral("font-size: 12px;"));
    QSizePolicy p(QSizePolicy::Preferred, QSizePolicy::Fixed);
    p.setHeightForWidth(true);
    setSizePolicy(p);
    hide();
}

void EngineRow::setEngines(const QList<EngineChoice>& engines)
{
    m_engines = engines;
    qDeleteAll(m_buttons);
    m_buttons.clear();
    bool other = false;
    for (const EngineChoice& e : engines) {
        auto* b = new QPushButton(e.label, this);
        b->setObjectName(QStringLiteral("Chip"));
        b->setCheckable(true);
        b->setChecked(e.current);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        b->setProperty("testId", QString::fromLatin1(m_prefix + "Engine-") + e.key);
        b->setFixedHeight(30);
        b->setStyleSheet(QStringLiteral("QPushButton { padding: 2px 12px; font-size: 12px; border-radius: 15px; }"));
        b->setToolTip(e.current ? QObject::tr("This answer is from %1").arg(e.label) : QObject::tr("Translate this with %1").arg(e.label));
        // Queued: the answer that follows makes these buttons anew (one that came just before may have already).
        QObject::connect(b, &QPushButton::clicked, this, [this, b = QPointer<QPushButton>(b), e] {
            if (b) b->setChecked(e.current);
            if (!e.current && chosen) chosen(e.provider);
        }, Qt::QueuedConnection);
        b->show();
        m_buttons << b;
        other = other || !e.current;
    }
    setVisible(other);
    arrange(width(), true);
    updateGeometry();
}

int EngineRow::arrange(int w, bool move) const
{
    // The title, then the buttons, on as many lines as they need.
    const int gap = 6, line = 30;
    int x = 0, y = 0;
    m_title->ensurePolished();
    const int titleWidth = m_title->sizeHint().width();
    if (move) m_title->setGeometry(0, 0, titleWidth, line);
    x = titleWidth + gap + 4;
    for (QPushButton* b : m_buttons) {
        b->ensurePolished();
        const int bw = b->sizeHint().width();
        if (x > 0 && x + bw > w) {
            x = 0;
            y += line + gap;
        }
        if (move) b->setGeometry(x, y, bw, line);
        x += bw + gap;
    }
    return y + line;
}

QSize EngineRow::sizeHint() const
{
    int w = m_title->sizeHint().width() + 10;
    for (const QPushButton* b : m_buttons) w += b->sizeHint().width() + 6;
    return {w, 30};
}

QSize EngineRow::minimumSizeHint() const
{
    int w = m_title->sizeHint().width();
    for (const QPushButton* b : m_buttons) w = qMax(w, b->sizeHint().width());
    return {w, 30};
}

void EngineRow::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    arrange(width(), true);
}
