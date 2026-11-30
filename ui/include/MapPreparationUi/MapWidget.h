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
#include <QString>
#include <QVector>
#include <QWidget>

struct BasemapLayer
{
  QString id;
  bool visible = true;
  qreal opacity = 1.0; // 0..1
  // Absolute path for local file: basemaps (empty for XYZ layers).
  QString filePath;
};

class MapWidget : public QWidget
{
  Q_OBJECT
public:
  enum class ProjectionMode
  {
    WebMercator, // tiles + view in EPSG:3857 (actual display CRS)
    UtmFocus     // still Web Mercator tiles; UTM zone grid + CRS readout emphasized
  };

  explicit MapWidget(QWidget *parent = nullptr);

  QRectF selectionLonLat() const; // WGS84; null rect if none / invalid
  bool hasValidSelection() const; // west<east and north>south
  void setSelectionLonLat(const QRectF &lonLatRect);
  void clearSelection();
  void fitLonLatRect(const QRectF &lonLatRect, int marginPx = 40);

  // Download / zoom source = topmost checked (visible) layer.
  QString basemapId() const;
  QVector<BasemapLayer> layers() const
  {
    return m_layers;
  }
  void setLayers(const QVector<BasemapLayer> &layers);
  void setLayerOpacity(const QString &id, qreal opacity);
  void setLayerVisible(const QString &id, bool visible);

  ProjectionMode projectionMode() const
  {
    return m_projectionMode;
  }
  int focusUtmZone() const
  {
    return m_focusUtmZone;
  }
  bool focusUtmNorthern() const
  {
    return m_focusUtmNorthern;
  }
  QString projectionStatusText() const;

  void setShowUtmZones(bool show);
  bool showUtmZones() const
  {
    return m_showUtmZones;
  }
  void setShowExtentLabel(bool show);
  bool showExtentLabel() const
  {
    return m_showExtentLabel;
  }
  void setProjectionMode(ProjectionMode mode);

  int zoom() const
  {
    return m_zoom;
  }
  void setZoom(int zoom); // clamped to active basemap min/max
  int basemapMinZoom() const;
  int basemapMaxZoom() const;

  // Current view center (lon, lat).
  QPointF centerLonLat() const
  {
    return m_centerLonLat;
  }

  // Pan/zoom map to WGS84 point (lon, lat). Optional zoom override (>=0).
  void goToLonLat(double lonDeg, double latDeg, int zoom = -1);

signals:
  void selectionChanged(const QRectF &lonLatRect); // empty = cleared
  // Emitted only after a successful second-double-click commit (not resize/move/KML).
  void selectionCommitted(const QRectF &lonLatRect);
  void projectionChanged();
  void zoomChanged(int zoom);
  void viewChanged(); // pan/zoom — viewport changed
  void layersChanged();

protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseDoubleClickEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void leaveEvent(QEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;
  void keyReleaseEvent(QKeyEvent *event) override;

private:
  enum class DragMode
  {
    None,
    Pan,
    Select,
    Resize,
    Move
  };
  enum class Handle
  {
    None = 0,
    NW,
    N,
    NE,
    E,
    SE,
    S,
    SW,
    W
  };

  QPointF screenToWorld(const QPoint &screen) const;
  QPointF worldToScreen(const QPointF &world) const;
  QPointF screenToLonLat(const QPoint &screen) const;

  QRect selectionScreenRect() const;
  QRect handleRect(Handle h, const QRect &sel) const;
  Handle hitTestHandle(const QPoint &pos) const;
  bool hitTestSelectionBody(const QPoint &pos) const;
  void applyHandleDrag(Handle h, const QPointF &lonLat, bool square);
  void applySelectionMove(const QPointF &deltaLonLat);
  QRectF makeSquareLonLat(const QPointF &anchorLonLat, const QPointF &cursorLonLat, Handle h) const;
  void updateFocusUtmFromView();
  static Qt::CursorShape cursorForHandle(Handle h);

  void requestVisibleTiles();
  void fetchTile(const QString &basemapId, int z, int x, int y);
  void drawBasemapLayers(QPainter &p) const;
  void drawFileLayer(QPainter &p, const BasemapLayer &layer) const;
  void ensureFileLayerCache(const BasemapLayer &layer) const;
  void drawUtmOverlay(QPainter &p) const;
  void drawUtmFocusGrid(QPainter &p) const;
  void drawUtmZoneEdgeLabel(QPainter &p) const;
  void drawScaleBar(QPainter &p) const;
  void drawMouseHud(QPainter &p) const;
  void drawSelection(QPainter &p) const;
  void drawExtentLabel(QPainter &p, const QRect &selScreen) const;
  void drawProjectionBadge(QPainter &p) const;
  void beginSelectAt(const QPoint &pos);
  void commitSelectAt(const QPoint &pos, bool square);
  void cancelSelect();
  static QString tileKey(const QString &basemapId, int z, int x, int y);
  static QString formatExtentKm(double widthM, double heightM);

  static constexpr int kHandleSize = 10;
  static constexpr int kHandleHitSlop = 6;

  struct FileLayerCache
  {
    QString path;
    QImage image;
    QRectF wgs84Bounds; // west/north → east/south
    bool hasBounds = false;
    bool attempted = false;
  };

  QNetworkAccessManager m_nam;
  QHash<QString, QImage> m_tiles;
  QSet<QString> m_inflight;
  mutable QHash<QString, FileLayerCache> m_fileCache;

  int m_zoom = 3;
  QPointF m_centerLonLat{-20.0, 30.0}; // lon, lat
  QVector<BasemapLayer> m_layers;
  bool m_showUtmZones = true;
  bool m_showExtentLabel = true;
  ProjectionMode m_projectionMode = ProjectionMode::WebMercator;
  int m_focusUtmZone = 33;
  bool m_focusUtmNorthern = true;

  DragMode m_dragMode = DragMode::None;
  Handle m_activeHandle = Handle::None;
  Handle m_hoverHandle = Handle::None;
  QPoint m_lastMousePos;
  QPoint m_selectStart;
  QPoint m_selectCurrent;
  QPointF m_moveLastLonLat;
  bool m_hasSelection = false;
  QRectF m_selectionLonLat; // left=west, top=north, right=east, bottom=south

  bool m_mouseOnMap = false;
  QPointF m_mouseLonLat; // lon, lat
  bool m_spaceDown = false; // Space+LMB pans instead of drawing
};
