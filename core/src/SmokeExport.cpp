#include <MapPreparationCore/SmokeExport.h>

#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GdalTools.h>
#include <MapPreparationCore/ProjectFile.h>
#include <MapPreparationCore/TileMath.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QIODevice>
#include <QRectF>
#include <QTimer>
#include <cmath>
#include <cstdio>

namespace MapPreparationCore
{

int runSmokeExport(QApplication &app,
           const QString &fileName,
           const QString &basemapId,
           GeoTiffExporter::Format format,
           int outputEpsg)
{
  const QString outDir = QDir::temp().filePath(QStringLiteral("MapPreparationToolSmoke"));
  QDir().mkpath(outDir);
  const QString outPath = QDir(outDir).filePath(fileName);
  const QString logPath = QDir(outDir).filePath(QStringLiteral("smoke.log"));
  auto logLine = [logPath](const QString &line)
 
 {
  std::fprintf(stderr, "%s\n", qPrintable(line));
  QFile f(logPath);
  if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
 
 {
    f.write(line.toUtf8());
    f.write("\n");
  }
  };
  logLine(QStringLiteral("smoke start format=%1 basemap=%2 epsg=%3 -> %4")
      .arg(format == GeoTiffExporter::Format::Cog
           ? QStringLiteral("cog")
           : QStringLiteral("geotiff"),
         basemapId)
      .arg(outputEpsg)
      .arg(outPath));

  auto *exporter = new GeoTiffExporter(&app);
  QObject::connect(exporter, &GeoTiffExporter::progress, &app, [logLine](const QString &m)
 
 {
  logLine(QStringLiteral("[progress] %1").arg(m));
  });
  QObject::connect(exporter, &GeoTiffExporter::finished, &app, [&, logLine](const QString &path)
 
 {
  logLine(QStringLiteral("[ok] %1").arg(path));
  app.exit(0);
  });
  QObject::connect(exporter, &GeoTiffExporter::failed, &app, [&, logLine](const QString &err)
 
 {
  logLine(QStringLiteral("[fail] %1").arg(err));
  app.exit(1);
  });
  QTimer::singleShot(0, exporter, [=]()
 
 {
  // Berlin AOI → UTM 33N / EPSG:32633 when requested.
  exporter->exportRectangle(QRectF(QPointF(13.35, 52.54), QPointF(13.42, 52.50)),
                outPath,
                basemapId,
                format,
                15,
                outputEpsg);
  });
  QTimer::singleShot(180000, &app, [&, logLine]()
 
 {
  logLine(QStringLiteral("[fail] smoke timed out"));
  app.exit(2);
  });
  return app.exec();
}

int runSmokeUtmGdalWarp()
{
  const GdalPaths gdal = GdalTools::detect(true);
  std::fprintf(stderr, "%s\n", qPrintable(GdalTools::summary(gdal)));
  if (!gdal.valid)
  {
    std::fprintf(stderr, "[fail] GDAL not found — cannot smoke gdalwarp path\n");
    return 1;
  }

  // Synthetic 256×256 Mercator patch around ~13.4E, 52.5N (Berlin, UTM 33N).
  QImage mosaic(256, 256, QImage::Format_RGB888);
  for (int y = 0; y < 256; ++y)
  {
    for (int x = 0; x < 256; ++x)
    {
      mosaic.setPixel(x, y, qRgb(40 + (x % 80), 120 + (y % 80), 180));
    }
  }
  constexpr double mercWest = 1480000.0;
  constexpr double mercNorth = 6890000.0;
  constexpr double mercPixelSize = 40.0; // ~40 m/px
  constexpr int epsg = 32633;
  // Rough UTM 33N window covering that patch.
  constexpr double westE = 390000.0;
  constexpr double eastE = 400000.0;
  constexpr double southN = 5815000.0;
  constexpr double northN = 5825000.0;

  QString err;
  const QImage out = GdalTools::warpMercatorToUtm(mosaic,
                                                  mercWest,
                                                  mercNorth,
                                                  mercPixelSize,
                                                  epsg,
                                                  westE,
                                                  eastE,
                                                  southN,
                                                  northN,
                                                  128,
                                                  128,
                                                  &err);
  if (out.isNull())
  {
    std::fprintf(stderr, "[fail] gdalwarp smoke: %s\n", qPrintable(err));
    return 2;
  }
  const QString outPath = QDir::temp().filePath(
    QStringLiteral("MapPreparationToolSmoke/smoke_utm_gdalwarp.png"));
  QDir().mkpath(QFileInfo(outPath).absolutePath());
  if (!out.save(outPath, "PNG"))
  {
    std::fprintf(stderr, "[fail] could not save %s\n", qPrintable(outPath));
    return 3;
  }
  std::fprintf(stderr,
               "[ok] gdalwarp smoke %dx%d -> %s\n",
               out.width(),
               out.height(),
               qPrintable(outPath));
  return 0;
}

int runSmokeProjectSelection()
{
  const QString parent = QDir::temp().filePath(QStringLiteral("MapPreparationToolSmoke"));
  QDir(parent).removeRecursively();
  QDir().mkpath(parent);

  ProjectState in;
  in.name = QStringLiteral("SelSmoke");
  in.centerLon = 8.94;
  in.centerLat = 53.20;
  in.zoom = 12;
  in.hasSelection = true;
  in.selectionLonLat = TileMath::normalizeLonLatRect(
    QRectF(QPointF(8.80, 53.30), QPointF(9.10, 53.10)));
  in.detailZoom = 15;
  in.exportEpsg = 32632;
  in.basemapId = QStringLiteral("osm");

  QString mpt;
  QString err;
  if (!ProjectFile::createNew(parent, in.name, in, &mpt, &err))
  {
    std::fprintf(stderr, "[fail] createNew: %s\n", qPrintable(err));
    return 1;
  }
  // Explicit save path (same as File → Save).
  if (!ProjectFile::save(mpt, in, &err))
  {
    std::fprintf(stderr, "[fail] save: %s\n", qPrintable(err));
    return 2;
  }

  ProjectState out;
  if (!ProjectFile::load(mpt, &out, &err))
  {
    std::fprintf(stderr, "[fail] load: %s\n", qPrintable(err));
    return 3;
  }
  if (!out.hasSelection || !TileMath::isValidLonLatRect(out.selectionLonLat))
  {
    std::fprintf(stderr, "[fail] selection missing after load\n");
    return 4;
  }

  auto near = [](double a, double b)
  {
    return std::fabs(a - b) < 1e-9;
  };
  if (!near(out.selectionLonLat.left(), in.selectionLonLat.left())
      || !near(out.selectionLonLat.right(), in.selectionLonLat.right())
      || !near(out.selectionLonLat.top(), in.selectionLonLat.top())
      || !near(out.selectionLonLat.bottom(), in.selectionLonLat.bottom()))
  {
    std::fprintf(stderr,
                 "[fail] selection mismatch W=%g E=%g N=%g S=%g\n",
                 out.selectionLonLat.left(),
                 out.selectionLonLat.right(),
                 out.selectionLonLat.top(),
                 out.selectionLonLat.bottom());
    return 5;
  }

  // Clear selection and ensure it is omitted on rewrite.
  out.hasSelection = false;
  out.selectionLonLat = QRectF();
  if (!ProjectFile::save(mpt, out, &err))
  {
    std::fprintf(stderr, "[fail] save cleared: %s\n", qPrintable(err));
    return 6;
  }
  ProjectState cleared;
  if (!ProjectFile::load(mpt, &cleared, &err) || cleared.hasSelection)
  {
    std::fprintf(stderr, "[fail] cleared selection still present\n");
    return 7;
  }

  std::fprintf(stderr, "[ok] project selection round-trip %s\n", qPrintable(mpt));
  return 0;
}

} // namespace MapPreparationCore
