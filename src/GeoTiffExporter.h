#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QString>

class QNetworkAccessManager;

// Downloads OSM tiles covering a WGS84 bbox, stitches/crops to the requested
// longest-side resolution, and writes an uncompressed RGB GeoTIFF with EPSG:4326
// geotransform. No GDAL dependency — tags are written manually.
class GeoTiffExporter : public QObject
{
    Q_OBJECT
public:
    explicit GeoTiffExporter(QObject *parent = nullptr);

    // Asynchronous export. Emits finished() or failed().
    void exportRectangle(const QRectF &lonLatRect,
                         int longestSidePx,
                         const QString &outputPath);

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

    QNetworkAccessManager *m_nam = nullptr;
    QRectF m_rect;
    int m_longestSide = 1024;
    int m_zoom = 2;
    QString m_outputPath;
    int m_pending = 0;
    int m_failedTiles = 0;
    QHash<QString, QImage> m_tiles;
    int m_tileX0 = 0;
    int m_tileY0 = 0;
    int m_tileX1 = 0;
    int m_tileY1 = 0;
};
