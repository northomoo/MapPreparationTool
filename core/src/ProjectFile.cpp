#include <MapPreparationCore/ProjectFile.h>
#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/TileMath.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonArray>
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
  // Default export Name to the project name when unset / legacy placeholder.
  const QString exportTrimmed = state.exportName.trimmed();
  if (exportTrimmed.isEmpty() || exportTrimmed == QStringLiteral("export"))
  {
    state.exportName = name;
  }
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
  s.formatId = root.value(QStringLiteral("formatId")).toString(QStringLiteral("geotiff"));
  s.exportName = root.value(QStringLiteral("exportName")).toString();

  if (root.contains(QStringLiteral("selection")) && root.value(QStringLiteral("selection")).isObject())
  {
    const QJsonObject sel = root.value(QStringLiteral("selection")).toObject();
    const double west = sel.value(QStringLiteral("west")).toDouble();
    const double east = sel.value(QStringLiteral("east")).toDouble();
    const double north = sel.value(QStringLiteral("north")).toDouble();
    const double south = sel.value(QStringLiteral("south")).toDouble();
    // Geographic convention: left=west, top=north, right=east, bottom=south.
    const QRectF raw(QPointF(west, north), QPointF(east, south));
    s.selectionLonLat = TileMath::normalizeLonLatRect(raw);
    s.hasSelection = TileMath::isValidLonLatRect(s.selectionLonLat);
    if (!s.hasSelection)
    {
      s.selectionLonLat = QRectF();
    }
  }

  if (root.contains(QStringLiteral("layers")) && root.value(QStringLiteral("layers")).isArray())
  {
    const QJsonArray arr = root.value(QStringLiteral("layers")).toArray();
    for (const QJsonValue &v : arr)
    {
      if (!v.isObject())
      {
        continue;
      }
      const QJsonObject o = v.toObject();
      ProjectBasemapLayer layer;
      layer.id = o.value(QStringLiteral("id")).toString();
      if (layer.id.isEmpty())
      {
        continue;
      }
      layer.visible = o.value(QStringLiteral("visible")).toBool(true);
      layer.opacity = o.value(QStringLiteral("opacity")).toDouble(1.0);
      if (layer.opacity < 0.0)
      {
        layer.opacity = 0.0;
      }
      if (layer.opacity > 1.0)
      {
        layer.opacity = 1.0;
      }
      layer.filePath = o.value(QStringLiteral("filePath")).toString();
      if (layer.filePath.isEmpty() && Basemap::isFileLayer(layer.id))
      {
        layer.filePath = Basemap::filePathFromId(layer.id);
      }
      if (Basemap::isFileLayer(layer.id) && !layer.filePath.isEmpty())
      {
        // Normalize id from persisted path (handles separator differences).
        layer.id = Basemap::fileLayerId(layer.filePath);
      }
      s.layers.push_back(layer);
    }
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

  QJsonArray layersArr;
  for (const ProjectBasemapLayer &layer : state.layers)
  {
    QJsonObject o;
    o.insert(QStringLiteral("id"), layer.id);
    o.insert(QStringLiteral("visible"), layer.visible);
    o.insert(QStringLiteral("opacity"), layer.opacity);
    const QString filePath = !layer.filePath.isEmpty()
                               ? layer.filePath
                               : (Basemap::isFileLayer(layer.id) ? Basemap::filePathFromId(layer.id)
                                                                : QString());
    if (!filePath.isEmpty())
    {
      o.insert(QStringLiteral("filePath"), QDir::fromNativeSeparators(filePath));
    }
    layersArr.append(o);
  }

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
  {
    QString exportName = state.exportName.trimmed();
    if (exportName.isEmpty() || exportName == QStringLiteral("export"))
    {
      exportName = state.name.trimmed().isEmpty() ? QStringLiteral("export") : state.name.trimmed();
    }
    root.insert(QStringLiteral("exportName"), exportName);
  }
  root.insert(QStringLiteral("layers"), layersArr);

  if (state.hasSelection)
  {
    const QRectF r = TileMath::normalizeLonLatRect(state.selectionLonLat);
    if (TileMath::isValidLonLatRect(r))
    {
      QJsonObject sel;
      sel.insert(QStringLiteral("west"), r.left());
      sel.insert(QStringLiteral("east"), r.right());
      sel.insert(QStringLiteral("north"), r.top());
      sel.insert(QStringLiteral("south"), r.bottom());
      root.insert(QStringLiteral("selection"), sel);
    }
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
