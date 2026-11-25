#pragma once

#include <QPointF>
#include <QRectF>
#include <QString>

namespace MapPreparationCore
{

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
  QString basemapId = QStringLiteral("osm");
  QString formatId = QStringLiteral("cog"); // geotiff | cog
  QString exportName = QStringLiteral("export");
};

class ProjectFile
{
public:
  static constexpr int kFormatVersion = 1;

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
