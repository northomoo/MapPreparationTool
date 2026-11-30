#include <MapPreparationUi/ExportLayersDialog.h>

#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/LocalRaster.h>
#include <MapPreparationCore/TileMath.h>

#include <QAbstractItemView>
#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

namespace
{
enum Col
{
  ColCheck = 0,
  ColLayer,
  ColMapType,
  ColDetail,
  ColPixelSize,
  ColFormat,
  ColFilename,
  ColProgress,
  ColFileSize,
  ColCount
};

// valueOrBusy: -1 = busy/indeterminate, 0..100 = percent, -2 = reset/idle
} // namespace

ExportLayersDialog::ExportLayersDialog(const Params &params, QWidget *parent)
  : QDialog(parent)
  , m_params(params)
  , m_exporter(new GeoTiffExporter(this))
{
  setWindowTitle(tr("Export layers"));
  setModal(true);
  resize(1080, 560);

  auto *root = new QVBoxLayout(this);

  auto *form = new QFormLayout();
  m_folderLabel = new QLabel(m_params.exportFolder, this);
  m_folderLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_folderLabel->setStyleSheet(QStringLiteral("color:#444;"));
  form->addRow(tr("Target folder"), m_folderLabel);

  m_nameEdit = new QLineEdit(m_params.namePrefix, this);
  m_nameEdit->setPlaceholderText(tr("Name prefix (project / export name)"));
  form->addRow(tr("Name prefix"), m_nameEdit);

  m_epsgCombo = new QComboBox(this);
  for (const auto &opt : m_params.epsgOptions)
  {
    m_epsgCombo->addItem(opt.first, opt.second);
  }
  if (m_epsgCombo->count() == 0)
  {
    m_epsgCombo->addItem(tr("Web Mercator (EPSG:3857)"), 3857);
  }
  {
    const int idx = m_epsgCombo->findData(m_params.defaultEpsg);
    m_epsgCombo->setCurrentIndex(idx >= 0 ? idx : 0);
  }
  form->addRow(tr("Projection"), m_epsgCombo);
  root->addLayout(form);

  root->addWidget(new QLabel(
    tr("Checked visible basemaps (list order). Same selection rectangle for every layer. "
       "≈ pixel size uses Web Mercator GSD at selection center."),
    this));

  m_table = new QTableWidget(this);
  m_table->setColumnCount(ColCount);
  m_table->setHorizontalHeaderLabels({
    tr(""),
    tr("Layer"),
    tr("MapType"),
    tr("Detail Level"),
    tr("≈ m/px"),
    tr("Format"),
    tr("Filename preview"),
    tr("Progress"),
    tr("Size"),
  });
  m_table->horizontalHeader()->setStretchLastSection(false);
  m_table->horizontalHeader()->setSectionResizeMode(ColLayer, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColMapType, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColDetail, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColPixelSize, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColFormat, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColFilename, QHeaderView::Stretch);
  m_table->horizontalHeader()->setSectionResizeMode(ColProgress, QHeaderView::Fixed);
  m_table->horizontalHeader()->setSectionResizeMode(ColFileSize, QHeaderView::ResizeToContents);
  m_table->setColumnWidth(ColProgress, 110);
  m_table->verticalHeader()->setVisible(false);
  m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_table->setSelectionMode(QAbstractItemView::SingleSelection);
  m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  root->addWidget(m_table, 1);

  m_progress = new QProgressBar(this);
  m_progress->setMinimum(0);
  m_progress->setMaximum(0);
  m_progress->setVisible(false);
  root->addWidget(m_progress);

  m_statusLabel = new QLabel(tr("Review layers, then Start export."), this);
  m_statusLabel->setWordWrap(true);
  root->addWidget(m_statusLabel);

  m_errorLog = new QPlainTextEdit(this);
  m_errorLog->setReadOnly(true);
  m_errorLog->setMaximumHeight(100);
  m_errorLog->setPlaceholderText(tr("Errors will appear here…"));
  root->addWidget(m_errorLog);

  auto *buttons = new QHBoxLayout();
  buttons->addStretch(1);
  m_cancelBtn = new QPushButton(tr("Cancel"), this);
  m_startBtn = new QPushButton(tr("Start export"), this);
  m_startBtn->setDefault(true);
  buttons->addWidget(m_cancelBtn);
  buttons->addWidget(m_startBtn);
  root->addLayout(buttons);

  populateTable();
  refreshFilenamePreviews();
  refreshPixelSizeColumn();

  connect(m_nameEdit, &QLineEdit::textChanged, this, &ExportLayersDialog::refreshFilenamePreviews);
  connect(m_epsgCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &ExportLayersDialog::refreshFilenamePreviews);
  connect(m_startBtn, &QPushButton::clicked, this, &ExportLayersDialog::onStartClicked);
  connect(m_cancelBtn, &QPushButton::clicked, this, &ExportLayersDialog::onCancelClicked);
  connect(m_exporter, &GeoTiffExporter::progress, this, &ExportLayersDialog::onExportProgress);
  connect(m_exporter, &GeoTiffExporter::finished, this, &ExportLayersDialog::onExportFinished);
  connect(m_exporter, &GeoTiffExporter::failed, this, &ExportLayersDialog::onExportFailed);
}

