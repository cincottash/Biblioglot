// One statistics card, drawn whole by the core's paintTile (the phone draws the same): its ground in its topic's color,
// its heading and what it shows. Hovering a mark says what it is (also as its tooltip).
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
    void setHovered(bool on);   // the pointer is on the card
    static core::stats::Look lookOf(const Theme& t) { return {t.bg, t.fg, t.muted, t.dark}; }
    const core::stats::Card& card() const { return m_card; }
    QString style() const { return m_style; }
    // Large: an opened card's page (no heading, the scale's values, bigger type, every row), as high as it needs.
    void setLarge(bool on);
    void setRoom(int height);   // what the page has left for it: a chart grows into it
    QString textAt(const QPoint& p) const;   // what the mark under p is ("Tue 3 Dec 2026: 12 min"); empty: none (tests too)

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    void fitHeight();

    Theme m_theme = Theme::midnight();
    core::stats::Card m_card;
    QString m_style;
    bool m_large = false, m_hovered = false;
    int m_hover = -1, m_room = 0;
    QList<core::stats::ChartMark> m_marks;   // where each mark was drawn, for the hover
};
