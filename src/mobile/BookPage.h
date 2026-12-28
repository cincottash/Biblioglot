// The reading surface of the touch app: the open book's page, or two pages side by side when the screen is wide
// enough (a tablet, a phone on its side; Text and Layout > Columns), drawn by the core's page renderer with the
// desktop's geometry (margins, the page width as the longest line). Turns a screen at a time (QML calls nextPage /
// previousPage from swipes), with the page-turn animation chosen in Text and Layout; selects the word under a long
// press, and reports the position so the app can save it.
//
// The screen is drawn into an image on the UI thread (the font engines belong to it) and the image is what the scene
// graph shows. The screens before and after are drawn ahead while the page is being read, so a turn shows a picture
// already made.
#pragma once

#include "core/layout/Layout.h"
#include "core/layout/PageRenderer.h"
#include "core/position/Position.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QSet>
#include <QTimer>
#include <QQuickPaintedItem>

#include <memory>

#include "MobileApp.h"

class QVariantAnimation;

class BookPage : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(MobileApp* app READ app WRITE setApp NOTIFY appChanged)
    Q_PROPERTY(bool ready READ isReady NOTIFY readyChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    // True while a finger is still making the selection: it doesn't blink then.
    Q_PROPERTY(bool steady READ isSteady WRITE setSteady NOTIFY steadyChanged)
    // 1, or 2 when two pages are side by side.
    Q_PROPERTY(int columns READ columns NOTIFY columnsChanged)
    Q_PROPERTY(bool animating READ isAnimating NOTIFY animatingChanged)
public:
    explicit BookPage(QQuickItem* parent = nullptr);

    MobileApp* app() const { return m_app; }
    void setApp(MobileApp* app);
    bool isReady() const;

    Q_INVOKABLE bool nextPage();
    Q_INVOKABLE bool previousPage();
    Q_INVOKABLE bool selectWordAt(qreal x, qreal y);   // item coordinates; false when there is no word there
    Q_INVOKABLE void selectSentence();                 // widens the selection to its sentence
    Q_INVOKABLE void clearSelection();
    // Extends the selection to the word under a point (dragging after a long press).
    Q_INVOKABLE void extendSelectionTo(qreal x, qreal y);
    // A tap on a link (follows it) or a picture (shows it full screen); false when there is neither there.
    Q_INVOKABLE bool tapAt(qreal x, qreal y);
    // Where the selected words are on the screen (item coordinates; empty: no selection showing), for the menu of what
    // to do with them, opened right above them (the owner's choice, 2026-12-19).
    Q_INVOKABLE QRectF selectionBox() const;

    bool hasSelection() const { return m_selEnd > m_selStart; }
    QString selectedText() const;
    QString selectionSentence() const;
    bool isSteady() const { return m_steady; }
    void setSteady(bool on);
    double selectionStrength() const;   // 0.2..1: the selection blinks (it's temporary)
    int selectionSpine() const { return m_selSpine; }
    int selectionStart() const { return m_selStart; }
    int selectionEnd() const { return m_selEnd; }

    // While a panel takes part of the page's width (a word's entry, on a phone held sideways), the narrower page shows
    // the selected words, not only the screen's beginning; let go, the page is where it was. The reading position
    // doesn't move meanwhile.
    Q_INVOKABLE void keepSelectionInView(bool on);

    void setPosition(const core::Position& p);
    core::Position position() const { return m_kept ? m_home : m_anchor; }
    core::Position screenStart() const;   // the start of the first page showing (position() can be on the second)
    core::Position screenEnd() const;     // the end of the last page showing
    int columns() const { return m_geo.columns; }
    bool lastMoveWasTurn() const { return m_lastMoveByTurn; }   // a swipe's turn, not a jump (reading statistics)
    bool isAnimating() const;
    void setTurnProgressForTests(double t);   // holds a running turn at this point (0..1)
    QImage screenImage() const { return m_image; }

    void paint(QPainter* painter) override;

signals:
    void appChanged();
    void readyChanged();
    void selectionChanged();
    void positionChanged();
    void steadyChanged();
    void columnsChanged();
    void animatingChanged();

protected:
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    // Where the pages go (as the desktop's page view): one or two columns of the same width, centered.
    struct Geometry {
        int columns = 1;
        float gap = 0, columnWidth = 0, left = 0, top = 14, pageHeight = 0;
    };
    Geometry geometryFor(const QSizeF& size) const;
    void applyParams();
    void onLayoutReady(int spine);
    void moveTo(const core::Position& p);
    bool turnTo(const core::Position& p, int direction);
    void render();
    // A screen's picture, from copies of all it needs (drawn on another thread for the screens ahead).
    struct ScreenJob {
        std::shared_ptr<const layout::ChapterLayout> cl;
        int first = 0;
        qreal dpr = 1;
        QSize size;
        MobileApp::Colors colors;
        std::vector<layout::Overlay> overlays;
        std::vector<std::pair<int, int>> wordMarks;
        QList<QPointF> origins;   // each column's top left
        QString key() const;
    };
    ScreenJob screenJob(const std::shared_ptr<const layout::ChapterLayout>& cl, int first) const;
    static QImage paintScreen(const ScreenJob& job);
    void prepareNeighbours();
    QHash<QString, QImage> m_ahead;   // screens drawn ahead (ScreenJob::key)
    QString m_imageKey;               // the screen showing
    static constexpr int kAheadDelayMs = 250;   // after a screen shows (and its turn ends), before drawing ahead
    std::shared_ptr<const layout::ChapterLayout> current() const;
    int firstPage(const layout::ChapterLayout& cl) const;   // the screen's first page
    QRectF columnRect(int i) const;
    int columnAt(const QPointF& pos) const;
    layout::Hit hitAt(const QPointF& pos, int* page = nullptr) const;
    int offsetAt(qreal x, qreal y, int* charOffset = nullptr) const;
    bool wordAt(int charOffset, int* start, int* end) const;

    MobileApp* m_app = nullptr;
    core::Position m_anchor;
    core::Position m_home;   // the reading position, while the page shows the selection (keepSelectionInView)
    bool m_kept = false;
    std::shared_ptr<const layout::ChapterLayout> m_shown;
    QImage m_image;
    QTimer m_blink;
    QElapsedTimer m_blinkClock;
    bool m_steady = false;
    void selectionMoved();
    Geometry m_geo;
    int m_selSpine = -1, m_selStart = 0, m_selEnd = 0, m_selAnchorStart = 0, m_selAnchorEnd = 0;
    // The page-turn animation: the screen before and after, drawn over each other while it runs.
    QVariantAnimation* m_turn = nullptr;
    QImage m_fromImage, m_toImage;
    int m_turnDir = 1;
    bool m_turning = false, m_lastMoveByTurn = false;
};
