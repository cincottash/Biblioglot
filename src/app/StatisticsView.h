// Statistics (Go > Statistics): a dashboard of cards (the owner's request, 2026-12-07: "stats on just about every single
// thing ... lots of options to choose what is displayed and how ... an interactive dashboard where I can drill into
// various cards ... which I can move around with animations"; its colors and pictures: the look chosen on 2026-12-29). A
// sentence sums the days up; under it every card of core::stats::dashboard(): over the last 7, 30, 90 or 365 days or all
// time, for every book or one. Cards are dragged into any order (the others slide out of the way, as Red Dawn's cards
// do), made wide or narrow, hidden, shown as bars, a line, an area, a number, a table, a donut... (each card's menu, or
// Customize for all of them), and opened: one large chart, buttons for the others, and three figures under it. The layout
// is kept in the settings; Lock Cards stops the dragging.
#pragma once

#include "Settings.h"
#include "StatChart.h"
#include "Theme.h"

#include "core/services/Dashboard.h"
#include "core/services/Statistics.h"

#include <QFrame>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <functional>

class QBoxLayout;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QMenu;
class QPropertyAnimation;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QToolButton;
class QVBoxLayout;

// One card on the dashboard, drawn by its chart; its menu (how it is shown, wide or narrow, hide, open) comes up in the
// corner with the pointer on it, and with a right-click. A click opens it; dragging it moves it (the grid does that).
class StatTile : public QWidget {
    Q_OBJECT
public:
    explicit StatTile(QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    void setCard(const core::stats::Card& card, const QString& style);
    QString id() const { return m_chart->card().id; }
    StatChart* chart() const { return m_chart; }
    QToolButton* menuButton() const { return m_menu; }

signals:
    void menuRequested(const QPoint& global);

protected:
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    void colorMenu();

    Theme m_theme = Theme::midnight();
    QToolButton* m_menu;
    StatChart* m_chart;
};

// The cards in rows as wide as the window allows, each as wide as what it shows needs (core::stats::arrange), in the
// order chosen. Unless locked, a card is dragged with the pointer: a see-through copy follows it, an outlined spot shows
// where it will land and the other cards slide out of its way (moves at most 60 times a second); near the top or bottom
// the page scrolls.
class CardGrid : public QWidget {
    Q_OBJECT
public:
    explicit CardGrid(QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    // The cards shown, in order, and which of them are wide. Cards no longer shown are hidden (not deleted: the view
    // owns them).
    void setTiles(const QList<StatTile*>& tiles, const QList<bool>& wide, bool animate);
    void setLocked(bool on) { m_locked = on; }
    bool locked() const { return m_locked; }
    QStringList order() const;
    int columns() const { return m_columns; }
    QRect slotOf(StatTile* t) const;              // where a card sits (or will, once it has slid there)
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override;
    QSize sizeHint() const override { return {900, heightForWidth(900)}; }
    QSize minimumSizeHint() const override { return {240, 0}; }
    bool dragging() const { return m_drag != nullptr; }
    static constexpr int kSlideMs = 180;

signals:
    void tileClicked(StatTile* tile);
    void orderChanged(const QStringList& ids);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;      // while dragging (the grid has the pointer)
    void mouseReleaseEvent(QMouseEvent* e) override;

private:
    void watch(QWidget* w);
    core::stats::Places places(int w) const;
    void relayout(bool animate);
    void startDrag();
    void dragStep();               // the throttled move: the spot follows the pointer, the others slide
    void finishDrag();
    QScrollArea* scrollArea() const;

    Theme m_theme = Theme::midnight();
    QList<StatTile*> m_tiles;
    QList<bool> m_wide;
    QList<QRect> m_rects;          // m_tiles' places
    mutable QHash<int, int> m_heights;   // width -> height, for the cards as they are
    int m_columns = 1;
    bool m_locked = false;
    QHash<QWidget*, QPointer<QPropertyAnimation>> m_anims;
    // The drag: the card pressed, where (global), the point inside it; the card moving, its see-through copy, the
    // pointer's last place (global), the place of the last move and the card that came under the pointer by it (so
    // cards of different sizes don't flip back and forth).
    QPointer<StatTile> m_press;
    QPoint m_pressGlobal, m_pressOffset;
    StatTile* m_drag = nullptr;
    StatTile* m_under = nullptr;
    QLabel* m_ghost = nullptr;
    QPoint m_pointer, m_lastMove;
    QStringList m_orderBefore;
    QTimer m_step;
};

// The figures under an opened card's chart, next to each other, equally high.
class StatFacts : public QWidget {
    Q_OBJECT
public:
    using QWidget::QWidget;
    void setTheme(const Theme& t);
    void setFacts(const QList<core::stats::Card>& facts);
    const QList<core::stats::Card>& facts() const { return m_facts; }

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    static constexpr int kGap = 14;
    double cardWidth() const;
    void fitHeight();

