#include <MapPreparationCore/GdalTools.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>
#include <cmath>

namespace MapPreparationCore
{

namespace
{

GdalPaths g_cached;
bool g_haveCache = false;

bool looksLikeGdalRoot(const QString &root)
{
  return QFileInfo::exists(root + QStringLiteral("/bin/gdalwarp.exe"));
}

GdalPaths pathsFromRoot(const QString &rootIn)
{
  GdalPaths out;
  const QString root = QDir::cleanPath(rootIn);
  if (!looksLikeGdalRoot(root))
  {
    return out;
  }
  out.root = root;
  out.binDir = root + QStringLiteral("/bin");
  out.gdalwarp = out.binDir + QStringLiteral("/gdalwarp.exe");
  const QString translate = out.binDir + QStringLiteral("/gdal_translate.exe");
  if (QFileInfo::exists(translate))
  {
    out.gdalTranslate = translate;
  }
  const QString info = out.binDir + QStringLiteral("/gdalinfo.exe");
  if (QFileInfo::exists(info))
  {
    out.gdalInfo = info;
  }

  const QString dataA = root + QStringLiteral("/apps/gdal/share/gdal");
  const QString dataB = root + QStringLiteral("/share/gdal");
  out.gdalData = QFileInfo::exists(dataA) ? dataA : dataB;

  const QString plugins = root + QStringLiteral("/apps/gdal/lib/gdalplugins");
  if (QFileInfo::exists(plugins))
  {
    out.gdalDriverPath = plugins;
  }

  const QString projA = root + QStringLiteral("/share/proj");
  const QString projB = root + QStringLiteral("/apps/proj/share/proj");
  out.projData = QFileInfo::exists(projA) ? projA : projB;

  out.valid = QFileInfo::exists(out.gdalwarp) && QFileInfo::exists(out.gdalData)
              && QFileInfo::exists(out.projData);
  return out;
}

void probeVersion(GdalPaths *p)
{
  if (!p || !p->valid)
  {
    return;
  }
  QProcess proc;
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("PATH"),
             p->binDir + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
  env.insert(QStringLiteral("GDAL_DATA"), p->gdalData);
  if (!p->gdalDriverPath.isEmpty())
  {
    env.insert(QStringLiteral("GDAL_DRIVER_PATH"), p->gdalDriverPath);
  }
  env.insert(QStringLiteral("PROJ_DATA"), p->projData);
  env.insert(QStringLiteral("PROJ_LIB"), p->projData);
  proc.setProcessEnvironment(env);
  proc.start(p->gdalwarp, {QStringLiteral("--version")});
  if (!proc.waitForFinished(8000) || proc.exitCode() != 0)
  {
    return;
  }
  p->version = QString::fromLocal8Bit(proc.readAllStandardOutput()).trimmed();
  if (p->version.isEmpty())
  {
    p->version = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
  }
}

GdalPaths tryCandidateRoots()
{
  QStringList roots;

  const QProcessEnvironment sys = QProcessEnvironment::systemEnvironment();
  const QString o4w = sys.value(QStringLiteral("OSGEO4W_ROOT"));
  if (!o4w.isEmpty())
  {
    roots << o4w;
  }

  // Start Menu folder name → Program Files\QGIS <ver>
  const QStringList startMenuBases = {
    QStringLiteral("C:/ProgramData/Microsoft/Windows/Start Menu/Programs"),
    QDir::homePath() + QStringLiteral("/AppData/Roaming/Microsoft/Windows/Start Menu/Programs"),
  };
  for (const QString &base : startMenuBases)
  {
    QDir dir(base);
    if (!dir.exists())
    {
      continue;
    }
    const QStringList menus = dir.entryList(QStringList{QStringLiteral("QGIS *")},
                                            QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &menu : menus)
    {
      roots << QStringLiteral("C:/Program Files/") + menu;
      roots << QStringLiteral("C:/Program Files (x86)/") + menu;
    }
  }

  // Common install locations.
  const QStringList programFiles = {
    QStringLiteral("C:/Program Files"),
    QStringLiteral("C:/Program Files (x86)"),
  };
  for (const QString &pf : programFiles)
  {
    QDir dir(pf);
    if (!dir.exists())
    {
      continue;
    }
    for (const QString &name : dir.entryList(QStringList{QStringLiteral("QGIS *")},
                                             QDir::Dirs | QDir::NoDotAndDotDot))
    {
      roots << pf + QLatin1Char('/') + name;
    }
  }
  roots << QStringLiteral("C:/OSGeo4W64")
        << QStringLiteral("C:/OSGeo4W")
        << QStringLiteral("C:/Program Files/OSGeo4W");

  for (const QString &root : roots)
  {
    GdalPaths p = pathsFromRoot(root);
    if (p.valid)
    {
      probeVersion(&p);
      return p;
    }
  }

  // Fallback: search PATH for gdalwarp.exe
  const QString pathEnv = sys.value(QStringLiteral("PATH"));
  for (const QString &part : pathEnv.split(QLatin1Char(';'), Qt::SkipEmptyParts))
  {
    const QString candidate = QDir::cleanPath(part + QStringLiteral("/gdalwarp.exe"));
    if (!QFileInfo::exists(candidate))
    {
      continue;
    }
    const QString bin = QFileInfo(candidate).absolutePath();
    const QString root = QFileInfo(bin + QStringLiteral("/..")).absoluteFilePath();
    GdalPaths p = pathsFromRoot(root);
    if (!p.valid)
    {
      // Minimal PATH-only install.
      p.root = root;
      p.binDir = bin;
      p.gdalwarp = candidate;
      const QString translate = bin + QStringLiteral("/gdal_translate.exe");
      if (QFileInfo::exists(translate))
      {
        p.gdalTranslate = translate;
      }
      const QString info = bin + QStringLiteral("/gdalinfo.exe");
      if (QFileInfo::exists(info))
      {
        p.gdalInfo = info;
      }
      p.gdalData = sys.value(QStringLiteral("GDAL_DATA"));
      p.projData = sys.value(QStringLiteral("PROJ_DATA"));
      if (p.projData.isEmpty())
      {
        p.projData = sys.value(QStringLiteral("PROJ_LIB"));
      }
      p.gdalDriverPath = sys.value(QStringLiteral("GDAL_DRIVER_PATH"));
      p.valid = QFileInfo::exists(p.gdalwarp) && !p.gdalData.isEmpty() && !p.projData.isEmpty();
    }
    if (p.valid)
    {
      probeVersion(&p);
      return p;
    }
  }

  return GdalPaths{};
}

bool writePngAndWorldFile(const QImage &image,
                          double mercWest,
                          double mercNorth,
                          double mercPixelSize,
                          const QString &pngPath,
                          QString *errorOut)
{
  if (image.isNull() || mercPixelSize <= 0.0)
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Invalid mosaic for GDAL warp.");
    }
    return false;
  }
  if (!image.save(pngPath, "PNG"))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Failed to write temp PNG: %1").arg(pngPath);
    }
    return false;
  }
  // ESRI world file: pixel size / rotation / center of upper-left pixel.
  const QString wldPath = pngPath.left(pngPath.size() - 3) + QStringLiteral("pgw");
  QFile wld(wldPath);
  if (!wld.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Failed to write world file: %1").arg(wldPath);
    }
    return false;
  }
  QTextStream ts(&wld);
  ts.setRealNumberNotation(QTextStream::ScientificNotation);
  ts.setRealNumberPrecision(15);
  const double cx = mercWest + 0.5 * mercPixelSize;
  const double cy = mercNorth - 0.5 * mercPixelSize;
  ts << mercPixelSize << '\n'
     << 0.0 << '\n'
     << 0.0 << '\n'
     << -mercPixelSize << '\n'
     << cx << '\n'
     << cy << '\n';
  return true;
}

} // namespace

