// The audiobook's own page in the library, and the small bar at the window's bottom that stays when it is left (the owner's
// choice, 2026-12-28: "4B"): play, chapters, speed, a sleep timer. Both show the same AudiobookPlayer.
#pragma once

#include "AudiobookPlayer.h"
#include "Theme.h"

#include <QWidget>

class QLabel;
class QListWidget;
class QMenu;
class QPushButton;
class QToolButton;

// A line with the part played, that takes a click or a drag.
class TimeLine : public QWidget {
    Q_OBJECT
public:
    explicit TimeLine(QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    void setTime(qint64 ms, qint64 length);
    qint64 time() const { return m_ms; }
    qint64 length() const { return m_length; }
    QSize sizeHint() const override { return {200, 18}; }
    QSize minimumSizeHint() const override { return {60, 18}; }

signals:
    void moved(qint64 ms);      // let go there

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    qint64 at(double x) const;
    Theme m_theme = Theme::midnight();
    qint64 m_ms = 0, m_length = 0, m_drag = -1;
};

// What the page and the bar have in common: the book's name, the buttons and what they do.
class AudiobookControls : public QWidget {
    Q_OBJECT
public:
    AudiobookControls(AudiobookPlayer* player, QWidget* parent);
    virtual void setTheme(const Theme& t);
    // As the library names it (Project Gutenberg's list knows more than the files do).
    void setBook(const QString& title, const QString& author);
    QString title() const;
    QString author() const;
    static QString chapterName(const core::audio::Audiobook& b, int chapter);
    static QString timeLeft(qint64 ms);          // "1 h 42 min left"
    static QPixmap cover(const core::audio::Audiobook& b, const QString& title, const QString& author, int side, const Theme& t, qreal dpr);

protected:
    virtual void showAll() = 0;                  // the book, the chapter, playing or not
    virtual void showTime() = 0;
    void showEvent(QShowEvent* e) override;      // the time isn't drawn while hidden
    QToolButton* button(const char* icon, const QString& tip, const char* testId, int iconSize);
    QToolButton* skipButton(bool back, const char* testId);
    QToolButton* playButton(int side);
    void showPlaying();
    void fillSpeedMenu(QMenu* menu);
    void fillSleepMenu(QMenu* menu);
    QString speedText() const;
    QString sleepText() const;                   // empty while no timer is set

    AudiobookPlayer* m_player;
    Theme m_theme = Theme::midnight();
    QString m_title, m_author;

private:
    QList<QPair<QToolButton*, QByteArray>> m_buttons;
    QToolButton* m_play = nullptr;
};

class AudiobookPage : public AudiobookControls {
    Q_OBJECT
public:
    explicit AudiobookPage(AudiobookPlayer* player, QWidget* parent = nullptr);
    void setTheme(const Theme& t) override;
    QListWidget* chapters() const { return m_chapters; }

signals:
    void leaveRequested();                       // Esc

protected:
    void showAll() override;
    void showTime() override;
    void keyPressEvent(QKeyEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void placeParts();
    QWidget *m_left, *m_right;
    class QScrollArea* m_scroll;                 // in a very low window
    class QBoxLayout* m_lay;
    QLabel *m_cover, *m_name, *m_what, *m_at, *m_length, *m_problem;
    TimeLine* m_line;
    QPushButton *m_speed, *m_sleep;
    QListWidget* m_chapters;
    QString m_shownBook;                         // whose chapters and cover are shown
    int m_shownCover = 0;
};

class PlayerBar : public AudiobookControls {
    Q_OBJECT
public:
    explicit PlayerBar(AudiobookPlayer* player, QWidget* parent = nullptr);
    void setTheme(const Theme& t) override;

signals:
    void pageRequested();                        // its cover or name clicked
    void closeRequested();

protected:
    void showAll() override;
    void showTime() override;
    bool eventFilter(QObject* watched, QEvent* e) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void fillChapterMenu();
    QWidget* m_book;
    QLabel *m_cover, *m_name, *m_chapter, *m_at, *m_length;
    TimeLine* m_line;
    QPushButton *m_chapters, *m_speed;
    QToolButton *m_sleep, *m_close;
    QString m_shownBook;
};
