// A line icon's shape (an SVG path on a 24×24 grid, Icon.qml) drawn into a picture by Qt's painter, as the desktop app's
// icons are. A picture shows on every phone: Qt Quick's own curves, drawn by the graphics chip, left most icons out on
// Android 9.
#pragma once

#include <QColor>
#include <QQuickPaintedItem>
#include <QString>

class IconShape : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(bool filled READ isFilled WRITE setFilled NOTIFY filledChanged)
public:
    explicit IconShape(QQuickItem* parent = nullptr);

    QString path() const { return m_path; }
    void setPath(const QString& path);
    QColor color() const { return m_color; }
    void setColor(const QColor& color);
    bool isFilled() const { return m_filled; }
    void setFilled(bool filled);

    void paint(QPainter* painter) override;

signals:
    void pathChanged();
    void colorChanged();
    void filledChanged();

private:
    QString m_path;
    QColor m_color = Qt::black;
    bool m_filled = false;
};
