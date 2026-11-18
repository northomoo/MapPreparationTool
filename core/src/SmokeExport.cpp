#include <MapPreparationCore/SmokeExport.h>

#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GdalTools.h>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QIODevice>
#include <QTimer>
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
                1024,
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

} // namespace MapPreparationCore
