#pragma once

#include <MapPreparationCore/GeoTiffExporter.h>

#include <QDateTime>
#include <QDialog>
#include <QPair>
#include <QRectF>
#include <QString>
#include <QVector>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTableWidget;

// Multi-basemap export: one GeoTIFF/COG per checked visible layer, shared AOI/CRS/name.
class ExportLayersDialog : public QDialog
{
  Q_OBJECT
public:
  struct LayerRow
  {
    QString basemapId;
    QString displayName;
    QString filePath; // set for file: basemaps
  };

  struct Params
  {
    QString exportFolder;
    QString namePrefix;
    QRectF selectionLonLat;
    int defaultDetailZoom = 15;
    // Fallback only; per-row format prefers Basemap::preferredFormatId (OSM→GeoTIFF).
    GeoTiffExporter::Format defaultFormat = GeoTiffExporter::Format::Cog;
    int defaultEpsg = 3857;
    QVector<QPair<QString, int>> epsgOptions;
    QVector<LayerRow> layers; // currently visible basemaps, list order
  };

  explicit ExportLayersDialog(const Params &params, QWidget *parent = nullptr);

private slots:
  void onStartClicked();
  void onCancelClicked();
  void refreshFilenamePreviews();
  void refreshPixelSizeColumn();
  void onExportProgress(const QString &message);
  void onExportFinished(const QString &path);
  void onExportFailed(const QString &error);

private:
  struct Job
  {
    QString basemapId;
    QString filePath;
    int detailZoom = 15;
    GeoTiffExporter::Format format = GeoTiffExporter::Format::Cog;
    QString outputPath;
    QString label;
    int tableRow = -1;
  };

  void populateTable();
  void fillDetailCombo(QComboBox *combo, const QString &basemapId, int preferredZoom) const;
  void setExportUiBusy(bool busy);
  void startNextJob();
  void finishBatch();
  void setRowProgress(int row, int valueOrBusy);
  void setRowFileSize(int row, const QString &text);
  QString formatFileSize(qint64 bytes) const;
  QString pixelSizeText(int detailZoom) const;
  double selectionCenterLat() const;
  QString sanitizeName(const QString &raw) const;
  static QString formatTag(GeoTiffExporter::Format format);
  QString makeFilename(const QString &rawName,
                       const QString &basemapId,
                       GeoTiffExporter::Format format,
                       int detailZoom,
                       int epsg,
                       const QDateTime &when) const;
  int currentEpsg() const;
  GeoTiffExporter::Format formatAtRow(int row) const;
  int detailZoomAtRow(int row) const;
  QProgressBar *progressBarAtRow(int row) const;

  Params m_params;
  QLabel *m_folderLabel = nullptr;
  QLineEdit *m_nameEdit = nullptr;
  QComboBox *m_epsgCombo = nullptr;
  QTableWidget *m_table = nullptr;
  QProgressBar *m_progress = nullptr;
  QLabel *m_statusLabel = nullptr;
  QPlainTextEdit *m_errorLog = nullptr;
  QPushButton *m_startBtn = nullptr;
  QPushButton *m_cancelBtn = nullptr;

  GeoTiffExporter *m_exporter = nullptr;
  QVector<Job> m_queue;
  int m_queueIndex = 0;
  int m_okCount = 0;
  int m_failCount = 0;
  bool m_running = false;
  QDateTime m_batchStamp;
};
