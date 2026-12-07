// One statistics card's picture (the dashboard's tiles and an opened card's page), drawn by the core's paintCard (the
// phone draws the same): a number, bars, a line, an area, horizontal bars, a donut, a table, a list or a calendar of
// days. Hovering a mark says what it is (also as its tooltip).
#pragma once

#include "Theme.h"

#include "core/services/Dashboard.h"
#include "core/services/DashboardChart.h"

#include <QWidget>

class StatChart : public QWidget {
    Q_OBJECT
public:
    explicit StatChart(QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    void setCard(const core::stats::Card& card, const QString& style);
    const core::stats::Card& card() const { return m_card; }
    QString style() const { return m_style; }
    // Large: an opened card's page (the scale's values, bigger type, every row it fits); else a tile.
    void setLarge(bool on);
    QString textAt(const QPoint& p) const;   // what the mark under p is ("Tue 3 Dec 2026: 12 min"); empty: none (tests too)

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    Theme m_theme = Theme::midnight();
    core::stats::Card m_card;
    QString m_style;
    bool m_large = false;
    int m_hover = -1;
    QList<core::stats::ChartMark> m_marks;   // where each mark was drawn, for the hover
};