void ExportLayersDialog::fillDetailCombo(QComboBox *combo, const QString &basemapId, int preferredZoom) const
{
  combo->clear();
  if (Basemap::isFileLayer(basemapId))
  {
    combo->addItem(tr("source — native"), preferredZoom);
    combo->setEnabled(false);
    return;
  }
  const int zMin = Basemap::minZoom(basemapId);
  const int zMax = Basemap::maxZoom(basemapId);
  for (int z = zMin; z <= zMax; ++z)
  {
    QString tip;
    if (z <= 4)
    {
      tip = tr("world");
    }
    else if (z <= 8)
    {
      tip = tr("region");
    }
    else if (z <= 12)
    {
      tip = tr("city");
    }
    else if (z <= 16)
    {
      tip = tr("streets");
    }
    else
    {
      tip = tr("detail");
    }
    combo->addItem(tr("z%1 — %2").arg(z).arg(tip), z);
  }
  const int want = qBound(zMin, preferredZoom, zMax);
  const int idx = combo->findData(want);
  combo->setCurrentIndex(idx >= 0 ? idx : 0);
}

void ExportLayersDialog::populateTable()
{
  m_table->setRowCount(0);
  for (const LayerRow &layer : m_params.layers)
  {
    if (!Basemap::isSupported(layer.basemapId))
    {
      continue;
    }
    const bool exportable = Basemap::canExportLayer(layer.basemapId);
    const bool isFile = Basemap::isFileLayer(layer.basemapId);
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    auto *checkItem = new QTableWidgetItem();
    checkItem->setFlags(exportable
                          ? (Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable)
                          : (Qt::ItemIsUserCheckable | Qt::ItemIsSelectable));
    checkItem->setCheckState(exportable ? Qt::Checked : Qt::Unchecked);
    checkItem->setData(Qt::UserRole, layer.basemapId);
    const QString filePath = !layer.filePath.isEmpty()
                               ? layer.filePath
                               : (isFile ? Basemap::filePathFromId(layer.basemapId) : QString());
    checkItem->setData(Qt::UserRole + 1, filePath);
    if (!exportable)
    {
      checkItem->setToolTip(tr("No free XYZ tiles wired for this layer yet."));
    }
    else if (isFile)
    {
      checkItem->setToolTip(tr("Local file export via gdalwarp AOI crop.\n%1")
                              .arg(QDir::toNativeSeparators(filePath)));
    }
    m_table->setItem(row, ColCheck, checkItem);

    auto *nameItem = new QTableWidgetItem(layer.displayName);
    nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    if (!exportable)
    {
      nameItem->setForeground(QBrush(QColor(QStringLiteral("#888"))));
      nameItem->setToolTip(Basemap::resolutionHints(layer.basemapId));
    }
    else if (isFile)
    {
      nameItem->setToolTip(QDir::toNativeSeparators(filePath));
    }
    m_table->setItem(row, ColLayer, nameItem);

    auto *mapTypeItem = new QTableWidgetItem(Basemap::mapTypeTag(layer.basemapId));
    mapTypeItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    m_table->setItem(row, ColMapType, mapTypeItem);

    auto *detailCombo = new QComboBox(m_table);
    fillDetailCombo(detailCombo, layer.basemapId, m_params.defaultDetailZoom);
    connect(detailCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this]()
            {
              refreshFilenamePreviews();
              refreshPixelSizeColumn();
            });
    m_table->setCellWidget(row, ColDetail, detailCombo);

    auto *pxItem = new QTableWidgetItem(QStringLiteral("—"));
    pxItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    pxItem->setToolTip(isFile
                         ? tr("File export keeps source resolution (Detail Level ignored).")
                         : tr("Approximate Web Mercator ground sample distance at selection center."));
    m_table->setItem(row, ColPixelSize, pxItem);

    auto *formatCombo = new QComboBox(m_table);
    formatCombo->addItem(tr("GeoTIFF"), QStringLiteral("geotiff"));
    formatCombo->addItem(tr("COG"), QStringLiteral("cog"));
    // OSM / file → GeoTIFF; other layers → COG.
    const QString prefer = Basemap::preferredFormatId(layer.basemapId);
    const int preferIdx = formatCombo->findData(prefer);
    formatCombo->setCurrentIndex(preferIdx >= 0 ? preferIdx : 0);
    if (isFile)
    {
      // File path always writes GeoTIFF via gdalwarp for now.
      formatCombo->setCurrentIndex(formatCombo->findData(QStringLiteral("geotiff")));
      formatCombo->setEnabled(false);
    }
    connect(formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ExportLayersDialog::refreshFilenamePreviews);
    m_table->setCellWidget(row, ColFormat, formatCombo);

    auto *fileItem = new QTableWidgetItem(QStringLiteral("—"));
    fileItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    m_table->setItem(row, ColFilename, fileItem);

    auto *bar = new QProgressBar(m_table);
    bar->setRange(0, 100);
    bar->setValue(0);
    bar->setTextVisible(true);
    bar->setFormat(QStringLiteral("%p%"));
    bar->setMinimumWidth(90);
    m_table->setCellWidget(row, ColProgress, bar);

    auto *sizeItem = new QTableWidgetItem(QStringLiteral("—"));
    sizeItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    m_table->setItem(row, ColFileSize, sizeItem);
  }

  if (m_table->rowCount() == 0)
  {
    m_startBtn->setEnabled(false);
    m_statusLabel->setText(tr("No supported visible basemap layers to export."));
  }
}

