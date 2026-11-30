#include <MapPreparationCore/LocalRaster.h>
#include <MapPreparationCore/GdalTools.h>
#include <MapPreparationCore/TileMath.h>

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtMath>
#include <cmath>

namespace MapPreparationCore
{

namespace
{

QProcessEnvironment gdalEnv(const GdalPaths &gdal)
{
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("PATH"),
             gdal.binDir + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
  env.insert(QStringLiteral("GDAL_DATA"), gdal.gdalData);
  if (!gdal.gdalDriverPath.isEmpty())
  {
    env.insert(QStringLiteral("GDAL_DRIVER_PATH"), gdal.gdalDriverPath);
  }
  env.insert(QStringLiteral("PROJ_DATA"), gdal.projData);
  env.insert(QStringLiteral("PROJ_LIB"), gdal.projData);
  return env;
}

bool runGdalTool(const GdalPaths &gdal,
                 const QString &exe,
                 const QStringList &args,
                 QByteArray *stdoutOut,
                 QString *errorOut,
                 int timeoutMs = 120000)
{
  if (!gdal.valid || exe.isEmpty() || !QFileInfo::exists(exe))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("GDAL tool not available.");
    }
    return false;
  }
  QProcess proc;
  proc.setProcessEnvironment(gdalEnv(gdal));
  proc.start(exe, args);
  if (!proc.waitForStarted(5000))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Failed to start %1").arg(exe);
    }
    return false;
  }
  if (!proc.waitForFinished(timeoutMs))
  {
    proc.kill();
    if (errorOut)
    {
      *errorOut = QStringLiteral("%1 timed out.").arg(QFileInfo(exe).fileName());
    }
    return false;
  }
  if (stdoutOut)
  {
    *stdoutOut = proc.readAllStandardOutput();
  }
  if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
  {
    if (errorOut)
    {
      const QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
      *errorOut = QStringLiteral("%1 failed (%2): %3")
                    .arg(QFileInfo(exe).fileName())
                    .arg(proc.exitCode())
                    .arg(err.isEmpty() ? QStringLiteral("no stderr") : err);
    }
    return false;
  }
  return true;
}

QString authFromWktOrProj(const QJsonObject &coordSys)
{
  if (coordSys.isEmpty())
  {
    return QString();
  }
  // Prefer id.authority + id.code when present (GDAL JSON).
  const QJsonObject id = coordSys.value(QStringLiteral("id")).toObject();
  const QString authority = id.value(QStringLiteral("authority")).toString();
  const QJsonValue codeVal = id.value(QStringLiteral("code"));
  if (!authority.isEmpty() && !codeVal.isUndefined() && !codeVal.isNull())
  {
    return authority + QLatin1Char(':') + codeVal.toVariant().toString();
  }
  const QString name = coordSys.value(QStringLiteral("name")).toString();
  if (!name.isEmpty())
  {
    return name;
  }
  const QString wkt = coordSys.value(QStringLiteral("wkt")).toString();
  if (wkt.contains(QStringLiteral("WGS 84"), Qt::CaseInsensitive)
      || wkt.contains(QStringLiteral("WGS84"), Qt::CaseInsensitive))
  {
    return QStringLiteral("WGS 84");
  }
  return wkt.left(80);
}

bool computeCornerLonLat(const LocalRasterInfo &info,
                         double col,
                         double row,
                         double *lonOut,
                         double *latOut)
{
  if (!info.hasGeoTransform || info.width < 1 || info.height < 1)
  {
    return false;
  }
  const double *gt = info.geoTransform;
  const double x = gt[0] + col * gt[1] + row * gt[2];
  const double y = gt[3] + col * gt[4] + row * gt[5];

  const QString auth = info.crsAuth.toUpper();
  if (auth.contains(QStringLiteral("EPSG:4326")) || auth == QStringLiteral("WGS 84")
      || auth.contains(QStringLiteral("CRS84")))
  {
    // Geographic: x=lon, y=lat (north-up GeoTIFF convention).
    *lonOut = x;
    *latOut = y;
    return true;
  }
  if (auth.contains(QStringLiteral("EPSG:3857")) || auth.contains(QStringLiteral("EPSG:900913"))
      || auth.contains(QStringLiteral("WEB MERCATOR")) || auth.contains(QStringLiteral("PSEUDO-MERCATOR")))
  {
    const double lon = x / 20037508.342789244 * 180.0;
    const double lat = qRadiansToDegrees(2.0 * std::atan(std::exp(y / 20037508.342789244 * M_PI))
                                         - M_PI / 2.0);
    *lonOut = lon;
    *latOut = lat;
    return true;
  }
  // Unknown projected CRS — leave unset (display/export still use gdalwarp with source SRS).
  return false;
}

