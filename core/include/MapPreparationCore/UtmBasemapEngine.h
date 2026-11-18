#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QString>
#include <QVector>

class QNetworkAccessManager;

namespace MapPreparationCore
{

// Viewport request in UTM meters → warped RGB image (Web Mercator tiles → UTM).
// Limits: max ~64 source tiles; intended for AOI views (not full-planet UTM cache).
struct UtmRenderRequest
{
  int generation = 0;
  int zone = 32;
  bool northern = true;
  double westE = 0;
  double eastE = 0;
  double southN = 0;
  double northN = 0;
  int outWidth = 0;
  int outHeight = 0;
  QString basemapId = QStringLiteral("osm");
  qreal opacity = 1.0;
};

class UtmBasemapEngine : public QObject
{
  Q_OBJECT
public:
  explicit UtmBasemapEngine(QObject *parent = nullptr);

  // Cancel in-flight work and start a new viewport render.
  void requestRender(const UtmRenderRequest &req);

  static int suggestSlippyZoom(double metersPerPixel, double midLatDeg, int zMin, int zMax);
  static QRectF geographicCoverage(double westE, double eastE, double southN, double northN,
                                   int zone, bool northern);

  // "gdalwarp" | "cpu" | empty before first warp.
  QString lastWarpBackend() const
  {
    return m_lastWarpBackend;
  }

signals:
  void renderFinished(const QImage &image, const UtmRenderRequest &req);
  void renderFailed(const QString &error, const UtmRenderRequest &req);
  void renderProgress(const QString &message);

private:
  void fetchTiles();
  void onTileFinished();
  void warpAndEmit();
  QImage buildMercatorMosaic(double *mercWestOut, double *mercNorthOut, double *mercPixelSizeOut) const;
  QImage warpCpu() const;
  QRgb sampleMosaicBilinear(double worldX, double worldY) const;

  QNetworkAccessManager *m_nam = nullptr;
  UtmRenderRequest m_req;
  int m_slippyZoom = 12;
  int m_pending = 0;
  int m_failed = 0;
  int m_tileX0 = 0;
  int m_tileY0 = 0;
  int m_tileX1 = 0;
  int m_tileY1 = 0;
  QHash<QString, QImage> m_tiles;
  bool m_busy = false;
  int m_activeGeneration = 0;
  QString m_lastWarpBackend;
};

} // namespace MapPreparationCore
