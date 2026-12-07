// One statistics card's picture (the dashboard's tiles and an opened card's page): the card's figures drawn in the
// style chosen - a number, bars, a line, an area, horizontal bars, a donut, a table, a list or a calendar of days.
// Thin marks with rounded ends, one measure per chart (no second scale), a faint grid; hovering a mark says what it is
// (also as its tooltip). Painted, so it can be moved and slid cheaply.
#pragma once

#include "Theme.h"

#include "core/services/Dashboard.h"

#include <QWidget>

class StatChart : public QWidget {
    Q_OBJECT
public:
    explicit StatChart(QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    void setCard(const core::stats::Card& card, const QString& style);
    const core::stats::Card& card() const { return m_card; }
    QString style() const { return m_style; }
    // Large: an opened card's page (axis labels, every row of a list, a legend beside a donut); else a tile.
    void setLarge(bool on);
    QString textAt(const QPoint& p) const;   // what the mark under p is ("Tue 3 Dec: 12 min"); empty: none (tests too)

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    struct Mark {
        QRectF rect;
        QString text;
    };
    QColor series(int i) const;   // the categorical colors, in their fixed order
    QString valueText(double v) const;
    QString dayText(const QString& iso) const;
    void drawNumber(QPainter& p, const QRectF& r);
    void drawSeries(QPainter& p, const QRectF& r);
    void drawHBars(QPainter& p, const QRectF& r);
    void drawDonut(QPainter& p, const QRectF& r);
    void drawTable(QPainter& p, const QRectF& r);
    void drawCalendar(QPainter& p, const QRectF& r);

    Theme m_theme = Theme::midnight();
    core::stats::Card m_card;
    QString m_style;
    bool m_large = false;
    int m_hover = -1;
    mutable QList<Mark> m_marks;   // where each mark was drawn, for the hover
};