void fillWgs84BoundsIfPossible(LocalRasterInfo *info)
{
  if (!info || !info->hasGeoTransform)
  {
    return;
  }
  double lons[4];
  double lats[4];
  const double corners[4][2] = {
    {0.0, 0.0},
    {static_cast<double>(info->width), 0.0},
    {static_cast<double>(info->width), static_cast<double>(info->height)},
    {0.0, static_cast<double>(info->height)},
  };
  for (int i = 0; i < 4; ++i)
  {
    if (!computeCornerLonLat(*info, corners[i][0], corners[i][1], &lons[i], &lats[i]))
    {
      return;
    }
  }
  double west = lons[0];
  double east = lons[0];
  double north = lats[0];
  double south = lats[0];
  for (int i = 1; i < 4; ++i)
  {
    west = qMin(west, lons[i]);
    east = qMax(east, lons[i]);
    north = qMax(north, lats[i]);
    south = qMin(south, lats[i]);
  }
  info->wgs84Bounds = TileMath::normalizeLonLatRect(QRectF(QPointF(west, north), QPointF(east, south)));
  info->hasWgs84Bounds = TileMath::isValidLonLatRect(info->wgs84Bounds);
}

void applyGdalInfoJson(LocalRasterInfo *info, const QJsonObject &root)
{
  if (!info)
  {
    return;
  }
  info->driver = root.value(QStringLiteral("driverShortName")).toString();
  const QJsonArray size = root.value(QStringLiteral("size")).toArray();
  if (size.size() >= 2)
  {
    info->width = size.at(0).toInt();
    info->height = size.at(1).toInt();
  }
  const QJsonArray bands = root.value(QStringLiteral("bands")).toArray();
  info->bandCount = bands.size();

  const QJsonArray gt = root.value(QStringLiteral("geoTransform")).toArray();
  if (gt.size() >= 6)
  {
    for (int i = 0; i < 6; ++i)
    {
      info->geoTransform[i] = gt.at(i).toDouble();
    }
    info->hasGeoTransform = true;
    info->pixelSizeX = std::abs(info->geoTransform[1]);
    info->pixelSizeY = std::abs(info->geoTransform[5]);
  }

  const QJsonObject coordSys = root.value(QStringLiteral("coordinateSystem")).toObject();
  info->crsAuth = authFromWktOrProj(coordSys);
  info->crsWkt = coordSys.value(QStringLiteral("wkt")).toString();
  if (info->crsWkt.isEmpty())
  {
    info->crsWkt = root.value(QStringLiteral("stac")).toObject()
                     .value(QStringLiteral("proj:wkt2")).toString();
  }

  // Prefer GDAL wgs84Extent when present.
  const QJsonObject wgs = root.value(QStringLiteral("wgs84Extent")).toObject();
  const QJsonArray coords = wgs.value(QStringLiteral("coordinates")).toArray();
  if (!coords.isEmpty() && coords.at(0).isArray())
  {
    const QJsonArray ring = coords.at(0).toArray();
    double west = 1e9;
    double east = -1e9;
    double north = -1e9;
    double south = 1e9;
    for (const QJsonValue &v : ring)
    {
      const QJsonArray pt = v.toArray();
      if (pt.size() < 2)
      {
        continue;
      }
      const double lon = pt.at(0).toDouble();
      const double lat = pt.at(1).toDouble();
      west = qMin(west, lon);
      east = qMax(east, lon);
      north = qMax(north, lat);
      south = qMin(south, lat);
    }
    if (east > west && north > south)
    {
      info->wgs84Bounds = TileMath::normalizeLonLatRect(
        QRectF(QPointF(west, north), QPointF(east, south)));
      info->hasWgs84Bounds = TileMath::isValidLonLatRect(info->wgs84Bounds);
    }
  }
  if (!info->hasWgs84Bounds)
  {
    fillWgs84BoundsIfPossible(info);
  }
}

} // namespace

QStringList LocalRaster::supportedExtensions()
{
  return {
    QStringLiteral("tif"),
    QStringLiteral("tiff"),
    QStringLiteral("geotiff"),
    QStringLiteral("png"),
    QStringLiteral("jpg"),
    QStringLiteral("jpeg"),
    QStringLiteral("bmp"),
    QStringLiteral("gif"),
    QStringLiteral("webp"),
    QStringLiteral("jp2"),
    QStringLiteral("img"),
    QStringLiteral("vrt"),
    QStringLiteral("asc"),
  };
}

QStringList LocalRaster::supportedNameFilters()
{
  return {
    QStringLiteral("Raster / GeoTIFF (*.tif *.tiff *.geotiff *.png *.jpg *.jpeg *.bmp *.gif *.webp *.jp2 *.img *.vrt *.asc)"),
    QStringLiteral("GeoTIFF (*.tif *.tiff *.geotiff)"),
    QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"),
    QStringLiteral("All files (*.*)"),
  };
}

