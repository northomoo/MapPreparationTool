#pragma once

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

namespace MapPreparationCore
{

// Basemap stack entry persisted in .mpt (order = list order, top = download source).
struct ProjectBasemapLayer
{
  QString id;
  bool visible = true;
  double opacity = 1.0;
  // Absolute path for file: layers (also encoded in id as file:<path>).
  QString filePath;
};

// *.mpt project document (JSON). Project directory = folder containing the .mpt file.
// Expected layout:
//   <projectDir>/<name>.mpt
//   <projectDir>/export/
struct ProjectState
{
  QString name;
  double centerLon = -20.0;
  double centerLat = 30.0;
  int zoom = 3;
  bool hasSelection = false;
  QRectF selectionLonLat; // west/north → east/south
  int detailZoom = 15;
  int exportEpsg = 3857;
  QString basemapId = QStringLiteral("osm"); // topmost checked (download source)
  QString formatId = QStringLiteral("geotiff"); // geotiff | cog (OSM default; other layers often cog)
  // Empty = UI defaults to project name on open/create.
  QString exportName;
  QVector<ProjectBasemapLayer> layers; // empty = use app defaults on load
};

class ProjectFile
{
public:
  static constexpr int kFormatVersion = 2;

  // Create <parentDir>/<sanitizedName>/ with <name>.mpt and export/. Returns .mpt path.
  static bool createNew(const QString &parentDir,
                        const QString &projectName,
                        const ProjectState &initial,
                        QString *mptPathOut,
                        QString *errorOut = nullptr);

  static bool load(const QString &mptPath, ProjectState *stateOut, QString *errorOut = nullptr);
  static bool save(const QString &mptPath, const ProjectState &state, QString *errorOut = nullptr);

  static QString projectDirFromMpt(const QString &mptPath);
  static QString exportDirFromMpt(const QString &mptPath);
  static bool ensureExportDir(const QString &mptPath, QString *errorOut = nullptr);

  static QString sanitizeProjectName(const QString &raw);
};

} // namespace MapPreparationCore