double ExportLayersDialog::selectionCenterLat() const
{
  if (TileMath::isValidLonLatRect(m_params.selectionLonLat))
  {
    return 0.5 * (m_params.selectionLonLat.top() + m_params.selectionLonLat.bottom());
  }
  return 0.0;
}

QString ExportLayersDialog::pixelSizeText(int detailZoom) const
{
  const double mpp = TileMath::webMercatorMetersPerPixel(selectionCenterLat(), detailZoom);
  if (mpp >= 100.0)
  {
    return tr("%1 m/px").arg(QString::number(mpp, 'f', 0));
  }
  if (mpp >= 10.0)
  {
    return tr("%1 m/px").arg(QString::number(mpp, 'f', 1));
  }
  if (mpp >= 1.0)
  {
    return tr("%1 m/px").arg(QString::number(mpp, 'f', 2));
  }
  return tr("%1 m/px").arg(QString::number(mpp, 'f', 3));
}

void ExportLayersDialog::refreshPixelSizeColumn()
{
  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    QTableWidgetItem *pxItem = m_table->item(row, ColPixelSize);
    if (!pxItem)
    {
      continue;
    }
    pxItem->setText(pixelSizeText(detailZoomAtRow(row)));
  }
}

QProgressBar *ExportLayersDialog::progressBarAtRow(int row) const
{
  return qobject_cast<QProgressBar *>(m_table->cellWidget(row, ColProgress));
}

void ExportLayersDialog::setRowProgress(int row, int valueOrBusy)
{
  QProgressBar *bar = progressBarAtRow(row);
  if (!bar)
  {
    return;
  }
  if (valueOrBusy < 0)
  {
    // Busy / indeterminate while downloading & stitching.
    bar->setRange(0, 0);
    bar->setFormat(tr("…"));
    return;
  }
  bar->setRange(0, 100);
  bar->setValue(qBound(0, valueOrBusy, 100));
  bar->setFormat(QStringLiteral("%p%"));
}