bool LocalRaster::isSupportedFileName(const QString &fileName)
{
  const QString ext = QFileInfo(fileName).suffix().toLower();
  return supportedExtensions().contains(ext);
}

QString LocalRaster::formatFileSize(qint64 bytes)
{
  if (bytes < 1024)
  {
    return QStringLiteral("%1 B").arg(bytes);
  }
  if (bytes < 1024 * 1024)
  {
    return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
  }
  if (bytes < 1024LL * 1024 * 1024)
  {
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
  }
  return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

LocalRasterInfo LocalRaster::probe(const QString &path)
{
  LocalRasterInfo info;
  const QFileInfo fi(path);
  if (!fi.exists() || !fi.isFile())
  {
    info.error = QStringLiteral("File not found:\n%1").arg(path);
    return info;
  }
  info.path = fi.absoluteFilePath();
  info.fileName = fi.fileName();
  info.fileSizeBytes = fi.size();
  info.modified = fi.lastModified();
  info.valid = true;

  // Fast path: Qt image readers for plain images (dimensions).
  {
    QImageReader reader(info.path);
    if (reader.canRead())
    {
      const QSize sz = reader.size();
      if (sz.isValid())
      {
        info.width = sz.width();
        info.height = sz.height();
      }
    }
  }

  const GdalPaths gdal = GdalTools::detect();
  if (!gdal.valid || gdal.gdalInfo.isEmpty())
  {
    if (info.width <= 0)
    {
      info.error = QStringLiteral("GDAL not available; limited metadata (no CRS / geotransform).");
    }
    return info;
  }

  QByteArray out;
  QString err;
  if (!runGdalTool(gdal, gdal.gdalInfo,
                   {QStringLiteral("-json"), info.path},
                   &out, &err, 30000))
  {
    if (info.error.isEmpty())
    {
      info.error = err;
    }
    return info;
  }

  QJsonParseError jerr;
  const QJsonDocument doc = QJsonDocument::fromJson(out, &jerr);
  if (jerr.error != QJsonParseError::NoError || !doc.isObject())
  {
    info.error = QStringLiteral("Could not parse gdalinfo JSON.");
    return info;
  }
  applyGdalInfoJson(&info, doc.object());
  return info;
}

QString LocalRaster::infoBlock(const LocalRasterInfo &info)
{
  if (!info.valid && !info.error.isEmpty())
  {
    return info.error;
  }
  QStringList lines;
  lines << QStringLiteral("Local raster / GeoTIFF");
  lines << QString();
  lines << QStringLiteral("Filename: %1").arg(info.fileName);
  lines << QStringLiteral("Full path: %1").arg(QDir::toNativeSeparators(info.path));
  lines << QStringLiteral("File size: %1").arg(formatFileSize(info.fileSizeBytes));
  if (info.modified.isValid())
  {
    lines << QStringLiteral("Modified: %1")
               .arg(info.modified.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
  }
  if (info.width > 0 && info.height > 0)
  {
    lines << QStringLiteral("Dimensions: %1 × %2 px").arg(info.width).arg(info.height);
  }
  if (info.bandCount > 0)
  {
    lines << QStringLiteral("Bands: %1").arg(info.bandCount);
  }
  if (!info.driver.isEmpty())
  {
    lines << QStringLiteral("Driver: %1").arg(info.driver);
  }
  if (!info.crsAuth.isEmpty())
  {
    lines << QStringLiteral("CRS: %1").arg(info.crsAuth);
  }
  else if (!info.crsWkt.isEmpty())
  {
    lines << QStringLiteral("CRS: %1").arg(info.crsWkt.left(120));
  }
  else
  {
    lines << QStringLiteral("CRS: (none / unknown)");
  }
  if (info.hasGeoTransform)
  {
    lines << QStringLiteral("Pixel size: %1 × %2 (map units)")
               .arg(info.pixelSizeX, 0, 'g', 8)
               .arg(info.pixelSizeY, 0, 'g', 8);
    lines << QStringLiteral("Geotransform: [%1, %2, %3, %4, %5, %6]")
               .arg(info.geoTransform[0], 0, 'g', 12)
               .arg(info.geoTransform[1], 0, 'g', 12)
               .arg(info.geoTransform[2], 0, 'g', 12)
               .arg(info.geoTransform[3], 0, 'g', 12)
               .arg(info.geoTransform[4], 0, 'g', 12)
               .arg(info.geoTransform[5], 0, 'g', 12);
  }
  if (info.hasWgs84Bounds)
  {
    const QRectF r = info.wgs84Bounds;
    lines << QStringLiteral("WGS84 bounds: W %1  E %2  N %3  S %4")
               .arg(r.left(), 0, 'f', 6)
               .arg(r.right(), 0, 'f', 6)
               .arg(r.top(), 0, 'f', 6)
               .arg(r.bottom(), 0, 'f', 6);
  }
  else
  {
    lines << QStringLiteral("WGS84 bounds: (not available — image may lack georeferencing)");
  }
  if (!info.error.isEmpty())
  {
    lines << QString();
    lines << QStringLiteral("Note: %1").arg(info.error);
  }
  return lines.join(QLatin1Char('\n'));
}

QImage LocalRaster::loadDisplayImage(const QString &path, int maxEdge, QString *errorOut)
{
  const QFileInfo fi(path);
  if (!fi.exists())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("File not found: %1").arg(path);
    }
    return QImage();
  }

  // Prefer Qt for common image formats (fast).
  {
    QImageReader reader(fi.absoluteFilePath());
    reader.setAutoTransform(true);
    if (reader.canRead())
    {
      QImage img = reader.read();
      if (!img.isNull())
      {
        if (maxEdge > 0 && (img.width() > maxEdge || img.height() > maxEdge))
        {
          img = img.scaled(maxEdge, maxEdge, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        return img.convertToFormat(QImage::Format_ARGB32);
      }
    }
  }

  // GeoTIFF / exotic rasters: gdal_translate → PNG.
  const GdalPaths gdal = GdalTools::detect();
  if (!gdal.valid || gdal.gdalTranslate.isEmpty())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Cannot load raster (Qt failed; GDAL gdal_translate missing).");
    }
    return QImage();
  }

  QTemporaryDir tmp;
  if (!tmp.isValid())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Could not create temp dir for gdal_translate.");
    }
    return QImage();
  }
  const QString outPng = tmp.path() + QStringLiteral("/preview.png");
  QStringList args = {
    QStringLiteral("-q"),
    QStringLiteral("-of"), QStringLiteral("PNG"),
    QStringLiteral("-ot"), QStringLiteral("Byte"),
    QStringLiteral("-scale"),
  };
  if (maxEdge > 0)
  {
    args << QStringLiteral("-outsize") << QString::number(maxEdge) << QString::number(maxEdge);
  }
  args << fi.absoluteFilePath() << outPng;

  QString err;
  if (!runGdalTool(gdal, gdal.gdalTranslate, args, nullptr, &err, 120000))
  {
    if (errorOut)
    {
      *errorOut = err;
    }
    return QImage();
  }
  QImage img;
  if (!img.load(outPng))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Could not load gdal_translate PNG output.");
    }
    return QImage();
  }
  return img.convertToFormat(QImage::Format_ARGB32);
}

