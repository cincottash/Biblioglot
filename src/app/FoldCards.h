// A page's sections as framed cards (the owner's request, 2026-12-16, for Practice's start page: "redesign it to follow
// the format and style of the rest of the app and my other preferences"): each has a title bar with its name, a line
// saying what is inside while it is folded, and Hide / Show at the right; folding never removes the card. The cards of
// a column are dragged by their title bars into any order (the owner: "make sure on the practice screen I can drag the
// windows around like we did on other projects"), as the Statistics cards: a see-through copy follows the pointer, the
// card's place is outlined, and the others slide out of the way.
#pragma once

#include <QFrame>
#include <QHash>
#include <QList>
#include <QPointer>
#include <QStringList>

class QLabel;
class QPropertyAnimation;
class QPushButton;
class QVBoxLayout;

class FoldCard : public QFrame {
    Q_OBJECT
public:
    FoldCard(const QString& id, const QString& title, QWidget* parent = nullptr);
    QString id() const { return m_id; }
    QVBoxLayout* body() const { return m_bodyLay; }   // what the card holds
    void setSummary(const QString& text);              // beside the title while folded
    void setFolded(bool on);
    bool folded() const { return m_folded; }
    QWidget* titleBar() const { return m_bar; }
    QPushButton* foldButton() const { return m_fold; }

signals:
    void foldedChanged(bool folded);

private:
    QString m_id;
    bool m_folded = false;
    QWidget* m_bar;
    QLabel* m_title;
    QLabel* m_summary;
    QPushButton* m_fold;
    QWidget* m_body;
    QVBoxLayout* m_bodyLay;
};

class CardColumn : public QWidget {
    Q_OBJECT
public:
    explicit CardColumn(QWidget* parent = nullptr);
    void addCard(FoldCard* card);
    QList<FoldCard*> cards() const { return m_cards; }
    FoldCard* card(const QString& id) const;
    // The order by id; ids it doesn't name keep their places after the named ones.
    void setOrder(const QStringList& ids);
    QStringList order() const;
    // As a drag does it (tests, and the keyboard): the card to that place, the others sliding.
    void moveCard(const QString& id, int to);
    bool dragging() const { return m_drag != nullptr; }
    static constexpr int kSlideMs = 180;

signals:
    void orderChanged(const QStringList& ids);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;   // the title bars: a press and a move drag the card

private:
    void place(FoldCard* card, int to, bool animate);
    void startDrag();
    void dragTo(const QPoint& global);
    void finishDrag();

    QVBoxLayout* m_lay;
    QList<FoldCard*> m_cards;
    QHash<QWidget*, QPointer<QPropertyAnimation>> m_anims;
    QPointer<FoldCard> m_press;
    QPoint m_pressGlobal, m_pressOffset;
    FoldCard* m_drag = nullptr;
    QLabel* m_ghost = nullptr;
    QStringList m_orderBefore;
};