void ExportLayersDialog::setRowFileSize(int row, const QString &text)
{
  QTableWidgetItem *item = m_table->item(row, ColFileSize);
  if (item)
  {
    item->setText(text);
  }
}

QString ExportLayersDialog::formatFileSize(qint64 bytes) const
{
  if (bytes < 0)
  {
    return QStringLiteral("—");
  }
  const double b = static_cast<double>(bytes);
  if (b < 1024.0)
  {
    return tr("%1 B").arg(bytes);
  }
  if (b < 1024.0 * 1024.0)
  {
    return tr("%1 kB").arg(QString::number(b / 1024.0, 'f', (b < 10.0 * 1024.0) ? 1 : 0));
  }
  if (b < 1024.0 * 1024.0 * 1024.0)
  {
    return tr("%1 MB").arg(QString::number(b / (1024.0 * 1024.0), 'f', (b < 10.0 * 1024.0 * 1024.0) ? 2 : 1));
  }
  return tr("%1 GB").arg(QString::number(b / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

QString ExportLayersDialog::sanitizeName(const QString &raw) const
{
  QString s = raw.trimmed();
  static const QRegularExpression bad(QStringLiteral(R"([\\/:*?"<>|\x00-\x1F]+)"));
  s.replace(bad, QStringLiteral("_"));
  s.replace(QLatin1Char(' '), QLatin1Char('_'));
  static const QRegularExpression multiUnderscore(QStringLiteral("_{2,}"));
  s.replace(multiUnderscore, QStringLiteral("_"));
  while (s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char('_')))
  {
    s.remove(0, 1);
  }
  while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char('_')))
  {
    s.chop(1);
  }
  if (s.isEmpty())
  {
    s = QStringLiteral("export");
  }
  if (s.size() > 80)
  {
    s = s.left(80);
  }
  return s;
}

QString ExportLayersDialog::formatTag(GeoTiffExporter::Format format)
{
  return (format == GeoTiffExporter::Format::Cog) ? QStringLiteral("COG")
                                                  : QStringLiteral("GeoTIFF");
}

QString ExportLayersDialog::makeFilename(const QString &rawName,
                                         const QString &basemapId,
                                         GeoTiffExporter::Format format,
                                         int detailZoom,
                                         int epsg,
                                         const QDateTime &when) const
{
  const QString stamp = when.toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
  const QString name = sanitizeName(rawName);
  const QString mapType = Basemap::mapTypeTag(basemapId);
  const QString src = Basemap::sourceAbbr(basemapId);
  return QStringLiteral("%1_%2_%3_%4_%5_%6_%7.tif")
    .arg(stamp, name, mapType, src)
    .arg(epsg)
    .arg(formatTag(format), QString::number(detailZoom));
}

int ExportLayersDialog::currentEpsg() const
{
  const int epsg = m_epsgCombo->currentData().toInt();
  return epsg > 0 ? epsg : 3857;
}

GeoTiffExporter::Format ExportLayersDialog::formatAtRow(int row) const
{
  auto *combo = qobject_cast<QComboBox *>(m_table->cellWidget(row, ColFormat));
  if (!combo)
  {
    return GeoTiffExporter::Format::Cog;
  }
  return (combo->currentData().toString() == QLatin1String("cog"))
           ? GeoTiffExporter::Format::Cog
           : GeoTiffExporter::Format::GeoTiff;
}

int ExportLayersDialog::detailZoomAtRow(int row) const
{
  auto *combo = qobject_cast<QComboBox *>(m_table->cellWidget(row, ColDetail));
  if (!combo)
  {
    return m_params.defaultDetailZoom;
  }
  const int z = combo->currentData().toInt();
  return z >= 0 ? z : m_params.defaultDetailZoom;
}

void ExportLayersDialog::refreshFilenamePreviews()
{
  const QDateTime when = m_running ? m_batchStamp : QDateTime::currentDateTime();
  const int epsg = currentEpsg();
  const QString name = m_nameEdit->text();
  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    QTableWidgetItem *idItem = m_table->item(row, ColCheck);
    QTableWidgetItem *fileItem = m_table->item(row, ColFilename);
    if (!idItem || !fileItem)
    {
      continue;
    }
    const QString id = idItem->data(Qt::UserRole).toString();
    fileItem->setText(makeFilename(name, id, formatAtRow(row), detailZoomAtRow(row), epsg, when));
  }
}

