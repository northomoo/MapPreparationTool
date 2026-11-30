#pragma once

#include <QImage>
#include <QString>

namespace MapPreparationCore
{

// Discover QGIS / OSGeo4W GDAL (MSVC build) for subprocess warps.
// No hard link to GDAL libs — MinGW app + QGIS GDAL are ABI-incompatible.
struct GdalPaths
{
  bool valid = false;
  QString root;           // e.g. C:/Program Files/QGIS 4.2.3
  QString gdalwarp;       // .../bin/gdalwarp.exe
  QString gdalTranslate;  // .../bin/gdal_translate.exe (optional)
  QString gdalInfo;       // .../bin/gdalinfo.exe (optional)
  QString binDir;
  QString gdalData;       // GDAL_DATA
  QString gdalDriverPath; // GDAL_DRIVER_PATH
  QString projData;       // PROJ_DATA (and PROJ_LIB)
  QString version;        // from `gdalwarp --version` when probed
};

class GdalTools
{
public:
  // Cached discovery (re-scan with forceRefresh).
  static GdalPaths detect(bool forceRefresh = false);

  static QString summary(const GdalPaths &p);

  // Warp a Web Mercator (EPSG:3857) RGB mosaic into a UTM viewport.
  // westE/eastE/southN/northN and out size define the target georeferenced window.
  // On failure returns a null QImage and sets *errorOut when provided.
  static QImage warpMercatorToUtm(const QImage &mercatorMosaic,
                                  double mercWest,
                                  double mercNorth,
                                  double mercPixelSize, // meters/px (>0); north-up
                                  int utmEpsg,
                                  double westE,
                                  double eastE,
                                  double southN,
                                  double northN,
                                  int outWidth,
                                  int outHeight,
                                  QString *errorOut = nullptr);
};

} // namespace MapPreparationCore
