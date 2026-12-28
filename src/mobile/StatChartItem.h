// A statistics card's picture on the phone (StatsPage): the same drawing as the desktop's (core::stats::paintCard), from
// the card QML gets from MobileApp::dashboard(). A tap asks what is under the finger (markAt): the page shows it.
#pragma once

#include "core/services/DashboardChart.h"

#include <QColor>
#include <QQuickPaintedItem>
#include <QVariantMap>

class StatChartItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(StatChart)
    Q_PROPERTY(QVariantMap card READ card WRITE setCard NOTIFY changed)
    Q_PROPERTY(QString style READ style WRITE setStyle NOTIFY changed)
    Q_PROPERTY(bool large READ large WRITE setLarge NOTIFY changed)
    Q_PROPERTY(int hover READ hover WRITE setHover NOTIFY changed)
    Q_PROPERTY(QColor fg MEMBER m_fg NOTIFY changed)
    Q_PROPERTY(QColor muted MEMBER m_muted NOTIFY changed)
    Q_PROPERTY(QColor line MEMBER m_line NOTIFY changed)
    Q_PROPERTY(QColor accent MEMBER m_accent NOTIFY changed)
    Q_PROPERTY(QColor behind MEMBER m_behind NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)
    Q_PROPERTY(double textScale MEMBER m_textScale NOTIFY changed)   // the phone's font size (Theme.fontScale)
    Q_PROPERTY(QString shownStyle READ shownStyle NOTIFY changed)   // the style drawn (the chosen one, when it fits)
public:
    explicit StatChartItem(QQuickItem* parent = nullptr);
    void paint(QPainter* p) override;

    QVariantMap card() const { return m_cardMap; }
    void setCard(const QVariantMap& card);
    QString style() const { return m_style; }
    void setStyle(const QString& style);
    bool large() const { return m_large; }
    void setLarge(bool on);
    int hover() const { return m_hover; }
    void setHover(int i);
    QString shownStyle() const { return core::stats::resolveStyle(m_card, m_style); }

    // The mark under a point (item coordinates): its index, and what it says ("Tue 3 Dec 2026: 12 min"); -1 / empty: none.
    Q_INVOKABLE int markAt(qreal x, qreal y) const;
    Q_INVOKABLE QString markText(int index) const;

signals:
    void changed();

private:
    QVariantMap m_cardMap;
    core::stats::Card m_card;
    QString m_style;
    bool m_large = false;
    double m_textScale = 1;
    int m_hover = -1;
    QColor m_fg = Qt::white, m_muted = Qt::gray, m_line = Qt::darkGray, m_accent = QColor(0xe0, 0xa8, 0x4c), m_behind = Qt::black;
    bool m_dark = true;
    void refreshMarks() const;
    mutable QList<core::stats::ChartMark> m_marks;
    mutable bool m_marksStale = true;
};
