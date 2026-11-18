#pragma once

#include <MapPreparationCore/GeoTiffExporter.h>

#include <QDateTime>
#include <QElapsedTimer>
#include <QWidget>

#include <memory>

class MapWidget;
class UtmMapWidget;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QPushButton;
class QProgressBar;
class QNetworkAccessManager;
class QNetworkReply;
class QPoint;

namespace Ui
{
class MapPreparationWidget;
}

class MapPreparationWidget : public QWidget
{
  Q_OBJECT
public:
  explicit MapPreparationWidget(QWidget *parent = nullptr);
  ~MapPreparationWidget() override;

private slots:
  void onSelectionChanged(const QRectF &lonLatRect);
  void onSelectionCommitted(const QRectF &lonLatRect);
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
  void onMapLayersChanged();
  void copyKmlRing();
  void applyKmlRing();
  void browseFolder();
  void downloadSelection();
  void onExportProgress(const QString &message);
  void onExportFinished(const QString &path);
  void onExportFailed(const QString &error);

private:
  void wireUiPointers();
  void populateStaticCombos();
  void populateBasemapList();
  void applyBasemapListToMap();
  void updateDownloadSourceLabel();
  void updateCoordinateLabels(const QRectF &lonLatRect);
  void updateProjectionLabel();
  void updateExportCrsCombo(const QRectF &lonLatRect);
  void configureUtmTabForSelection(const QRectF &lonLatRect);
  void updateUtmTabStatus(int epsg, const QString &zoneLabel);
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
  int selectedLongestSide() const;
  int selectedDetailZoom() const; // -1 = Auto
  int selectedExportEpsg() const;
  GeoTiffExporter::Format selectedFormat() const;
  QString activeBasemapId() const;

  std::unique_ptr<Ui::MapPreparationWidget> ui;

  MapWidget *m_map = nullptr;
  GeoTiffExporter *m_exporter = nullptr;
  QNetworkAccessManager *m_searchNam = nullptr;
  QNetworkReply *m_geocodeReply = nullptr;
  QElapsedTimer m_lastNominatimAt;

  QListWidget *m_basemapList = nullptr;
  QLabel *m_downloadSourceLabel = nullptr;
  QComboBox *m_projectionCombo = nullptr;
  QComboBox *m_zoomCombo = nullptr;
  QComboBox *m_exportCrsCombo = nullptr;
  QComboBox *m_detailLevelCombo = nullptr;
  QComboBox *m_resolutionCombo = nullptr;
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

  bool m_exporting = false;
  int m_utmTabEpsg = 0; // last configured Tab-2 UTM EPSG (0 = none)
  UtmMapWidget *m_utmMap = nullptr;
};
