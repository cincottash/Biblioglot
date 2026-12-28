#include "SegmentedTabs.h"

#include "Icons.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QStyle>

SegmentedTabs::SegmentedTabs(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("Segmented"));
    setAttribute(Qt::WA_StyledBackground);
    m_lay = new QHBoxLayout(this);
    m_lay->setContentsMargins(4, 4, 4, 4);
    m_lay->setSpacing(4);
    // The pill behind the chosen section (made first, so the sections paint over it).
    m_pill = new QWidget(this);
    m_pill->setObjectName(QStringLiteral("SegmentPill"));
    m_pill->setAttribute(Qt::WA_StyledBackground);
    m_pill->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_pill->hide();
    m_slide = new QPropertyAnimation(m_pill, "geometry", this);
    m_slide->setDuration(180);
    m_slide->setEasingCurve(QEasingCurve::OutCubic);
    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);
    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) {
        placePill(true);
        paintIcons();
        emit currentChanged(id);
    });
}

QPushButton* SegmentedTabs::addTab(const char* icon, const QString& text, const char* testId)
{
    auto* b = new QPushButton(text);
    b->setObjectName(QStringLiteral("Segment"));
    b->setCheckable(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    b->setIconSize(QSize(17, 17));
    b->setProperty("testId", testId);
    const int index = int(m_tabs.size());
    m_group->addButton(b, index);
    m_lay->addWidget(b);
    m_tabs << b;
    m_icons << QByteArray(icon);
    // Checked from outside (setChecked): the pill follows, without the slide when hidden.
    connect(b, &QPushButton::toggled, this, [this](bool on) {
        if (!on) return;
        placePill(isVisible());
        paintIcons();
    });
    if (index == 0) b->setChecked(true);
    paintIcons();
    return b;
}

void SegmentedTabs::setText(int index, const QString& text)
{
    if (QPushButton* b = m_tabs.value(index)) b->setText(text);
    fit();
    placePill(false);
}

void SegmentedTabs::setCurrent(int index)
{
    if (QPushButton* b = m_tabs.value(index)) b->setChecked(true);
}

int SegmentedTabs::current() const { return m_group->checkedId(); }

void SegmentedTabs::setTheme(const Theme& t)
{
    m_theme = t;
    paintIcons();
}

void SegmentedTabs::setStretched(bool on)
{
    for (QPushButton* b : m_tabs) b->setSizePolicy(on ? QSizePolicy::Expanding : QSizePolicy::Preferred, QSizePolicy::Fixed);
    setSizePolicy(on ? QSizePolicy::Expanding : QSizePolicy::Maximum, QSizePolicy::Fixed);
}

void SegmentedTabs::setUsualWidth(int px)
{
    m_usualWidth = px;
    updateGeometry();
}

void SegmentedTabs::setFitting(bool on)
{
    if (on == m_fitting) return;
    m_fitting = on;
    updateGeometry();
    fit();
}

int SegmentedTabs::namesWidth(int around) const
{
    const QMargins m = m_lay->contentsMargins();
    int w = m.left() + m.right() + 2 * frameWidth() + m_lay->spacing() * qMax(0, int(m_tabs.size()) - 1);
    for (const QPushButton* b : m_tabs) {
        QFont f = b->font();
        f.setWeight(QFont::DemiBold);   // the style sheet's
        w += QFontMetrics(f).horizontalAdvance(b->text()) + around;
    }
    return w;
}

void SegmentedTabs::fit()
{
    // The icon, the gap beside it and the wide padding (Theme.cpp's Segment), while there is room for them.
    const bool tight = m_fitting && width() < namesWidth(17 + 4 + 2 * 16 + 2);
    if (tight == m_tight) return;
    m_tight = tight;
    for (QPushButton* b : std::as_const(m_tabs)) {
        b->setProperty("tight", tight);
        b->style()->unpolish(b);
        b->style()->polish(b);
        b->updateGeometry();
    }
    paintIcons();
}

QSize SegmentedTabs::sizeHint() const
{
    const QSize names = QFrame::sizeHint();
    return QSize(qMax(names.width(), m_usualWidth), names.height());
}

QSize SegmentedTabs::minimumSizeHint() const
{
    const QSize names = QFrame::minimumSizeHint();
    return m_fitting ? QSize(namesWidth(2 * 5 + 4), names.height()) : names;
}

void SegmentedTabs::paintIcons()
{
    // The chosen section's icon in the text color on the accent; the others muted, as their names.
    // (A section made without an icon has none: Practice's Show First and Answer.)
    for (int i = 0; i < int(m_tabs.size()); ++i)
        if (!m_icons[i].isEmpty())
            m_tabs[i]->setIcon(m_tight ? QIcon() : icons::icon(m_icons[i].constData(), m_tabs[i]->isChecked() ? m_theme.accentFg : m_theme.muted));
}

void SegmentedTabs::placePill(bool animate)
{
    QPushButton* b = m_tabs.value(current());
    if (!b) {
        m_pill->hide();
        return;
    }
    layout()->activate();
    const QRect to = b->geometry();
    m_pill->lower();
    if (!m_pill->isVisible() || !animate || to.isEmpty()) {
        m_slide->stop();
        m_pill->setGeometry(to);
        m_pill->show();
        return;
    }
    m_slide->stop();
    m_slide->setStartValue(m_pill->geometry());
    m_slide->setEndValue(to);
    m_slide->start();
}

void SegmentedTabs::resizeEvent(QResizeEvent* e)
{
    QFrame::resizeEvent(e);
    fit();
    placePill(false);
}

void SegmentedTabs::showEvent(QShowEvent* e)
{
    QFrame::showEvent(e);
    placePill(false);
}
