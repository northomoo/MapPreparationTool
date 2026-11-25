#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GdalTools.h>
#include <MapPreparationCore/GeoTiffExporter.h>
#include <MapPreparationCore/OpenSslPreload.h>
#include <MapPreparationCore/SmokeExport.h>
#include <MapPreparationUi/MapPreparationWidget.h>

#include <QApplication>
#include <QString>
#include <QStringList>
#include <QTextStream>

int main(int argc, char *argv[])
{
  QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
  QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

  QApplication app(argc, argv);
  MapPreparationCore::preloadOpenSsl();
  QApplication::setApplicationName(QStringLiteral("MapPreparationTool"));
  QApplication::setOrganizationName(QStringLiteral("MapPreparationTool"));
  QApplication::setApplicationVersion(QStringLiteral("0.5.0"));

  const QStringList args = app.arguments();
  auto parseSmokeArgs = [&](QString *basemapOut, int *epsgOut)
 
 {
  *basemapOut = QStringLiteral("osm");
  *epsgOut = 3857;
  for (const QString &a : args)
 
 {
    if (a.startsWith(QStringLiteral("--basemap=")))
   
   {
    *basemapOut = a.mid(QStringLiteral("--basemap=").size());
    }
    if (a.startsWith(QStringLiteral("--crs=")))
   
   {
    *epsgOut = a.mid(QStringLiteral("--crs=").size()).toInt();
    }
  }
  if (!Basemap::isSupported(*basemapOut))
 
 {
    *basemapOut = QStringLiteral("osm");
  }
  if (*epsgOut <= 0)
 
 {
    *epsgOut = 3857;
  }
  };

  if (args.contains(QStringLiteral("--gdal-info")))
  {
    const MapPreparationCore::GdalPaths gdal = MapPreparationCore::GdalTools::detect(true);
    QTextStream out(stdout);
    out << MapPreparationCore::GdalTools::summary(gdal) << '\n';
    return gdal.valid ? 0 : 1;
  }
  if (args.contains(QStringLiteral("--smoke-utm-warp")))
  {
    return MapPreparationCore::runSmokeUtmGdalWarp();
  }
  if (args.contains(QStringLiteral("--smoke-project-selection")))
  {
    return MapPreparationCore::runSmokeProjectSelection();
  }

  if (args.contains(QStringLiteral("--smoke-export")))
 
 {
  QString basemap;
  int epsg = 3857;
  parseSmokeArgs(&basemap, &epsg);
  const QString name = QStringLiteral("smoke_%1_%2_%3_GeoTIFF_15.tif")
               .arg(Basemap::mapTypeTag(basemap), Basemap::sourceAbbr(basemap))
               .arg(epsg);
  return MapPreparationCore::runSmokeExport(
    app, name, basemap, GeoTiffExporter::Format::GeoTiff, epsg);
  }
  if (args.contains(QStringLiteral("--smoke-export-cog")))
 
 {
  QString basemap;
  int epsg = 3857;
  parseSmokeArgs(&basemap, &epsg);
  const QString name = QStringLiteral("smoke_%1_%2_%3_COG_15.tif")
               .arg(Basemap::mapTypeTag(basemap), Basemap::sourceAbbr(basemap))
               .arg(epsg);
  return MapPreparationCore::runSmokeExport(
    app, name, basemap, GeoTiffExporter::Format::Cog, epsg);
  }

  MapPreparationWidget window;
  window.resize(1320, 820);
  if (!window.ensureProject())
  {
    return 0;
  }
  window.show();
  return app.exec();
}