GdalPaths GdalTools::detect(bool forceRefresh)
{
  if (g_haveCache && !forceRefresh)
  {
    return g_cached;
  }
  g_cached = tryCandidateRoots();
  g_haveCache = true;
  return g_cached;
}

QString GdalTools::summary(const GdalPaths &p)
{
  if (!p.valid)
  {
    return QStringLiteral("GDAL: not found (CPU warp fallback)");
  }
  QString ver = p.version;
  if (ver.isEmpty())
  {
    ver = QStringLiteral("unknown version");
  }
  return QStringLiteral("GDAL: %1\nroot: %2\ngdalwarp: %3\nGDAL_DATA: %4\nPROJ_DATA: %5")
    .arg(ver, p.root, p.gdalwarp, p.gdalData, p.projData);
}

QImage GdalTools::warpMercatorToUtm(const QImage &mercatorMosaic,
                                    double mercWest,
                                    double mercNorth,
                                    double mercPixelSize,
                                    int utmEpsg,
                                    double westE,
                                    double eastE,
                                    double southN,
                                    double northN,
                                    int outWidth,
                                    int outHeight,
                                    QString *errorOut)
{
  const GdalPaths gdal = detect();
  if (!gdal.valid)
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("GDAL/gdalwarp not available.");
    }
    return QImage();
  }
  if (outWidth < 2 || outHeight < 2 || !(eastE > westE) || !(northN > southN))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Invalid UTM output window for gdalwarp.");
    }
    return QImage();
  }

  QTemporaryDir tmp;
  if (!tmp.isValid())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Could not create temp dir for gdalwarp.");
    }
    return QImage();
  }
  const QString inPng = tmp.path() + QStringLiteral("/merc_mosaic.png");
  const QString outPng = tmp.path() + QStringLiteral("/utm_warp.png");
  if (!writePngAndWorldFile(mercatorMosaic, mercWest, mercNorth, mercPixelSize, inPng, errorOut))
  {
    return QImage();
  }

  QProcess proc;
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
  proc.setProcessEnvironment(env);
  proc.setWorkingDirectory(tmp.path());

  const QStringList args = {
    QStringLiteral("-q"),
    QStringLiteral("-overwrite"),
    QStringLiteral("-s_srs"), QStringLiteral("EPSG:3857"),
    QStringLiteral("-t_srs"), QStringLiteral("EPSG:%1").arg(utmEpsg),
    QStringLiteral("-te"),
    QString::number(westE, 'f', 3),
    QString::number(southN, 'f', 3),
    QString::number(eastE, 'f', 3),
    QString::number(northN, 'f', 3),
    QStringLiteral("-ts"),
    QString::number(outWidth),
    QString::number(outHeight),
    QStringLiteral("-r"), QStringLiteral("bilinear"),
    QStringLiteral("-of"), QStringLiteral("PNG"),
    QStringLiteral("-dstnodata"), QStringLiteral("0"),
    inPng,
    outPng,
  };

  proc.start(gdal.gdalwarp, args);
  if (!proc.waitForStarted(5000))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Failed to start gdalwarp: %1").arg(gdal.gdalwarp);
    }
    return QImage();
  }
  if (!proc.waitForFinished(120000))
  {
    proc.kill();
    if (errorOut)
    {
      *errorOut = QStringLiteral("gdalwarp timed out.");
    }
    return QImage();
  }
  if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
  {
    if (errorOut)
    {
      const QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
      *errorOut = QStringLiteral("gdalwarp failed (%1): %2")
                    .arg(proc.exitCode())
                    .arg(err.isEmpty() ? QStringLiteral("no stderr") : err);
    }
    return QImage();
  }

  QImage out;
  if (!out.load(outPng))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Could not load gdalwarp PNG output.");
    }
    return QImage();
  }
  if (out.format() != QImage::Format_RGB888)
  {
    out = out.convertToFormat(QImage::Format_RGB888);
  }
  // gdalwarp PNG may be slightly off-size; scale if needed.
  if (out.width() != outWidth || out.height() != outHeight)
  {
    out = out.scaled(outWidth, outHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  }
  return out;
}

} // namespace MapPreparationCore
