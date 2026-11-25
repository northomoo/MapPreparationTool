#include <MapPreparationCore/ProjectFile.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace MapPreparationCore
{

QString ProjectFile::sanitizeProjectName(const QString &raw)
{
  QString s = raw.trimmed();
  s.replace(QRegularExpression(QStringLiteral(R"([\\/:*?"<>|])")), QStringLiteral("_"));
  while (s.contains(QStringLiteral("__")))
  {
    s.replace(QStringLiteral("__"), QStringLiteral("_"));
  }
  s = s.trimmed();
  if (s.isEmpty())
  {
    s = QStringLiteral("MapProject");
  }
  return s;
}

QString ProjectFile::projectDirFromMpt(const QString &mptPath)
{
  return QFileInfo(mptPath).absolutePath();
}

QString ProjectFile::exportDirFromMpt(const QString &mptPath)
{
  return QDir(projectDirFromMpt(mptPath)).filePath(QStringLiteral("export"));
}

bool ProjectFile::ensureExportDir(const QString &mptPath, QString *errorOut)
{
  const QString exportDir = exportDirFromMpt(mptPath);
  if (QDir().mkpath(exportDir))
  {
    return true;
  }
  if (errorOut)
  {
    *errorOut = QStringLiteral("Could not create export directory:\n%1").arg(exportDir);
  }
  return false;
}

bool ProjectFile::createNew(const QString &parentDir,
                            const QString &projectName,
                            const ProjectState &initial,
                            QString *mptPathOut,
                            QString *errorOut)
{
  const QString name = sanitizeProjectName(projectName);
  if (parentDir.trimmed().isEmpty())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Parent folder is empty.");
    }
    return false;
  }

  const QString projectDir = QDir(parentDir).filePath(name);
  if (QFileInfo::exists(projectDir))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Project folder already exists:\n%1").arg(projectDir);
    }
    return false;
  }
  if (!QDir().mkpath(projectDir))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Could not create project folder:\n%1").arg(projectDir);
    }
    return false;
  }

  const QString mptPath = QDir(projectDir).filePath(name + QStringLiteral(".mpt"));
  ProjectState state = initial;
  state.name = name;
  if (!save(mptPath, state, errorOut))
  {
    return false;
  }
  if (!ensureExportDir(mptPath, errorOut))
  {
    return false;
  }
  if (mptPathOut)
  {
    *mptPathOut = mptPath;
  }
  return true;
}

bool ProjectFile::load(const QString &mptPath, ProjectState *stateOut, QString *errorOut)
{
  QFile f(mptPath);
  if (!f.open(QIODevice::ReadOnly))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Cannot open project:\n%1").arg(mptPath);
    }
    return false;
  }
  QJsonParseError jerr;
  const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &jerr);
  if (jerr.error != QJsonParseError::NoError || !doc.isObject())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Invalid .mpt JSON: %1").arg(jerr.errorString());
    }
    return false;
  }
  const QJsonObject root = doc.object();
  if (root.value(QStringLiteral("format")).toString() != QStringLiteral("MapPreparationTool.project"))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Not a MapPreparationTool project file.");
    }
    return false;
  }

  ProjectState s;
  s.name = root.value(QStringLiteral("name")).toString(QFileInfo(mptPath).completeBaseName());
  const QJsonObject view = root.value(QStringLiteral("view")).toObject();
  s.centerLon = view.value(QStringLiteral("centerLon")).toDouble(-20.0);
  s.centerLat = view.value(QStringLiteral("centerLat")).toDouble(30.0);
  s.zoom = view.value(QStringLiteral("zoom")).toInt(3);
  s.detailZoom = root.value(QStringLiteral("detailZoom")).toInt(15);
  s.exportEpsg = root.value(QStringLiteral("exportEpsg")).toInt(3857);
  s.basemapId = root.value(QStringLiteral("basemapId")).toString(QStringLiteral("osm"));
  s.formatId = root.value(QStringLiteral("formatId")).toString(QStringLiteral("cog"));
  s.exportName = root.value(QStringLiteral("exportName")).toString(QStringLiteral("export"));

  if (root.contains(QStringLiteral("selection")) && root.value(QStringLiteral("selection")).isObject())
  {
    const QJsonObject sel = root.value(QStringLiteral("selection")).toObject();
    const double west = sel.value(QStringLiteral("west")).toDouble();
    const double east = sel.value(QStringLiteral("east")).toDouble();
    const double north = sel.value(QStringLiteral("north")).toDouble();
    const double south = sel.value(QStringLiteral("south")).toDouble();
    s.selectionLonLat = QRectF(QPointF(west, north), QPointF(east, south));
    s.hasSelection = (east > west && north > south);
  }

  if (!ensureExportDir(mptPath, errorOut))
  {
    return false;
  }
  if (stateOut)
  {
    *stateOut = s;
  }
  return true;
}

bool ProjectFile::save(const QString &mptPath, const ProjectState &state, QString *errorOut)
{
  QJsonObject view;
  view.insert(QStringLiteral("centerLon"), state.centerLon);
  view.insert(QStringLiteral("centerLat"), state.centerLat);
  view.insert(QStringLiteral("zoom"), state.zoom);

  QJsonObject root;
  root.insert(QStringLiteral("format"), QStringLiteral("MapPreparationTool.project"));
  root.insert(QStringLiteral("version"), kFormatVersion);
  root.insert(QStringLiteral("name"), state.name);
  root.insert(QStringLiteral("savedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
  root.insert(QStringLiteral("view"), view);
  root.insert(QStringLiteral("detailZoom"), state.detailZoom);
  root.insert(QStringLiteral("exportEpsg"), state.exportEpsg);
  root.insert(QStringLiteral("basemapId"), state.basemapId);
  root.insert(QStringLiteral("formatId"), state.formatId);
  root.insert(QStringLiteral("exportName"), state.exportName);

  if (state.hasSelection)
  {
    QJsonObject sel;
    sel.insert(QStringLiteral("west"), state.selectionLonLat.left());
    sel.insert(QStringLiteral("east"), state.selectionLonLat.right());
    sel.insert(QStringLiteral("north"), state.selectionLonLat.top());
    sel.insert(QStringLiteral("south"), state.selectionLonLat.bottom());
    root.insert(QStringLiteral("selection"), sel);
  }

  QFile f(mptPath);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Cannot write project:\n%1").arg(mptPath);
    }
    return false;
  }
  f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
  return ensureExportDir(mptPath, errorOut);
}

} // namespace MapPreparationCore
