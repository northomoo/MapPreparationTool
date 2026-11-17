#pragma once

#include <QHash>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QWidget>

// Native OSM slippy-map widget (stand-in for QWebEngineView + Leaflet on MinGW).
class MapWidget : public QWidget
{
    Q_OBJECT
public:
    explicit MapWidget(QWidget *parent = nullptr);

    QRectF selectionLonLat() const; // WGS84; null rect if none / invalid
    bool hasValidSelection() const; // west<east and north>south

    void setBasemapId(const QString &id); // only "osm" is active for MVP

signals:
    void selectionChanged(const QRectF &lonLatRect); // empty = cleared

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    enum class DragMode { None, Pan, Select };

    QPointF screenToWorld(const QPoint &screen) const;
    QPointF worldToScreen(const QPointF &world) const;
    QPointF screenToLonLat(const QPoint &screen) const;

    void requestVisibleTiles();
    void fetchTile(int z, int x, int y);
    static QString tileKey(int z, int x, int y);

    QNetworkAccessManager m_nam;
    QHash<QString, QImage> m_tiles;
    QSet<QString> m_inflight;

    int m_zoom = 3;
    QPointF m_centerLonLat{-20.0, 30.0}; // lon, lat
    QString m_basemapId = QStringLiteral("osm");

    DragMode m_dragMode = DragMode::None;
    QPoint m_lastMousePos;
    QPoint m_selectStart;
    QPoint m_selectCurrent;
    bool m_hasSelection = false;
    QRectF m_selectionLonLat; // normalized lon/lat (left=west, top=north, right=east, bottom=south)
};
