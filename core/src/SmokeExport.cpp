#include <MapPreparationCore/SmokeExport.h>

#include <MapPreparationCore/Basemap.h>

#include <QApplication>
#include <QDir>
#include <QFile>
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

} // namespace MapPreparationCore