    Theme m_theme = Theme::midnight();
    QList<core::stats::Card> m_facts;
};

class StatisticsView : public QWidget {
    Q_OBJECT
public:
    StatisticsView(core::Library* library, Settings& settings, QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    void setToday(std::function<QDate()> today) { m_today = std::move(today); }   // tests
    void refresh();

    // The cards (tests and the phone's twin): every card computed, by id; its tile; the one opened (empty: none).
    const core::stats::Card* card(const QString& id) const;
    QString cardValue(const QString& id) const;
    StatTile* tile(const QString& id) const { return m_tileById.value(id); }
    CardGrid* grid() const { return m_grid; }
    void openCard(const QString& id);
    void closeCard();
    QString openedCard() const { return m_opened; }
    QString headline() const { return m_headlineText; }   // the sentence over the cards, its figures in <b>
    StatChart* openedChart() const { return m_bigChart; }
    StatFacts* openedFacts() const { return m_facts; }
    QStringList openedCharts() const;                    // the buttons' charts, by key
    void setOpenedChart(const QString& key);             // the chart the opened card shows (the card on the page stays as it is)
    // The choices (the toolbar's and Customize's; tests use them directly too).
    void setRangeDays(int days);
    void setBook(int bookId);
    void setCardShown(const QString& id, bool shown);
    void setCardStyle(const QString& id, const QString& style);
    void setCardWide(const QString& id, bool wide);
    void setLocked(bool on);
    void resetLayout();
    QString styleOf(const QString& id) const;
    bool wideOf(const QString& id) const;
    bool shownOf(const QString& id) const;
    // Every style's name ("Bars", "Horizontal Bars"...).
    static QString styleName(const QString& style);
    // A card's menu (Open, Show As, Wide, Move to the Start or End, Hide); the caller owns it (tests read it unopened).
    QMenu* tileMenu(const QString& id, QWidget* parent);

signals:
    void backRequested();
    void openBookRequested(int bookId);
    void settingsChanged();

protected:
    void keyPressEvent(QKeyEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    QStringList orderedIds() const;
    void fitPage();                // the page's margins, by the room there is
    void fitChart();               // the opened card's chart, by the room there is
    void showHeadline();
    void placeTiles(bool animate);
    void fillDetail();
    void fillCustomize();
    void syncCustomize();          // Customize's boxes follow the settings
    void showTileMenu(StatTile* t, const QPoint& global);
    static void setPair(QStringList& list, const QString& id, const QString& value);   // "id=value", replaced
    static QString pairValue(const QStringList& list, const QString& id);

    core::Library* m_library;
    Settings& m_settings;
    std::function<QDate()> m_today;
    QList<core::stats::Card> m_cards;
    QList<core::stats::Card> m_defaults;   // every card without figures: titles, kinds, the default order
    QHash<QString, StatTile*> m_tileById;
    Theme m_theme = Theme::midnight();
    QString m_opened;
    bool m_filling = false;

    QToolButton* m_back;
    QWidget* m_bar;
    QLabel* m_heading;
    QWidget* m_ranges;             // 7 Days, 30 Days, 90 Days, Year, All
    QButtonGroup* m_range;
    QComboBox* m_book;
    QString m_headlineText;
    QLabel* m_headline;
    QBoxLayout* m_body;            // the page: the sentence, the cards
    QBoxLayout* m_detailBody;
    QScrollArea* m_detailScroll;
    QToolButton* m_lock;
    QToolButton* m_customize;
    QStackedWidget* m_pages;
    QScrollArea* m_scroll;
    QLabel* m_empty;
    CardGrid* m_grid;
    QWidget* m_panel;              // Customize
    QVBoxLayout* m_panelList;
    QHash<QString, QCheckBox*> m_showBoxes, m_wideBoxes;
    QHash<QString, QComboBox*> m_styleBoxes;
    // The card opened.
    QToolButton* m_detailBack;
    QToolButton* m_detailPrevious;
    QToolButton* m_detailNext;
    QLabel* m_detailTitle;
    QLabel* m_detailAbout;
    QWidget* m_detailStyles;
    QList<QPushButton*> m_styleChips;
    StatChart* m_bigChart;
    StatFacts* m_facts;
};