bool LocalRaster::exportAoi(const QString &sourcePath,
                            const QRectF &lonLatRect,
                            const QString &outputPath,
                            int outputEpsg,
                            QString *errorOut)
{
  const QRectF r = TileMath::normalizeLonLatRect(lonLatRect);
  if (!TileMath::isValidLonLatRect(r))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Invalid selection rectangle for file export.");
    }
    return false;
  }
  const QFileInfo fi(sourcePath);
  if (!fi.exists())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Source file missing:\n%1").arg(sourcePath);
    }
    return false;
  }

  const GdalPaths gdal = GdalTools::detect();
  if (!gdal.valid)
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("GDAL/gdalwarp required to export local rasters.");
    }
    return false;
  }

  const int epsg = outputEpsg > 0 ? outputEpsg : 3857;
  QStringList args = {
    QStringLiteral("-q"),
    QStringLiteral("-overwrite"),
    QStringLiteral("-te_srs"), QStringLiteral("EPSG:4326"),
    QStringLiteral("-te"),
    QString::number(r.left(), 'f', 8),
    QString::number(r.bottom(), 'f', 8),
    QString::number(r.right(), 'f', 8),
    QString::number(r.top(), 'f', 8),
    QStringLiteral("-t_srs"), QStringLiteral("EPSG:%1").arg(epsg),
    QStringLiteral("-r"), QStringLiteral("bilinear"),
    QStringLiteral("-of"), QStringLiteral("GTiff"),
    QStringLiteral("-co"), QStringLiteral("TILED=YES"),
    QStringLiteral("-co"), QStringLiteral("COMPRESS=DEFLATE"),
    fi.absoluteFilePath(),
    outputPath,
  };

  QString err;
  if (!runGdalTool(gdal, gdal.gdalwarp, args, nullptr, &err, 300000))
  {
    if (errorOut)
    {
      *errorOut = err;
    }
    return false;
  }
  if (!QFileInfo::exists(outputPath))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("gdalwarp reported success but output is missing.");
    }
    return false;
  }
  return true;
}

} // namespace MapPreparationCore
