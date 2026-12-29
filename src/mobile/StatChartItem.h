// A statistics card on the phone (StatsPage), drawn whole as on the desktop (core::stats::paintTile), from the card QML
// gets from MobileApp::dashboard(). A tap asks what is under the finger (markAt): the page shows it.
#pragma once

#include "MobileApp.h"
#include "core/services/DashboardChart.h"

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QVariantMap>

class StatChartItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(StatChart)
    Q_PROPERTY(MobileApp* app READ app WRITE setApp NOTIFY changed)   // where the covers come from
    Q_PROPERTY(QVariantMap card READ card WRITE setCard NOTIFY changed)
    Q_PROPERTY(QString style READ style WRITE setStyle NOTIFY changed)
    Q_PROPERTY(bool large READ large WRITE setLarge NOTIFY changed)
    Q_PROPERTY(int hover READ hover WRITE setHover NOTIFY changed)
    Q_PROPERTY(QColor page MEMBER m_page NOTIFY changed)   // the theme: what the cards lie on, its text
    Q_PROPERTY(QColor fg MEMBER m_fg NOTIFY changed)
    Q_PROPERTY(QColor muted MEMBER m_muted NOTIFY changed)
    Q_PROPERTY(bool dark MEMBER m_dark NOTIFY changed)
    Q_PROPERTY(double textScale MEMBER m_textScale NOTIFY changed)   // the phone's font size (Theme.fontScale)
    Q_PROPERTY(QString shownStyle READ shownStyle NOTIFY changed)   // the style drawn (the chosen one, when it fits)
    Q_PROPERTY(double room MEMBER m_room NOTIFY changed)            // what the page has left for an opened card's chart
    Q_PROPERTY(double needed READ needed NOTIFY neededChanged)      // the height an opened card needs at its width
public:
    explicit StatChartItem(QQuickItem* parent = nullptr);
    void paint(QPainter* p) override;

    MobileApp* app() const { return m_app; }
    void setApp(MobileApp* app);
    QVariantMap card() const { return m_cardMap; }
    void setCard(const QVariantMap& card);
    QString style() const { return m_style; }
    void setStyle(const QString& style);
    bool large() const { return m_large; }
    void setLarge(bool on);
    int hover() const { return m_hover; }
    void setHover(int i);
    QString shownStyle() const { return core::stats::resolveStyle(m_card, m_style); }
    double needed() const { return m_needed; }

    // The mark under a point (item coordinates): its index, and what it says ("Tue 3 Dec 2026: 12 min"); -1 / empty: none.
    Q_INVOKABLE int markAt(qreal x, qreal y) const;
    Q_INVOKABLE QString markText(int index) const;

signals:
    void changed();
    void neededChanged();

private:
    void measure();
    void takeCovers();

    QPointer<MobileApp> m_app;
    QVariantMap m_cardMap;
    core::stats::Card m_card;
    QString m_style;
    bool m_large = false;
    double m_textScale = 1, m_needed = 0, m_room = 0;
    int m_hover = -1;
    QColor m_page = Qt::black, m_fg = Qt::white, m_muted = Qt::gray;
    bool m_dark = true;
    void refreshMarks() const;
    mutable QList<core::stats::ChartMark> m_marks;
    mutable bool m_marksStale = true;
};