void ExportLayersDialog::setExportUiBusy(bool busy)
{
  m_running = busy;
  m_startBtn->setEnabled(!busy && m_table->rowCount() > 0);
  m_nameEdit->setEnabled(!busy);
  m_epsgCombo->setEnabled(!busy);
  m_progress->setVisible(busy);
  m_cancelBtn->setEnabled(!busy);
  m_cancelBtn->setText(busy ? tr("Please wait…") : tr("Cancel"));

  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    if (auto *detail = qobject_cast<QComboBox *>(m_table->cellWidget(row, ColDetail)))
    {
      detail->setEnabled(!busy);
    }
    if (auto *fmt = qobject_cast<QComboBox *>(m_table->cellWidget(row, ColFormat)))
    {
      fmt->setEnabled(!busy);
    }
    QTableWidgetItem *check = m_table->item(row, ColCheck);
    if (check && Basemap::canExportLayer(check->data(Qt::UserRole).toString()))
    {
      check->setFlags(busy
                        ? (Qt::ItemIsUserCheckable | Qt::ItemIsSelectable)
                        : (Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable));
    }
  }
}

void ExportLayersDialog::onStartClicked()
{
  if (m_running)
  {
    return;
  }
  if (!TileMath::isValidLonLatRect(m_params.selectionLonLat))
  {
    QMessageBox::warning(this, tr("No selection"), tr("Selection rectangle is invalid."));
    return;
  }

  if (!QDir().mkpath(m_params.exportFolder))
  {
    QMessageBox::critical(this, tr("Folder"),
                          tr("Could not create folder:\n%1").arg(m_params.exportFolder));
    return;
  }

  m_batchStamp = QDateTime::currentDateTime();
  refreshFilenamePreviews();
  refreshPixelSizeColumn();

  m_queue.clear();
  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    setRowProgress(row, 0);
    setRowFileSize(row, QStringLiteral("—"));

    QTableWidgetItem *check = m_table->item(row, ColCheck);
    if (!check || check->checkState() != Qt::Checked)
    {
      continue;
    }
    Job job;
    job.basemapId = check->data(Qt::UserRole).toString();
    if (!Basemap::canExportLayer(job.basemapId))
    {
      continue;
    }
    job.filePath = check->data(Qt::UserRole + 1).toString();
    if (Basemap::isFileLayer(job.basemapId) && job.filePath.isEmpty())
    {
      job.filePath = Basemap::filePathFromId(job.basemapId);
    }
    job.detailZoom = detailZoomAtRow(row);
    job.format = formatAtRow(row);
    QTableWidgetItem *fileItem = m_table->item(row, ColFilename);
    const QString fileName = fileItem ? fileItem->text() : QString();
    job.outputPath = QDir(m_params.exportFolder).filePath(fileName);
    job.label = Basemap::displayName(job.basemapId);
    job.tableRow = row;
    m_queue.push_back(job);
  }

  if (m_queue.isEmpty())
  {
    QMessageBox::information(this, tr("Export layers"), tr("Check at least one layer."));
    return;
  }

  m_queueIndex = 0;
  m_okCount = 0;
  m_failCount = 0;
  m_errorLog->clear();
  setExportUiBusy(true);
  m_statusLabel->setText(tr("Starting export of %1 layer(s)…").arg(m_queue.size()));
  startNextJob();
}

