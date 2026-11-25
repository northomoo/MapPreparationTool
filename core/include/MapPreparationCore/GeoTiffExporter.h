#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QString>

class QNetworkAccessManager;

// Downloads basemap tiles for a WGS84 bbox at Detail Level zoom, stitches/crops
// the tile mosaic (native pixel size — no longest-side cap), and writes GeoTIFF
// or a pragmatic Cloud Optimized GeoTIFF. No GDAL.
class GeoTiffExporter : public QObject
{
  Q_OBJECT
public:
  enum class Format
  {
    GeoTiff,
    Cog
  };

  explicit GeoTiffExporter(QObject *parent = nullptr);

  // detailZoom: slippy zoom for the export mosaic (clamped to basemap min/max).
  // Output size = cropped tile mosaic at that zoom (no pixel max cap).
  // outputEpsg: GeoTIFF CRS tags / geotransform (default Web Mercator 3857).
  // Mosaic pixels stay tile-native (Mercator); UTM tags use an axis-aligned
  // corner bbox in the chosen zone (no warp) — suitable for small AOIs.
  void exportRectangle(const QRectF &lonLatRect,
             const QString &outputPath,
             const QString &basemapId = QStringLiteral("osm"),
             Format format = Format::GeoTiff,
             int detailZoom = 15,
             int outputEpsg = 3857);

signals:
  void progress(const QString &message);
  void finished(const QString &outputPath);
  void failed(const QString &error);

private:
  void startTileDownloads();
  void onTileFinished();
  bool stitchAndWrite();
  bool writeGeoTiff(const QImage &image,
            double west, double north,
            double pixelSizeX, double pixelSizeY,
            const QString &path);
  bool writeCog(const QImage &image,
          double west, double north,
          double pixelSizeX, double pixelSizeY,
          const QString &path);
  bool computeOutputGeoref(int width, int height,
               double *westOut, double *northOut,
               double *pixelSizeXOut, double *pixelSizeYOut) const;

  QNetworkAccessManager *m_nam = nullptr;
  QRectF m_rect;
  int m_zoom = 2;
  int m_outputEpsg = 3857;
  QString m_outputPath;
  QString m_basemapId = QStringLiteral("osm");
  Format m_format = Format::GeoTiff;
  int m_pending = 0;
  int m_failedTiles = 0;
  QHash<QString, QImage> m_tiles;
  int m_tileX0 = 0;
  int m_tileY0 = 0;
  int m_tileX1 = 0;
  int m_tileY1 = 0;
};
