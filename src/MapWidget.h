#pragma once

#include <QHash>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSet>
#include <QWidget>

class MapWidget : public QWidget
{
    Q_OBJECT
public:
    explicit MapWidget(QWidget *parent = nullptr);

    QRectF selectionLonLat() const; // WGS84; null rect if none / invalid
    bool hasValidSelection() const; // west<east and north>south
    QString basemapId() const { return m_basemapId; }

    void setBasemapId(const QString &id); // "osm" | "esri" (google deferred)
    void setShowUtmZones(bool show);
    bool showUtmZones() const { return m_showUtmZones; }

signals:
    void selectionChanged(const QRectF &lonLatRect); // empty = cleared

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    enum class DragMode { None, Pan, Select, Resize };
    enum class Handle {
        None = 0,
        NW, N, NE,
        E,
        SE, S, SW,
        W
    };

    QPointF screenToWorld(const QPoint &screen) const;
    QPointF worldToScreen(const QPointF &world) const;
    QPointF screenToLonLat(const QPoint &screen) const;

    QRect selectionScreenRect() const;
    QRect handleRect(Handle h, const QRect &sel) const;
    Handle hitTestHandle(const QPoint &pos) const;
    void applyHandleDrag(Handle h, const QPointF &lonLat);
    static Qt::CursorShape cursorForHandle(Handle h);

    void requestVisibleTiles();
    void fetchTile(int z, int x, int y);
    void drawUtmOverlay(QPainter &p) const;
    void drawMouseHud(QPainter &p) const;
    void drawSelection(QPainter &p) const;
    static QString tileKey(int z, int x, int y);

    static constexpr int kHandleSize = 10;
    static constexpr int kHandleHitSlop = 6;

    QNetworkAccessManager m_nam;
    QHash<QString, QImage> m_tiles;
    QSet<QString> m_inflight;

    int m_zoom = 3;
    QPointF m_centerLonLat{-20.0, 30.0}; // lon, lat
    QString m_basemapId = QStringLiteral("osm");
    bool m_showUtmZones = false;

    DragMode m_dragMode = DragMode::None;
    Handle m_activeHandle = Handle::None;
    Handle m_hoverHandle = Handle::None;
    QPoint m_lastMousePos;
    QPoint m_selectStart;
    QPoint m_selectCurrent;
    bool m_hasSelection = false;
    QRectF m_selectionLonLat; // left=west, top=north, right=east, bottom=south

    bool m_mouseOnMap = false;
    QPointF m_mouseLonLat; // lon, lat
};
