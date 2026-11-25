#include <MapPreparationUi/ExportLayersDialog.h>

#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/TileMath.h>

#include <QAbstractItemView>
#include <QComboBox>
#include <QDir>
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
  ColFormat,
  ColFilename,
  ColCount
};
} // namespace

ExportLayersDialog::ExportLayersDialog(const Params &params, QWidget *parent)
  : QDialog(parent)
  , m_params(params)
  , m_exporter(new GeoTiffExporter(this))
{
  setWindowTitle(tr("Export layers"));
  setModal(true);
  resize(920, 520);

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
    tr("Checked visible basemaps (list order). Same selection rectangle for every layer."),
    this));

  m_table = new QTableWidget(this);
  m_table->setColumnCount(ColCount);
  m_table->setHorizontalHeaderLabels({
    tr(""),
    tr("Layer"),
    tr("MapType"),
    tr("Detail Level"),
    tr("Format"),
    tr("Filename preview"),
  });
  m_table->horizontalHeader()->setStretchLastSection(true);
  m_table->horizontalHeader()->setSectionResizeMode(ColLayer, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColMapType, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColDetail, QHeaderView::ResizeToContents);
  m_table->horizontalHeader()->setSectionResizeMode(ColFormat, QHeaderView::ResizeToContents);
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
    const int row = m_table->rowCount();
    m_table->insertRow(row);

    auto *checkItem = new QTableWidgetItem();
    checkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    checkItem->setCheckState(Qt::Checked);
    checkItem->setData(Qt::UserRole, layer.basemapId);
    m_table->setItem(row, ColCheck, checkItem);

    auto *nameItem = new QTableWidgetItem(layer.displayName);
    nameItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    m_table->setItem(row, ColLayer, nameItem);

    auto *mapTypeItem = new QTableWidgetItem(Basemap::mapTypeTag(layer.basemapId));
    mapTypeItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    m_table->setItem(row, ColMapType, mapTypeItem);

    auto *detailCombo = new QComboBox(m_table);
    fillDetailCombo(detailCombo, layer.basemapId, m_params.defaultDetailZoom);
    connect(detailCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ExportLayersDialog::refreshFilenamePreviews);
    m_table->setCellWidget(row, ColDetail, detailCombo);

    auto *formatCombo = new QComboBox(m_table);
    formatCombo->addItem(tr("GeoTIFF"), QStringLiteral("geotiff"));
    formatCombo->addItem(tr("COG"), QStringLiteral("cog"));
    formatCombo->setCurrentIndex(m_params.defaultFormat == GeoTiffExporter::Format::Cog ? 1 : 0);
    connect(formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ExportLayersDialog::refreshFilenamePreviews);
    m_table->setCellWidget(row, ColFormat, formatCombo);

    auto *fileItem = new QTableWidgetItem(QStringLiteral("—"));
    fileItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    m_table->setItem(row, ColFilename, fileItem);
  }

  if (m_table->rowCount() == 0)
  {
    m_startBtn->setEnabled(false);
    m_statusLabel->setText(tr("No supported visible basemap layers to export."));
  }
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
  return QStringLiteral("%1_%2_%3_%4_%5_%6.tif")
    .arg(stamp, name, mapType)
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
  m_table->setEnabled(!busy);
  m_progress->setVisible(busy);
  m_cancelBtn->setEnabled(!busy);
  m_cancelBtn->setText(busy ? tr("Please wait…") : tr("Cancel"));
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

  m_queue.clear();
  for (int row = 0; row < m_table->rowCount(); ++row)
  {
    QTableWidgetItem *check = m_table->item(row, ColCheck);
    if (!check || check->checkState() != Qt::Checked)
    {
      continue;
    }
    Job job;
    job.basemapId = check->data(Qt::UserRole).toString();
    job.detailZoom = detailZoomAtRow(row);
    job.format = formatAtRow(row);
    QTableWidgetItem *fileItem = m_table->item(row, ColFilename);
    const QString fileName = fileItem ? fileItem->text() : QString();
    job.outputPath = QDir(m_params.exportFolder).filePath(fileName);
    job.label = Basemap::displayName(job.basemapId);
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
  m_statusLabel->setText(tr("Exporting %1 / %2: %3")
                           .arg(m_queueIndex + 1)
                           .arg(m_queue.size())
                           .arg(job.label));
  m_exporter->exportRectangle(m_params.selectionLonLat,
                              job.outputPath,
                              job.basemapId,
                              job.format,
                              job.detailZoom,
                              currentEpsg());
}

void ExportLayersDialog::onExportProgress(const QString &message)
{
  if (!m_running)
  {
    return;
  }
  m_statusLabel->setText(tr("[%1/%2] %3")
                           .arg(m_queueIndex + 1)
                           .arg(m_queue.size())
                           .arg(message));
}

void ExportLayersDialog::onExportFinished(const QString &path)
{
  if (!m_running)
  {
    return;
  }
  ++m_okCount;
  m_errorLog->appendPlainText(tr("OK: %1").arg(path));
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
  ++m_failCount;
  QString layer = QStringLiteral("?");
  if (m_queueIndex >= 0 && m_queueIndex < m_queue.size())
  {
    layer = m_queue.at(m_queueIndex).label;
  }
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
