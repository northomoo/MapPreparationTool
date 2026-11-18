#pragma once

#include <MapPreparationUi/MapWidget.h>

#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>

namespace MapPreparationCore
{
class UtmBasemapEngine;
struct UtmRenderRequest;
}

// Tab-2 canvas: pan/zoom in UTM meters; basemap = Mercator tiles warped into zone CRS.
class UtmMapWidget : public QWidget
{
  Q_OBJECT
public:
  explicit UtmMapWidget(QWidget *parent = nullptr);

  void setUtmCrs(int zone, bool northern);
  int utmZone() const
  {
    return m_zone;
  }
  bool utmNorthern() const
  {
    return m_northern;
  }
  int utmEpsg() const;

  void setLayers(const QVector<BasemapLayer> &layers);
  QVector<BasemapLayer> layers() const
  {
    return m_layers;
  }

  // Selection in WGS84 (same convention as MapWidget); drawn in UTM after transform.
  void setSelectionLonLat(const QRectF &lonLatRect);
  void clearSelection();
  QRectF selectionLonLat() const
  {
    return m_hasSelection ? m_selectionLonLat : QRectF();
  }

  // Fit camera to lon/lat rect projected into current UTM zone; triggers render.
  void fitSelection(const QRectF &lonLatRect, int marginPx = 48);
  void configureForSelection(const QRectF &lonLatRect);

  QString statusText() const;

signals:
  void statusMessage(const QString &message);
  void crsChanged();

protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void leaveEvent(QEvent *event) override;

private:
  struct UtmRect
  {
    double westE = 0;
    double eastE = 0;
    double southN = 0;
    double northN = 0;
    bool valid = false;
  };

  void scheduleRender();
  void startLayerStackRender();
  void renderNextLayer();
  void onLayerFinished(const QImage &image, const MapPreparationCore::UtmRenderRequest &req);
  void onLayerFailed(const QString &error, const MapPreparationCore::UtmRenderRequest &req);

  QPointF screenToUtm(const QPoint &screen) const;
  QPoint utmToScreen(double easting, double northing) const;
  UtmRect projectLonLatRect(const QRectF &lonLatRect) const;
  QRect selectionScreenRect() const;
  void drawBasemap(QPainter &p) const;
  void drawSelection(QPainter &p) const;
  void drawHud(QPainter &p) const;
  void drawGrid(QPainter &p) const;
  QRectF currentViewRect() const; // westE,northN → eastE,southN as QRectF(left,top,w,h) with top=north

  MapPreparationCore::UtmBasemapEngine *m_engine = nullptr;
  QTimer m_debounce;

  int m_zone = 32;
  bool m_northern = true;
  double m_centerE = 500000.0;
  double m_centerN = 5400000.0;
  double m_metersPerPixel = 50.0; // UTM meters per screen pixel

  QVector<BasemapLayer> m_layers;
  QImage m_warped; // last complete composite
  QRectF m_warpedView; // left=westE, top=northN, right=eastE, bottom=southN
  int m_renderGeneration = 0;
  int m_layerIndex = 0;
  QVector<BasemapLayer> m_renderLayers; // visible bottom→top for in-flight stack
  QImage m_compositeInFlight;
  bool m_rendering = false;

  bool m_hasSelection = false;
  QRectF m_selectionLonLat;

  bool m_panning = false;
  QPoint m_lastMousePos;
  bool m_mouseOnMap = false;
  QPointF m_mouseUtm; // easting, northing
};
