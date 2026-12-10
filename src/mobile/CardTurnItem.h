// A flashcard turning over, or giving way to the next card or the one before (WordsPage; the owner's request,
// 2026-12-09: animations "just like for the page turns"): pictures of the card before and after (QML's grabToImage),
// drawn as a page turn is (core/layout/PageTurn.h) at `progress` 0..1, eased by the chosen Motion.
#pragma once

#include <QColor>
#include <QImage>
#include <QQuickPaintedItem>

class CardTurnItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(CardTurn)
    Q_PROPERTY(QImage from READ from WRITE setFrom NOTIFY changed)
    Q_PROPERTY(QImage to READ to WRITE setTo NOTIFY changed)
    Q_PROPERTY(QString style MEMBER m_style NOTIFY changed)       // a page-turn style: slide, cover, fade, curl, uncover, flip, card
    Q_PROPERTY(QString motion MEMBER m_motion NOTIFY changed)     // a Motion key (smooth, even, bounce...)
    Q_PROPERTY(int direction MEMBER m_direction NOTIFY changed)   // 1 forward (the answer, the next card), -1 back
    Q_PROPERTY(qreal progress MEMBER m_progress NOTIFY changed)   // 0..1, not eased
    Q_PROPERTY(QColor background MEMBER m_bg NOTIFY changed)
    Q_PROPERTY(QColor line MEMBER m_line NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)
public:
    explicit CardTurnItem(QQuickItem* parent = nullptr);
    void paint(QPainter* p) override;

    QImage from() const { return m_from; }
    void setFrom(const QImage& img);
    QImage to() const { return m_to; }
    void setTo(const QImage& img);

signals:
    void changed();

private:
    QImage scaledToItem(const QImage& img) const;
    QImage m_from, m_to;
    QString m_style = QStringLiteral("card"), m_motion = QStringLiteral("smooth");
    int m_direction = 1;
    qreal m_progress = 0;
    QColor m_bg, m_line;
    bool m_dark = false;
};
