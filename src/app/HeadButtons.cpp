#include "HeadButtons.h"

#include "Icons.h"

#include <QHBoxLayout>
#include <QPushButton>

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

void HeadButtons::setGemini(QPushButton* b, GeminiButton mode, const QString& original, const QColor& fg)
{
    switch (mode) {
    case GeminiButton::Hidden:
        b->hide();
        return;
    case GeminiButton::Ask:
        b->setText(QObject::tr("Ask Gemini"));
        b->setIcon(icons::sparkle());
        b->setToolTip(QObject::tr("Translate this again with Gemini (Gemini is otherwise kept for Explain This Sentence)"));
        break;
    case GeminiButton::ShowOriginal:
        b->setText(QObject::tr("Show Original"));
        b->setIcon(icons::icon("undo", fg, 16));
        b->setToolTip(original.isEmpty() ? QObject::tr("Back to the first answer")
                                         : QObject::tr("Back to the answer from %1").arg(original));
        break;
    case GeminiButton::ShowGemini:
        b->setText(QObject::tr("Show Gemini"));
        b->setIcon(icons::sparkle());
        b->setToolTip(QObject::tr("Gemini's answer again (not asked again)"));
        break;
    }
    b->show();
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
