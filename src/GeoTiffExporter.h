#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QString>

class QNetworkAccessManager;

// Downloads basemap tiles for a WGS84 bbox, stitches/crops to the requested
// longest-side resolution, and writes GeoTIFF or a pragmatic Cloud Optimized
// GeoTIFF (tiled + overviews + IFDs-before-data layout). No GDAL.
class GeoTiffExporter : public QObject
{
    Q_OBJECT
public:
    enum class Format {
        GeoTiff,
        Cog
    };

    explicit GeoTiffExporter(QObject *parent = nullptr);

    // detailZoom >= 0: download tiles at that slippy zoom (clamped to basemap).
    // detailZoom < 0: pick zoom from longestSidePx (legacy auto).
    // longestSidePx is always applied as a longest-side output cap (downscale only
    // when the mosaic exceeds it; never upscales when detailZoom is set).
    void exportRectangle(const QRectF &lonLatRect,
                         int longestSidePx,
                         const QString &outputPath,
                         const QString &basemapId = QStringLiteral("osm"),
                         Format format = Format::GeoTiff,
                         int detailZoom = -1);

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

    QNetworkAccessManager *m_nam = nullptr;
    QRectF m_rect;
    int m_longestSide = 1024;
    int m_zoom = 2;
    bool m_capOnly = false; // true when detailZoom was explicit: only downscale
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
