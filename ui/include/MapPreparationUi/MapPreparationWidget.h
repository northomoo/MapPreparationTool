#pragma once

#include <MapPreparationCore/GeoTiffExporter.h>
#include <MapPreparationCore/ProjectFile.h>

#include <QDateTime>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QTimer>

#include <memory>

class MapWidget;
class UtmMapWidget;
class QAction;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QPushButton;
class QToolButton;
class QProgressBar;
class QNetworkAccessManager;
class QNetworkReply;
class QPoint;
class QCloseEvent;
class QEvent;
class QIcon;
class QMenu;
class QToolBar;

namespace Ui
{
class MapPreparationWidget;
}

class MapPreparationWidget : public QMainWindow
{
  Q_OBJECT
public:
  explicit MapPreparationWidget(QWidget *parent = nullptr);
  ~MapPreparationWidget() override;

  // Returns false if user cancelled project startup (caller should quit).
  bool ensureProject();

  QString projectMptPath() const
  {
    return m_mptPath;
  }

protected:
  void closeEvent(QCloseEvent *event) override;
  bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
  void onSelectionChanged(const QRectF &lonLatRect);
  void onFormatChanged(int index);
  void onProjectionChanged(int index);
  void onMapProjectionChanged();
  void onUtmToggled(bool checked);
  void onExtentLabelToggled(bool checked);
  void onSearchGo();
  void onGeocodeFinished();
  void onZoomComboChanged(int index);
  void onMapZoomChanged(int zoom);
  void onDetailLevelChanged(int index);
  void onExportCrsChanged(int index);
  void onBasemapItemChanged(QListWidgetItem *item);
  void onBasemapRowsMoved();
  void onBasemapContextMenu(const QPoint &pos);
  void onImportBasemapFiles();
  void onMapLayersChanged();
  void onMapViewChanged();
  void copyKmlRing();
  void applyKmlRing();
  void browseFolder();
  void downloadSelection();
  void onExportProgress(const QString &message);
  void onExportFinished(const QString &path);
  void onExportFailed(const QString &error);
  void saveProjectNow();
  void onNewProjectClicked();
  void onSaveProjectClicked();
  void onOpenProjectClicked();
  void onExitClicked();
  void rebuildRecentMenu();

private:
  void wireUiPointers();
  void setupProjectMenus();
  void populateStaticCombos();
  void populateBasemapList();
  void applyBasemapListToMap();
  void updateDownloadSourceLabel();
  void syncFormatComboToActiveBasemap();
  bool importBasemapPaths(const QStringList &paths);
  void removeBasemapItem(QListWidgetItem *item);
  QIcon fileBasemapIcon() const;
  void updateCoordinateLabels(const QRectF &lonLatRect);
  void updateProjectionLabel();
  void updateExportCrsCombo(const QRectF &lonLatRect);
  void updateDetailGsdLabel();
  void rebuildZoomCombo();
  void rebuildDetailLevelCombo();
  void refreshExportFilename();
  bool tryParseLatLon(const QString &text, double *latOut, double *lonOut) const;
  void jumpToLatLon(double lat, double lon);
  void startNominatimSearch(const QString &query);
  static QString sanitizeName(const QString &raw);
  static QString formatTag(GeoTiffExporter::Format format);
  QString makeExportFilename(const QString &rawName,
                             const QDateTime &when,
                             GeoTiffExporter::Format format) const;
  QString buildOutputPath() const;
  int selectedDetailZoom() const;
  int selectedExportEpsg() const;
  GeoTiffExporter::Format selectedFormat() const;
  QString activeBasemapId() const;

  bool loadProject(const QString &mptPath);
  void applyProjectState(const MapPreparationCore::ProjectState &state);
  MapPreparationCore::ProjectState captureProjectState() const;
  void setExportFolderFromProject();
  void scheduleProjectSave();
  void updateWindowTitle();

  std::unique_ptr<Ui::MapPreparationWidget> ui;

  MapWidget *m_map = nullptr;
  GeoTiffExporter *m_exporter = nullptr;
  QNetworkAccessManager *m_searchNam = nullptr;
  QNetworkReply *m_geocodeReply = nullptr;
  QElapsedTimer m_lastNominatimAt;

  QListWidget *m_basemapList = nullptr;
  QPushButton *m_importBasemapBtn = nullptr;
  QLabel *m_downloadSourceLabel = nullptr;
  QComboBox *m_projectionCombo = nullptr;
  QComboBox *m_zoomCombo = nullptr;
  QComboBox *m_exportCrsCombo = nullptr;
  QComboBox *m_detailLevelCombo = nullptr;
  QLabel *m_detailGsdLabel = nullptr;
  bool m_updatingZoomCombo = false;
  bool m_updatingDetailCombo = false;
  bool m_updatingExportCrs = false;
  bool m_updatingBasemapList = false;
  int m_preferredDetailZoom = 15;
  QComboBox *m_formatCombo = nullptr;
  QCheckBox *m_utmCheck = nullptr;
  QCheckBox *m_extentLabelCheck = nullptr;
  QLineEdit *m_searchEdit = nullptr;
  QPushButton *m_searchBtn = nullptr;
  QPushButton *m_browseBtn = nullptr;
  QLineEdit *m_folderEdit = nullptr;
  QLineEdit *m_nameEdit = nullptr;
  QLineEdit *m_filenameEdit = nullptr;
  bool m_filenameTouched = false;

  QPlainTextEdit *m_kmlEdit = nullptr;
  QPushButton *m_kmlCopyBtn = nullptr;
  QPushButton *m_kmlApplyBtn = nullptr;

  QLabel *m_projectionLabel = nullptr;
  QLabel *m_westLabel = nullptr;
  QLabel *m_eastLabel = nullptr;
  QLabel *m_northLabel = nullptr;
  QLabel *m_southLabel = nullptr;
  QLabel *m_extentLabel = nullptr;
  QLabel *m_metersLabel = nullptr;
  QLabel *m_utmZoneLabel = nullptr;
  QLabel *m_statusLabel = nullptr;
  QProgressBar *m_progress = nullptr;
  QPushButton *m_downloadBtn = nullptr;
  QAction *m_actionNewProject = nullptr;
  QAction *m_actionOpenProject = nullptr;
  QAction *m_actionSaveProject = nullptr;
  QAction *m_actionExit = nullptr;
  QMenu *m_recentMenu = nullptr;
  QToolButton *m_recentToolButton = nullptr;
  QLabel *m_projectPathLabel = nullptr;

  bool m_exporting = false;
  UtmMapWidget *m_utmMap = nullptr;

  QString m_mptPath;
  QString m_projectName;
  QTimer m_saveDebounce;
  bool m_loadingProject = false;
};