void ExportLayersDialog::startNextJob()
{
  if (m_queueIndex >= m_queue.size())
  {
    finishBatch();
    return;
  }
  const Job &job = m_queue.at(m_queueIndex);
  setRowProgress(job.tableRow, -1);
  m_statusLabel->setText(tr("Exporting %1 / %2: %3")
                           .arg(m_queueIndex + 1)
                           .arg(m_queue.size())
                           .arg(job.label));

  if (Basemap::isFileLayer(job.basemapId))
  {
    QString err;
    m_statusLabel->setText(tr("Exporting %1 / %2: %3 (gdalwarp…)")
                             .arg(m_queueIndex + 1)
                             .arg(m_queue.size())
                             .arg(job.label));
    const bool ok = MapPreparationCore::LocalRaster::exportAoi(
      job.filePath, m_params.selectionLonLat, job.outputPath, currentEpsg(), &err);
    // Defer so progress UI can paint before the next job.
    QTimer::singleShot(0, this, [this, ok, err, path = job.outputPath]()
    {
      if (ok)
      {
        onExportFinished(path);
      }
      else
      {
        onExportFailed(err.isEmpty() ? tr("File basemap export failed.") : err);
      }
    });
    return;
  }

  m_exporter->exportRectangle(m_params.selectionLonLat,
                              job.outputPath,
                              job.basemapId,
                              job.format,
                              job.detailZoom,
                              currentEpsg());
}

void ExportLayersDialog::onExportProgress(const QString &message)
{
  if (!m_running || m_queueIndex < 0 || m_queueIndex >= m_queue.size())
  {
    return;
  }
  const int row = m_queue.at(m_queueIndex).tableRow;
  setRowProgress(row, -1);
  // Soft stage hints from exporter messages.
  if (message.contains(QStringLiteral("Stitching"), Qt::CaseInsensitive)
      || message.contains(QStringLiteral("writing"), Qt::CaseInsensitive))
  {
    QProgressBar *bar = progressBarAtRow(row);
    if (bar)
    {
      bar->setRange(0, 100);
      bar->setValue(85);
      bar->setFormat(tr("Writing…"));
    }
  }
  m_statusLabel->setText(tr("[%1/%2] %3")
                           .arg(m_queueIndex + 1)
                           .arg(m_queue.size())
                           .arg(message));
}

void ExportLayersDialog::onExportFinished(const QString &path)
{
  if (!m_running || m_queueIndex < 0 || m_queueIndex >= m_queue.size())
  {
    return;
  }
  const int row = m_queue.at(m_queueIndex).tableRow;
  setRowProgress(row, 100);
  const QFileInfo fi(path);
  setRowFileSize(row, fi.exists() ? formatFileSize(fi.size()) : QStringLiteral("—"));
  ++m_okCount;
  m_errorLog->appendPlainText(tr("OK: %1 (%2)")
                                .arg(path, fi.exists() ? formatFileSize(fi.size()) : QStringLiteral("?")));
  ++m_queueIndex;
  QTimer::singleShot(0, this, [this]()
  {
    startNextJob();
  });
}

void ExportLayersDialog::onExportFailed(const QString &error)
{
  if (!m_running)
  {
    return;
  }
  QString layer = QStringLiteral("?");
  int row = -1;
  if (m_queueIndex >= 0 && m_queueIndex < m_queue.size())
  {
    layer = m_queue.at(m_queueIndex).label;
    row = m_queue.at(m_queueIndex).tableRow;
  }
  if (row >= 0)
  {
    QProgressBar *bar = progressBarAtRow(row);
    if (bar)
    {
      bar->setRange(0, 100);
      bar->setValue(0);
      bar->setFormat(tr("Failed"));
    }
    setRowFileSize(row, QStringLiteral("—"));
  }
  ++m_failCount;
  m_errorLog->appendPlainText(tr("FAIL (%1): %2").arg(layer, error));
  ++m_queueIndex;
  QTimer::singleShot(0, this, [this]()
  {
    startNextJob();
  });
}

void ExportLayersDialog::finishBatch()
{
  setExportUiBusy(false);
  m_cancelBtn->setText(tr("Close"));
  m_statusLabel->setText(tr("Done: %1 succeeded, %2 failed.")
                           .arg(m_okCount)
                           .arg(m_failCount));
  if (m_failCount == 0)
  {
    QMessageBox::information(this,
                             tr("Export complete"),
                             tr("Wrote %1 file(s) to:\n%2")
                               .arg(m_okCount)
                               .arg(m_params.exportFolder));
  }
  else
  {
    QMessageBox::warning(this,
                         tr("Export finished with errors"),
                         tr("%1 succeeded, %2 failed. See the error list.")
                           .arg(m_okCount)
                           .arg(m_failCount));
  }
}

void ExportLayersDialog::onCancelClicked()
{
  if (m_running)
  {
    return;
  }
  reject();
}
