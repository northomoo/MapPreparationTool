#pragma once

#include <QDateTime>
#include <QImage>
#include <QRectF>
#include <QString>

namespace MapPreparationCore
{

// Metadata for a local image / GeoTIFF used as a file basemap.
struct LocalRasterInfo
{
  bool valid = false;
  QString path;
  QString fileName;
  qint64 fileSizeBytes = 0;
  QDateTime modified;
  int width = 0;
  int height = 0;
  int bandCount = 0;
  QString driver;
  QString crsAuth;   // e.g. EPSG:4326
  QString crsWkt;
  bool hasGeoTransform = false;
  double geoTransform[6] = {0, 1, 0, 0, 0, 1}; // GDAL GT
  double pixelSizeX = 0.0;
  double pixelSizeY = 0.0;
  // WGS84 geographic bounds when computable (left=west, top=north, right=east, bottom=south).
  bool hasWgs84Bounds = false;
  QRectF wgs84Bounds;
  QString error;
};

class LocalRaster
{
public:
  static QStringList supportedNameFilters();
  static QStringList supportedExtensions();
  static bool isSupportedFileName(const QString &fileName);

  // Probe file size/mtime always; GDAL gdalinfo when available for geo metadata.
  static LocalRasterInfo probe(const QString &path);

  static QString infoBlock(const LocalRasterInfo &info);
  static QString formatFileSize(qint64 bytes);

  // Load a displayable RGB image (Qt readers, or gdal_translate → PNG when needed).
  static QImage loadDisplayImage(const QString &path, int maxEdge = 4096, QString *errorOut = nullptr);

  // Crop/warp AOI to GeoTIFF via gdalwarp (requires GDAL). lonLatRect: west/north→east/south.
  static bool exportAoi(const QString &sourcePath,
                        const QRectF &lonLatRect,
                        const QString &outputPath,
                        int outputEpsg,
                        QString *errorOut = nullptr);
};

} // namespace MapPreparationCore
