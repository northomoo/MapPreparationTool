#include <MapPreparationUi/MapPreparationWidget.h>
#include "ui_MapPreparationWidget.h"
#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GeoCoords.h>
#include <MapPreparationCore/KmlCoords.h>
#include <MapPreparationCore/LocalRaster.h>
#include <MapPreparationCore/ProjectFile.h>
#include <MapPreparationCore/TileMath.h>
#include <MapPreparationUi/ExportLayersDialog.h>
#include <MapPreparationUi/MapWidget.h>
#include <MapPreparationUi/ProjectStartupDialog.h>
#include <MapPreparationUi/RecentProjects.h>
#include <MapPreparationUi/UtmMapWidget.h>

#include <QAbstractItemModel>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QMimeData>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <cmath>

using MapPreparationCore::ProjectFile;
using MapPreparationCore::ProjectState;

MapPreparationWidget::MapPreparationWidget(QWidget *parent)
  : QMainWindow(parent)
  , ui(new Ui::MapPreparationWidget)
  , m_exporter(new GeoTiffExporter(this))
  , m_searchNam(new QNetworkAccessManager(this))
{
  m_lastNominatimAt.invalidate();
  ui->setupUi(this);
  wireUiPointers();
  setupProjectMenus();
  populateStaticCombos();
  populateBasemapList();

  ui->projectionLabel->setStyleSheet(QStringLiteral("QLabel { color: #444; font-size: 11px; }"));
  for (QLabel *lab : {m_westLabel, m_eastLabel, m_northLabel, m_southLabel,
                      m_extentLabel, m_metersLabel, m_utmZoneLabel})
  {
    lab->setTextInteractionFlags(Qt::TextSelectableByMouse);
  }

  m_utmCheck->setToolTip(tr("Overlay standard 6° UTM zone boundaries and labels (N/S)."));
  m_extentLabelCheck->setToolTip(tr("Draw width × height (rounded km) next to the selection."));
  m_zoomCombo->setToolTip(tr("Map view zoom only — does not change download detail."));
  m_projectionCombo->setToolTip(
    tr("Basemap imagery is always Web Mercator. UTM focus highlights the active zone grid."));
  m_exportCrsCombo->setToolTip(
    tr("Download CRS for GeoTIFF tags / geotransform.\n"
       "Default: Web Mercator (EPSG:3857).\n"
       "UTM uses the selection’s primary zone (326xx/327xx).\n"
       "Pixels stay Mercator tile-native; UTM is axis-aligned tagging (no warp)."));
  m_detailLevelCombo->setToolTip(
    tr("Detail Level: basemap tile zoom for the export mosaic.\n"
       "Independent of Zoom Level (map view).\n"
       "Output size = native mosaic at this zoom (no pixel max cap)."));
  if (m_detailGsdLabel)
  {
    m_detailGsdLabel->setToolTip(
      tr("Approximate Web Mercator ground sample distance at selection/map center\n"
         "for the Detail Level tile zoom: cos(lat)·156543/2^z m/px."));
  }
  if (m_kmlEdit)
  {
    m_kmlEdit->setToolTip(
      tr("Copy/Apply selection coordinates.\n"
         "Display format: GeoJSON Polygon with [lon, lat] (EPSG:4326).\n"
         "Apply also accepts Feature/FeatureCollection, coordinate arrays,\n"
         "or loose lon,lat (or lat,lon when detectable) number sequences."));
  }

  // Default: UTM zone overlay on (map widget + checkbox stay in sync).
  m_utmCheck->setChecked(true);
  m_map->setShowUtmZones(true);

  m_folderEdit->setReadOnly(true);
  m_folderEdit->setToolTip(tr("Downloads go to the current project’s export/ folder."));
  m_browseBtn->setToolTip(tr("Reset export folder to <project>/export/"));

  m_saveDebounce.setSingleShot(true);
  m_saveDebounce.setInterval(750);
  connect(&m_saveDebounce, &QTimer::timeout, this, &MapPreparationWidget::saveProjectNow);

  updateDownloadSourceLabel();
  updateExportCrsCombo(QRectF());
  refreshExportFilename();
  updateDetailGsdLabel();

  ui->mainSplitter->setStretchFactor(0, 0);
  ui->mainSplitter->setStretchFactor(1, 4);
  ui->mainSplitter->setStretchFactor(2, 1);
  ui->mainSplitter->setSizes({220, 780, 380});

  connect(m_map, &MapWidget::selectionChanged, this, &MapPreparationWidget::onSelectionChanged);
  connect(m_map, &MapWidget::projectionChanged, this, &MapPreparationWidget::onMapProjectionChanged);
  connect(m_map, &MapWidget::zoomChanged, this, &MapPreparationWidget::onMapZoomChanged);
  connect(m_map, &MapWidget::viewChanged, this, &MapPreparationWidget::onMapViewChanged);
  connect(m_map, &MapWidget::layersChanged, this, &MapPreparationWidget::onMapLayersChanged);
  if (m_utmMap)
  {
    connect(m_utmMap, &UtmMapWidget::statusMessage, this, [this](const QString &msg)
    {
      m_statusLabel->setText(msg);
    });
    connect(m_utmMap, &UtmMapWidget::crsChanged, this, &MapPreparationWidget::updateProjectionLabel);
  }
  connect(m_projectionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &MapPreparationWidget::onProjectionChanged);
  connect(m_zoomCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &MapPreparationWidget::onZoomComboChanged);
  connect(m_detailLevelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &MapPreparationWidget::onDetailLevelChanged);
  connect(m_exportCrsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &MapPreparationWidget::onExportCrsChanged);
  connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &MapPreparationWidget::onFormatChanged);
  connect(m_utmCheck, &QCheckBox::toggled, this, &MapPreparationWidget::onUtmToggled);
  connect(m_extentLabelCheck, &QCheckBox::toggled, this, &MapPreparationWidget::onExtentLabelToggled);
  connect(m_searchBtn, &QPushButton::clicked, this, &MapPreparationWidget::onSearchGo);
  connect(m_searchEdit, &QLineEdit::returnPressed, this, &MapPreparationWidget::onSearchGo);
  connect(m_basemapList, &QListWidget::itemChanged, this, &MapPreparationWidget::onBasemapItemChanged);
  connect(m_basemapList->model(), &QAbstractItemModel::rowsMoved,
          this, &MapPreparationWidget::onBasemapRowsMoved);
  connect(m_basemapList, &QListWidget::customContextMenuRequested,
          this, &MapPreparationWidget::onBasemapContextMenu);
  if (m_importBasemapBtn)
  {
    connect(m_importBasemapBtn, &QPushButton::clicked, this, &MapPreparationWidget::onImportBasemapFiles);
  }
  if (m_basemapList)
  {
    m_basemapList->installEventFilter(this);
    m_basemapList->viewport()->installEventFilter(this);
    m_basemapList->setAcceptDrops(true);
    m_basemapList->viewport()->setAcceptDrops(true);
  }
  connect(m_kmlCopyBtn, &QPushButton::clicked, this, &MapPreparationWidget::copyKmlRing);
  connect(m_kmlApplyBtn, &QPushButton::clicked, this, &MapPreparationWidget::applyKmlRing);
  updateProjectionLabel();
  rebuildZoomCombo();
  rebuildDetailLevelCombo();
  connect(m_browseBtn, &QPushButton::clicked, this, &MapPreparationWidget::browseFolder);
  connect(m_downloadBtn, &QPushButton::clicked, this, &MapPreparationWidget::downloadSelection);
  connect(m_exporter, &GeoTiffExporter::progress, this, &MapPreparationWidget::onExportProgress);
  connect(m_exporter, &GeoTiffExporter::finished, this, &MapPreparationWidget::onExportFinished);
  connect(m_exporter, &GeoTiffExporter::failed, this, &MapPreparationWidget::onExportFailed);
  connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString &)
  {
    if (!m_filenameTouched)
    {
      refreshExportFilename();
    }
  });
  connect(m_filenameEdit, &QLineEdit::textEdited, this, [this](const QString &)
  {
    m_filenameTouched = true;
  });
}

MapPreparationWidget::~MapPreparationWidget() = default;

void MapPreparationWidget::wireUiPointers()
{
  m_map = ui->mapWidget;
  m_basemapList = ui->basemapList;
  m_basemapList->setContextMenuPolicy(Qt::CustomContextMenu);
  m_importBasemapBtn = ui->importBasemapBtn;
  m_downloadSourceLabel = ui->downloadSourceLabel;
  m_zoomCombo = ui->zoomCombo;
  m_projectionCombo = ui->projectionCombo;
  m_projectionLabel = ui->projectionLabel;
  m_utmCheck = ui->utmCheck;
  m_searchEdit = ui->searchEdit;
  m_searchBtn = ui->searchBtn;
  m_extentLabelCheck = ui->extentLabelCheck;
  m_westLabel = ui->westLabel;
  m_eastLabel = ui->eastLabel;
  m_northLabel = ui->northLabel;
  m_southLabel = ui->southLabel;
  m_extentLabel = ui->extentLabel;
  m_metersLabel = ui->metersLabel;
  m_utmZoneLabel = ui->utmZoneLabel;
  m_kmlEdit = ui->kmlEdit;
  m_kmlCopyBtn = ui->kmlCopyBtn;
  m_kmlApplyBtn = ui->kmlApplyBtn;
  m_exportCrsCombo = ui->exportCrsCombo;
  m_detailLevelCombo = ui->detailLevelCombo;
  m_detailGsdLabel = ui->detailGsdLabel;
  m_folderEdit = ui->folderEdit;
  m_browseBtn = ui->browseBtn;
  m_nameEdit = ui->nameEdit;
  m_formatCombo = ui->formatCombo;
  m_filenameEdit = ui->filenameEdit;
  m_downloadBtn = ui->downloadBtn;
  m_progress = ui->progress;
  m_statusLabel = ui->statusLabel;
  m_utmMap = ui->utmMapWidget;
}

void MapPreparationWidget::setupProjectMenus()
{
  const QStyle *st = style();
  m_actionNewProject = new QAction(st->standardIcon(QStyle::SP_FileIcon), tr("&New Project…"), this);
  m_actionNewProject->setShortcut(QKeySequence::New);
  m_actionNewProject->setToolTip(tr("Create a new .mpt project"));

  m_actionOpenProject = new QAction(st->standardIcon(QStyle::SP_DirOpenIcon), tr("&Open…"), this);
  m_actionOpenProject->setShortcut(QKeySequence::Open);
  m_actionOpenProject->setToolTip(tr("Open an existing .mpt project"));

  m_actionSaveProject = new QAction(st->standardIcon(QStyle::SP_DialogSaveButton), tr("&Save"), this);
  m_actionSaveProject->setShortcut(QKeySequence::Save);
  m_actionSaveProject->setToolTip(tr("Write the current .mpt now (viewport, basemaps, selection…)"));

  m_actionExit = new QAction(tr("E&xit"), this);
  m_actionExit->setShortcut(QKeySequence::Quit);
  m_actionExit->setMenuRole(QAction::QuitRole);

  m_recentMenu = new QMenu(tr("&Recent"), this);
  connect(m_recentMenu, &QMenu::aboutToShow, this, &MapPreparationWidget::rebuildRecentMenu);

  QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
  fileMenu->addAction(m_actionNewProject);
  fileMenu->addAction(m_actionOpenProject);
  fileMenu->addMenu(m_recentMenu);
  fileMenu->addSeparator();
  fileMenu->addAction(m_actionSaveProject);
  fileMenu->addSeparator();
  fileMenu->addAction(m_actionExit);

  QToolBar *tb = ui->projectToolBar;
  tb->clear();
  tb->addAction(m_actionNewProject);
  tb->addAction(m_actionOpenProject);
  tb->addAction(m_actionSaveProject);
  m_recentToolButton = new QToolButton(tb);
  m_recentToolButton->setIcon(st->standardIcon(QStyle::SP_FileDialogDetailedView));
  m_recentToolButton->setToolTip(tr("Recent projects"));
  m_recentToolButton->setPopupMode(QToolButton::InstantPopup);
  m_recentToolButton->setMenu(m_recentMenu);
  m_recentToolButton->setAutoRaise(true);
  tb->addWidget(m_recentToolButton);

  m_projectPathLabel = new QLabel(QStringLiteral("—"), this);
  m_projectPathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_projectPathLabel->setStyleSheet(QStringLiteral("color:#555;"));
  statusBar()->addWidget(m_projectPathLabel, 1);

  connect(m_actionNewProject, &QAction::triggered, this, &MapPreparationWidget::onNewProjectClicked);
  connect(m_actionOpenProject, &QAction::triggered, this, &MapPreparationWidget::onOpenProjectClicked);
  connect(m_actionSaveProject, &QAction::triggered, this, &MapPreparationWidget::onSaveProjectClicked);
  connect(m_actionExit, &QAction::triggered, this, &MapPreparationWidget::onExitClicked);

  rebuildRecentMenu();
}

void MapPreparationWidget::populateStaticCombos()
{
  m_projectionCombo->addItem(tr("Web Mercator (EPSG:3857)"),
                             static_cast<int>(MapWidget::ProjectionMode::WebMercator));
  m_projectionCombo->addItem(tr("UTM focus (grid; tiles stay Mercator)"),
                             static_cast<int>(MapWidget::ProjectionMode::UtmFocus));

  m_formatCombo->addItem(tr("GeoTIFF (.tif)"), QStringLiteral("geotiff"));
  m_formatCombo->addItem(tr("Cloud Optimized GeoTIFF (COG)"), QStringLiteral("cog"));
  m_formatCombo->addItem(tr("JPG (TODO)"), QStringLiteral("jpg"));
  if (auto *model = qobject_cast<QStandardItemModel *>(m_formatCombo->model()))
  {
    if (model->item(2))
    {
      model->item(2)->setEnabled(false);
    }
  }
  // OSM → GeoTIFF; other active layers → COG.
  const int fmtIdx = m_formatCombo->findData(Basemap::preferredFormatId(activeBasemapId()));
  m_formatCombo->setCurrentIndex(fmtIdx >= 0 ? fmtIdx : 0);
}

QIcon MapPreparationWidget::fileBasemapIcon() const
{
  return style()->standardIcon(QStyle::SP_FileIcon);
}

void MapPreparationWidget::populateBasemapList()
{
  m_updatingBasemapList = true;
  m_basemapList->clear();
  for (const BasemapLayer &layer : m_map->layers())
  {
    auto *item = new QListWidgetItem(Basemap::displayName(layer.id), m_basemapList);
    item->setData(Qt::UserRole, layer.id);
    if (Basemap::isFileLayer(layer.id))
    {
      const QString path = !layer.filePath.isEmpty() ? layer.filePath : Basemap::filePathFromId(layer.id);
      item->setData(Qt::UserRole + 1, path);
      item->setIcon(fileBasemapIcon());
    }
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable
                   | Qt::ItemIsDragEnabled);
    item->setCheckState(layer.visible ? Qt::Checked : Qt::Unchecked);
    if (Basemap::isFileLayer(layer.id))
    {
      const QString path = item->data(Qt::UserRole + 1).toString();
      item->setToolTip(tr("Local file\n%1\nOpacity %2% — right-click for info / opacity / remove")
                         .arg(QDir::toNativeSeparators(path))
                         .arg(qRound(layer.opacity * 100.0)));
    }
    else if (!Basemap::canFetchTiles(layer.id))
    {
      item->setToolTip(tr("%1\n\nStub layer — no free XYZ tiles yet. Right-click for details.")
                         .arg(Basemap::displayName(layer.id)));
    }
    else
    {
      item->setToolTip(tr("Opacity %1% — right-click for info / transparency")
                         .arg(qRound(layer.opacity * 100.0)));
    }
  }
  m_updatingBasemapList = false;
  updateDownloadSourceLabel();
}

void MapPreparationWidget::applyBasemapListToMap()
{
  QVector<BasemapLayer> layers;
  layers.reserve(m_basemapList->count());
  const QVector<BasemapLayer> current = m_map->layers();
  auto findCurrent = [&](const QString &id) -> BasemapLayer
  {
    for (const BasemapLayer &layer : current)
    {
      if (layer.id == id)
      {
        return layer;
      }
    }
    return BasemapLayer{};
  };
  for (int i = 0; i < m_basemapList->count(); ++i)
  {
    QListWidgetItem *item = m_basemapList->item(i);
    BasemapLayer layer;
    layer.id = item->data(Qt::UserRole).toString();
    layer.visible = (item->checkState() == Qt::Checked);
    const BasemapLayer prev = findCurrent(layer.id);
    layer.opacity = prev.id == layer.id ? prev.opacity : 1.0;
    if (Basemap::isFileLayer(layer.id))
    {
      layer.filePath = item->data(Qt::UserRole + 1).toString();
      if (layer.filePath.isEmpty())
      {
        layer.filePath = prev.filePath.isEmpty() ? Basemap::filePathFromId(layer.id) : prev.filePath;
      }
    }
    layers.push_back(layer);
  }
  m_map->setLayers(layers);
  if (m_utmMap)
  {
    m_utmMap->setLayers(layers);
  }
  updateDownloadSourceLabel();
  rebuildZoomCombo();
  rebuildDetailLevelCombo();
  syncFormatComboToActiveBasemap();
  if (!m_filenameTouched)
  {
    refreshExportFilename();
  }
  scheduleProjectSave();
}

void MapPreparationWidget::updateDownloadSourceLabel()
{
  const QString id = activeBasemapId();
  m_downloadSourceLabel->setText(
    tr("%1 (topmost checked)\n%2")
      .arg(Basemap::displayName(id), Basemap::zoomRangeLabel(id)));
}

void MapPreparationWidget::syncFormatComboToActiveBasemap()
{
  if (!m_formatCombo || m_loadingProject)
  {
    return;
  }
  const QString want = Basemap::preferredFormatId(activeBasemapId());
  const int idx = m_formatCombo->findData(want);
  if (idx >= 0 && idx != m_formatCombo->currentIndex())
  {
    m_formatCombo->setCurrentIndex(idx);
  }
}

void MapPreparationWidget::onBasemapItemChanged(QListWidgetItem *)
{
  if (m_updatingBasemapList)
  {
    return;
  }
  applyBasemapListToMap();
}

void MapPreparationWidget::onBasemapRowsMoved()
{
  if (m_updatingBasemapList)
  {
    return;
  }
  applyBasemapListToMap();
}

void MapPreparationWidget::onImportBasemapFiles()
{
  const QString startDir = m_mptPath.isEmpty()
                             ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                             : QFileInfo(m_mptPath).absolutePath();
  const QStringList paths = QFileDialog::getOpenFileNames(
    this,
    tr("Import basemap file"),
    startDir,
    MapPreparationCore::LocalRaster::supportedNameFilters().join(QStringLiteral(";;")));
  if (paths.isEmpty())
  {
    return;
  }
  importBasemapPaths(paths);
}

bool MapPreparationWidget::importBasemapPaths(const QStringList &paths)
{
  if (!m_map || paths.isEmpty())
  {
    return false;
  }
  QVector<BasemapLayer> layers = m_map->layers();
  int added = 0;
  QStringList skipped;
  for (const QString &raw : paths)
  {
    const QFileInfo fi(raw);
    if (!fi.exists() || !fi.isFile())
    {
      skipped << raw;
      continue;
    }
    if (!MapPreparationCore::LocalRaster::isSupportedFileName(fi.fileName()))
    {
      skipped << fi.fileName();
      continue;
    }
    const QString id = Basemap::fileLayerId(fi.absoluteFilePath());
    bool exists = false;
    for (const BasemapLayer &layer : layers)
    {
      if (layer.id == id)
      {
        exists = true;
        break;
      }
    }
    if (exists)
    {
      skipped << fi.fileName() + tr(" (already in list)");
      continue;
    }
    BasemapLayer layer;
    layer.id = id;
    layer.filePath = fi.absoluteFilePath();
    layer.visible = true;
    layer.opacity = 1.0;
    // Insert at top so it becomes the uppermost layer.
    layers.prepend(layer);
    ++added;

    // Zoom to georeferenced extent when available.
    const MapPreparationCore::LocalRasterInfo info =
      MapPreparationCore::LocalRaster::probe(layer.filePath);
    if (info.hasWgs84Bounds && m_map)
    {
      m_map->fitLonLatRect(info.wgs84Bounds);
    }
  }
  if (added > 0)
  {
    m_map->setLayers(layers);
    if (m_utmMap)
    {
      m_utmMap->setLayers(layers);
    }
    populateBasemapList();
    scheduleProjectSave();
    m_statusLabel->setText(tr("Imported %1 local basemap file(s).").arg(added));
  }
  if (!skipped.isEmpty() && added == 0)
  {
    QMessageBox::warning(this,
                         tr("Import basemap"),
                         tr("No files imported:\n%1").arg(skipped.join(QLatin1Char('\n'))));
  }
  return added > 0;
}

void MapPreparationWidget::removeBasemapItem(QListWidgetItem *item)
{
  if (!item || !m_map)
  {
    return;
  }
  const QString id = item->data(Qt::UserRole).toString();
  if (!Basemap::isFileLayer(id))
  {
    return;
  }
  QVector<BasemapLayer> layers = m_map->layers();
  for (int i = 0; i < layers.size(); ++i)
  {
    if (layers.at(i).id == id)
    {
      layers.removeAt(i);
      break;
    }
  }
  if (layers.isEmpty())
  {
    return;
  }
  bool any = false;
  for (const BasemapLayer &layer : layers)
  {
    any = any || layer.visible;
  }
  if (!any)
  {
    layers[0].visible = true;
  }
  m_map->setLayers(layers);
  if (m_utmMap)
  {
    m_utmMap->setLayers(layers);
  }
  populateBasemapList();
  scheduleProjectSave();
  m_statusLabel->setText(tr("Removed local basemap %1.").arg(Basemap::displayName(id)));
}

void MapPreparationWidget::onBasemapContextMenu(const QPoint &pos)
{
  QListWidgetItem *item = m_basemapList->itemAt(pos);
  if (!item)
  {
    return;
  }
  const QString id = item->data(Qt::UserRole).toString();
  QMenu menu(this);
  QAction *infoAct = menu.addAction(tr("Show basemap info…"));
  QAction *opacityAct = menu.addAction(tr("Set opacity…"));
  QAction *removeAct = nullptr;
  if (Basemap::isFileLayer(id))
  {
    menu.addSeparator();
    removeAct = menu.addAction(tr("Remove file basemap"));
  }
  QAction *chosen = menu.exec(m_basemapList->mapToGlobal(pos));
  if (chosen == infoAct)
  {
    if (Basemap::isFileLayer(id))
    {
      const QString path = item->data(Qt::UserRole + 1).toString().isEmpty()
                             ? Basemap::filePathFromId(id)
                             : item->data(Qt::UserRole + 1).toString();
      const MapPreparationCore::LocalRasterInfo info =
        MapPreparationCore::LocalRaster::probe(path);
      QMessageBox::information(this,
                               Basemap::displayName(id),
                               MapPreparationCore::LocalRaster::infoBlock(info));
    }
    else
    {
      QMessageBox::information(this, Basemap::displayName(id), Basemap::infoBlock(id));
    }
  }
  else if (chosen == removeAct)
  {
    removeBasemapItem(item);
  }
  else if (chosen == opacityAct)
  {
    qreal current = 1.0;
    for (const BasemapLayer &layer : m_map->layers())
    {
      if (layer.id == id)
      {
        current = layer.opacity;
        break;
      }
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Opacity — %1").arg(Basemap::displayName(id)));
    auto *layout = new QVBoxLayout(&dlg);
    layout->addWidget(new QLabel(tr("Opacity (0% = transparent, 100% = opaque)"), &dlg));
    auto *row = new QHBoxLayout();
    auto *slider = new QSlider(Qt::Horizontal, &dlg);
    slider->setRange(0, 100);
    slider->setValue(qRound(current * 100.0));
    auto *spin = new QSpinBox(&dlg);
    spin->setRange(0, 100);
    spin->setSuffix(QStringLiteral("%"));
    spin->setValue(slider->value());
    row->addWidget(slider, 1);
    row->addWidget(spin);
    layout->addLayout(row);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    layout->addWidget(buttons);
    connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
    connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), slider, &QSlider::setValue);
    // Live preview on the map while adjusting.
    connect(slider, &QSlider::valueChanged, this, [this, id](int pct)
    {
      m_map->setLayerOpacity(id, pct / 100.0);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    const int startPct = slider->value();
    if (dlg.exec() == QDialog::Accepted)
    {
      const int pct = slider->value();
      m_map->setLayerOpacity(id, pct / 100.0);
      item->setToolTip(tr("Opacity %1% — right-click for info / opacity").arg(pct));
      m_statusLabel->setText(tr("%1 opacity set to %2%.").arg(Basemap::displayName(id)).arg(pct));
      scheduleProjectSave();
    }
    else
    {
      m_map->setLayerOpacity(id, startPct / 100.0);
    }
  }
}

void MapPreparationWidget::onMapLayersChanged()
{
  if (m_utmMap)
  {
    m_utmMap->setLayers(m_map->layers());
  }
  updateDownloadSourceLabel();
  rebuildZoomCombo();
  rebuildDetailLevelCombo();
  scheduleProjectSave();
}

QString MapPreparationWidget::activeBasemapId() const
{
  return m_map ? m_map->basemapId() : QStringLiteral("osm");
}

void MapPreparationWidget::onSelectionChanged(const QRectF &lonLatRect)
{
  updateCoordinateLabels(lonLatRect);
  updateExportCrsCombo(lonLatRect);
  updateDetailGsdLabel();
  if (m_utmMap)
  {
    if (TileMath::isValidLonLatRect(lonLatRect))
    {
      m_utmMap->setSelectionLonLat(lonLatRect);
    }
    else
    {
      m_utmMap->clearSelection();
    }
  }
  if (!m_filenameTouched)
  {
    refreshExportFilename();
  }
  const bool ok = !lonLatRect.isNull()
          && lonLatRect.right() > lonLatRect.left()
          && lonLatRect.top() > lonLatRect.bottom();
  m_downloadBtn->setEnabled(ok && !m_exporting);
  scheduleProjectSave();
}

void MapPreparationWidget::updateExportCrsCombo(const QRectF &lonLatRect)
{
  m_updatingExportCrs = true;
  const int prev = selectedExportEpsg();
  const bool wantUtm = (prev != 3857 && prev != 0);
  m_exportCrsCombo->clear();
  m_exportCrsCombo->addItem(tr("Web Mercator (EPSG:3857)"), 3857);

  const bool valid = !lonLatRect.isNull()
             && lonLatRect.right() > lonLatRect.left()
             && lonLatRect.top() > lonLatRect.bottom();
  if (valid)
  {
    const GeoCoords::SelectionZones zones = GeoCoords::zonesForRect(lonLatRect);
    if (zones.primaryEpsg > 0)
    {
      m_exportCrsCombo->addItem(
        tr("UTM %1 (EPSG:%2)").arg(zones.primary).arg(zones.primaryEpsg),
        zones.primaryEpsg);
    }
  }

  int idx = 0;
  if (wantUtm)
  {
    const int utmIdx = m_exportCrsCombo->findData(prev);
    if (utmIdx >= 0)
      idx = utmIdx;
    else if (m_exportCrsCombo->count() > 1)
      idx = 1; // zone changed — keep UTM mode on new primary
  }
  m_exportCrsCombo->setCurrentIndex(idx);
  m_updatingExportCrs = false;
}

void MapPreparationWidget::onExportCrsChanged(int index)
{
  if (m_updatingExportCrs || index < 0)
  {
    return;
  }
  if (!m_filenameTouched)
  {
    refreshExportFilename();
  }
  scheduleProjectSave();
  const int epsg = selectedExportEpsg();
  if (epsg == 3857)
  {
    m_statusLabel->setText(tr("Download CRS: Web Mercator EPSG:3857 (default)."));
  }
  else
  {
    m_statusLabel->setText(
      tr("Download CRS: EPSG:%1 — GeoTIFF tags in UTM; mosaic stays Mercator tile-native (no warp).")
        .arg(epsg));
  }
}

void MapPreparationWidget::updateCoordinateLabels(const QRectF &r)
{
  auto fmt = [](double v) { return QString::number(v, 'f', 6); };
  auto fmtM = [](double v)
  {
    if (v >= 1000.0)
      return QStringLiteral("%1 km").arg(QString::number(v / 1000.0, 'f', 2));
    return QStringLiteral("%1 m").arg(QString::number(v, 'f', 1));
  };
  auto fmtArea = [](double m2)
  {
    if (m2 >= 1.0e6)
      return QStringLiteral("%1 km²").arg(QString::number(m2 / 1.0e6, 'f', 3));
    if (m2 >= 1.0e4)
      return QStringLiteral("%1 ha").arg(QString::number(m2 / 1.0e4, 'f', 2));
    return QStringLiteral("%1 m²").arg(QString::number(m2, 'f', 0));
  };

  if (r.isNull() || !(r.right() > r.left() && r.top() > r.bottom()))
  {
    m_westLabel->setText(tr("—"));
    m_eastLabel->setText(tr("—"));
    m_northLabel->setText(tr("—"));
    m_southLabel->setText(tr("—"));
    m_extentLabel->setText(tr("—"));
    m_metersLabel->setText(tr("—"));
    m_utmZoneLabel->setText(tr("—"));
    if (m_kmlEdit)
    {
      m_kmlEdit->setPlainText(QString());
    }
    return;
  }
  const double dLon = r.right() - r.left();
  const double dLat = r.top() - r.bottom();
  m_westLabel->setText(tr("lon %1").arg(fmt(r.left())));
  m_eastLabel->setText(tr("lon %1").arg(fmt(r.right())));
  m_northLabel->setText(tr("lat %1").arg(fmt(r.top())));
  m_southLabel->setText(tr("lat %1").arg(fmt(r.bottom())));
  m_extentLabel->setText(
    tr("lat %1 → %2  (Δlat %3°)\nlon %4 → %5  (Δlon %6°)")
      .arg(fmt(r.top()), fmt(r.bottom()), fmt(dLat))
      .arg(fmt(r.left()), fmt(r.right()), fmt(dLon)));

  const TileMath::ExtentMeters m = TileMath::extentMeters(r);
  m_metersLabel->setText(
    tr("Width %1\nHeight %2\nDiagonal %3\nArea ≈ %4\n(haversine W–E @ mid-lat / N–S @ mid-lon)")
      .arg(fmtM(m.widthM), fmtM(m.heightM), fmtM(m.diagonalM), fmtArea(m.areaM2)));

  const GeoCoords::SelectionZones zones = GeoCoords::zonesForRect(r);
  m_utmZoneLabel->setText(zones.summary);
  if (m_kmlEdit)
  {
    m_kmlEdit->setPlainText(KmlCoords::ringFromLonLatRect(r));
  }
}

void MapPreparationWidget::copyKmlRing()
{
  const QString text = m_kmlEdit ? m_kmlEdit->toPlainText().trimmed() : QString();
  if (text.isEmpty())
  {
    m_statusLabel->setText(tr("No coordinates to copy — draw or apply a selection first."));
    return;
  }
  QApplication::clipboard()->setText(text);
  m_statusLabel->setText(tr("Coordinates (JSON) copied to clipboard."));
}

void MapPreparationWidget::applyKmlRing()
{
  const QString text = m_kmlEdit ? m_kmlEdit->toPlainText() : QString();
  QString err;
  QRectF box;
  if (!KmlCoords::parseRingToBBox(text, &box, &err))
  {
    QMessageBox::warning(this, tr("Coordinates"), err);
    return;
  }
  m_map->setSelectionLonLat(box);
  m_map->fitLonLatRect(box);
  m_statusLabel->setText(tr("Selection applied from coordinates bbox; map view fitted."));
}



void MapPreparationWidget::updateProjectionLabel()
{
  QString text = m_map->projectionStatusText();
  if (m_utmMap)
  {
    text += QStringLiteral("\nTab 2: %1").arg(m_utmMap->statusText());
  }
  m_projectionLabel->setText(text);
}

void MapPreparationWidget::rebuildZoomCombo()
{
  m_updatingZoomCombo = true;
  m_zoomCombo->clear();
  const QString id = activeBasemapId();
  const int zMin = Basemap::minZoom(id);
  const int zMax = Basemap::maxZoom(id);
  for (int z = zMin; z <= zMax; ++z)
  {
    QString tip;
    if (z <= 4)
      tip = tr("world / continent");
    else if (z <= 8)
      tip = tr("country / region");
    else if (z <= 12)
      tip = tr("city / area");
    else if (z <= 16)
      tip = tr("streets / neighborhood");
    else
      tip = tr("building / detail");
    m_zoomCombo->addItem(tr("z%1 — %2").arg(z).arg(tip), z);
  }
  int cur = m_map->zoom();
  cur = qBound(zMin, cur, zMax);
  const int idx = m_zoomCombo->findData(cur);
  if (idx >= 0)
    m_zoomCombo->setCurrentIndex(idx);
  m_updatingZoomCombo = false;
}

void MapPreparationWidget::onZoomComboChanged(int index)
{
  if (m_updatingZoomCombo || index < 0)
    return;
  const int z = m_zoomCombo->itemData(index).toInt();
  m_map->setZoom(z);
  m_statusLabel->setText(tr("Zoom Level (view) set to z%1. Download DetailLevel is separate.")
                 .arg(z));
}

void MapPreparationWidget::rebuildDetailLevelCombo()
{
  m_updatingDetailCombo = true;
  const bool hadItems = m_detailLevelCombo->count() > 0;
  const int prev = hadItems ? selectedDetailZoom() : m_preferredDetailZoom;
  m_detailLevelCombo->clear();
  const QString id = activeBasemapId();
  const int zMin = Basemap::minZoom(id);
  const int zMax = Basemap::maxZoom(id);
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
    m_detailLevelCombo->addItem(tr("z%1 — %2").arg(z).arg(tip), z);
  }
  const int want = qBound(zMin, (prev >= 0 ? prev : m_preferredDetailZoom), zMax);
  m_preferredDetailZoom = want;
  int idx = m_detailLevelCombo->findData(want);
  if (idx < 0)
  {
    idx = 0;
  }
  m_detailLevelCombo->setCurrentIndex(idx);
  m_updatingDetailCombo = false;
  updateDetailGsdLabel();
}

void MapPreparationWidget::updateDetailGsdLabel()
{
  if (!m_detailGsdLabel || !m_map)
  {
    return;
  }

  double lat = m_map->centerLonLat().y();
  QString where = tr("map center");
  if (m_map->hasValidSelection())
  {
    const QRectF r = m_map->selectionLonLat();
    lat = 0.5 * (r.top() + r.bottom());
    where = tr("selection center");
  }

  const int z = selectedDetailZoom();
  const double mpp = TileMath::webMercatorMetersPerPixel(lat, z);
  QString mppText;
  if (mpp >= 100.0)
  {
    mppText = tr("%1 m/px").arg(QString::number(mpp, 'f', 0));
  }
  else if (mpp >= 10.0)
  {
    mppText = tr("%1 m/px").arg(QString::number(mpp, 'f', 1));
  }
  else if (mpp >= 1.0)
  {
    mppText = tr("%1 m/px").arg(QString::number(mpp, 'f', 2));
  }
  else
  {
    mppText = tr("%1 m/px").arg(QString::number(mpp, 'f', 3));
  }

  m_detailGsdLabel->setText(tr("%1 at z%2\n@ %3").arg(mppText).arg(z).arg(where));
}

void MapPreparationWidget::onDetailLevelChanged(int index)
{
  if (m_updatingDetailCombo || index < 0)
  {
    return;
  }
  const int z = m_detailLevelCombo->itemData(index).toInt();
  if (z >= 0)
  {
    m_preferredDetailZoom = z;
  }
  if (!m_filenameTouched)
  {
    refreshExportFilename();
  }
  updateDetailGsdLabel();
  m_statusLabel->setText(
    tr("Detail Level: z%1 — export mosaic at native tile size (no pixel max cap).").arg(z));
  scheduleProjectSave();
}

void MapPreparationWidget::onMapZoomChanged(int zoom)
{
  if (m_updatingZoomCombo)
  {
    return;
  }
  const int idx = m_zoomCombo->findData(zoom);
  if (idx >= 0 && idx != m_zoomCombo->currentIndex())
  {
    m_updatingZoomCombo = true;
    m_zoomCombo->setCurrentIndex(idx);
    m_updatingZoomCombo = false;
  }
  updateDetailGsdLabel();
}

void MapPreparationWidget::onProjectionChanged(int index)
{
  const auto mode = static_cast<MapWidget::ProjectionMode>(m_projectionCombo->itemData(index).toInt());
  m_map->setProjectionMode(mode);
  updateProjectionLabel();
  m_statusLabel->setText(m_map->projectionStatusText());
}

void MapPreparationWidget::onMapProjectionChanged()
{
  updateProjectionLabel();
}

void MapPreparationWidget::onFormatChanged(int)
{
  if (!m_filenameTouched)
  {
    refreshExportFilename();
  }
  scheduleProjectSave();
}

void MapPreparationWidget::onUtmToggled(bool checked)
{
  m_map->setShowUtmZones(checked);
  m_statusLabel->setText(checked ? tr("UTM zone overlay on.") : tr("UTM zone overlay off."));
}

void MapPreparationWidget::onExtentLabelToggled(bool checked)
{
  m_map->setShowExtentLabel(checked);
}

bool MapPreparationWidget::tryParseLatLon(const QString &text, double *latOut, double *lonOut) const
{
  // Accept "lat, lon" with optional spaces; also "lat lon".
  QString t = text.trimmed();
  t.replace(QLatin1Char(';'), QLatin1Char(','));
  static const QRegularExpression re(
    QStringLiteral(R"(^\s*([+-]?\d+(?:\.\d+)?)\s*[, ]\s*([+-]?\d+(?:\.\d+)?)\s*$)"));
  const QRegularExpressionMatch m = re.match(t);
  if (!m.hasMatch())
    return false;
  bool ok1 = false, ok2 = false;
  const double a = m.captured(1).toDouble(&ok1);
  const double b = m.captured(2).toDouble(&ok2);
  if (!ok1 || !ok2)
    return false;
  // Heuristic: first value is lat if |lat|<=90 and |lon|<=180.
  if (std::abs(a) <= 90.0 && std::abs(b) <= 180.0)
  {
    *latOut = a;
    *lonOut = b;
    return true;
  }
  // Swapped order fallback if clearly lon,lat
  if (std::abs(b) <= 90.0 && std::abs(a) <= 180.0)
  {
    *latOut = b;
    *lonOut = a;
    return true;
  }
  return false;
}

void MapPreparationWidget::jumpToLatLon(double lat, double lon)
{
  m_map->goToLonLat(lon, lat, 14);
  m_statusLabel->setText(tr("Centered on lat %1, lon %2")
                 .arg(QString::number(lat, 'f', 6), QString::number(lon, 'f', 6)));
}

void MapPreparationWidget::onSearchGo()
{
  const QString q = m_searchEdit->text().trimmed();
  if (q.isEmpty())
  {
    QMessageBox::information(this, tr("Search"),
                 tr("Enter an address or coordinates as lat, lon."));
    return;
  }

  double lat = 0, lon = 0;
  if (tryParseLatLon(q, &lat, &lon))
  {
    jumpToLatLon(lat, lon);
    return;
  }

  startNominatimSearch(q);
}

void MapPreparationWidget::startNominatimSearch(const QString &query)
{
  // Nominatim usage policy: identify app + max ~1 req/s.
  constexpr qint64 kMinIntervalMs = 1100;
  if (m_lastNominatimAt.isValid() && m_lastNominatimAt.elapsed() < kMinIntervalMs)
  {
    const int waitMs = static_cast<int>(kMinIntervalMs - m_lastNominatimAt.elapsed());
    m_statusLabel->setText(tr("Waiting %1 ms (Nominatim rate limit)…").arg(waitMs));
    QTimer::singleShot(waitMs, this, [this, query]() { startNominatimSearch(query); });
    return;
  }

  if (m_geocodeReply)
  {
    m_geocodeReply->abort();
    m_geocodeReply->deleteLater();
    m_geocodeReply = nullptr;
  }

  QUrl url(QStringLiteral("https://nominatim.openstreetmap.org/search"));
  QUrlQuery uq;
  uq.addQueryItem(QStringLiteral("q"), query);
  uq.addQueryItem(QStringLiteral("format"), QStringLiteral("json"));
  uq.addQueryItem(QStringLiteral("limit"), QStringLiteral("1"));
  url.setQuery(uq);

  QNetworkRequest req(url);
  req.setHeader(QNetworkRequest::UserAgentHeader,
          QStringLiteral("MapPreparationTool/0.4 (local Qt app; contact: local-dev)"));
  req.setRawHeader("Accept", "application/json");

  m_statusLabel->setText(tr("Searching Nominatim for “%1”…").arg(query));
  m_searchBtn->setEnabled(false);
  m_lastNominatimAt.start();
  m_geocodeReply = m_searchNam->get(req);
  connect(m_geocodeReply, &QNetworkReply::finished, this, &MapPreparationWidget::onGeocodeFinished);
}

void MapPreparationWidget::onGeocodeFinished()
{
  QNetworkReply *reply = m_geocodeReply;
  m_geocodeReply = nullptr;
  m_searchBtn->setEnabled(true);
  if (!reply)
  {
    return;
  }
  reply->deleteLater();

  if (reply->error() != QNetworkReply::NoError)
  {
    const QString err = reply->errorString();
    m_statusLabel->setText(tr("Geocode failed: %1").arg(err));
    QMessageBox::warning(this, tr("Search"), tr("Geocoding failed:\n%1").arg(err));
    return;
  }

  const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
  if (!doc.isArray() || doc.array().isEmpty())
  {
    m_statusLabel->setText(tr("No results for that address."));
    QMessageBox::information(this, tr("Search"),
                 tr("Nothing found for:\n%1").arg(m_searchEdit->text().trimmed()));
    return;
  }

  const QJsonObject obj = doc.array().at(0).toObject();
  const double lat = obj.value(QStringLiteral("lat")).toString().toDouble();
  const double lon = obj.value(QStringLiteral("lon")).toString().toDouble();
  const QString display = obj.value(QStringLiteral("display_name")).toString();
  jumpToLatLon(lat, lon);
  if (!display.isEmpty())
    m_statusLabel->setText(tr("Found: %1").arg(display));
}

void MapPreparationWidget::browseFolder()
{
  // Export destination is always the project export/ folder.
  setExportFolderFromProject();
  m_statusLabel->setText(tr("Export folder reset to project export/: %1").arg(m_folderEdit->text()));
}

bool MapPreparationWidget::ensureProject()
{
  ProjectStartupDialog dlg(this);
  if (dlg.exec() != QDialog::Accepted
      || dlg.resultKind() == ProjectStartupDialog::Result::Cancelled
      || dlg.mptPath().isEmpty())
  {
    return false;
  }
  return loadProject(dlg.mptPath());
}

bool MapPreparationWidget::loadProject(const QString &mptPath)
{
  ProjectState state;
  QString err;
  if (!ProjectFile::load(mptPath, &state, &err))
  {
    QMessageBox::critical(this, tr("Open project"), err);
    return false;
  }
  m_mptPath = mptPath;
  m_projectName = state.name;
  RecentProjects::add(m_mptPath);
  applyProjectState(state);
  setExportFolderFromProject();
  updateWindowTitle();
  rebuildRecentMenu();
  m_statusLabel->setText(tr("Project loaded: %1").arg(m_mptPath));
  return true;
}

void MapPreparationWidget::applyProjectState(const ProjectState &state)
{
  m_loadingProject = true;
  m_projectName = state.name;
  m_preferredDetailZoom = state.detailZoom;

  if (m_map)
  {
    m_map->goToLonLat(state.centerLon, state.centerLat, state.zoom);
    if (state.hasSelection && TileMath::isValidLonLatRect(state.selectionLonLat))
    {
      m_map->setSelectionLonLat(state.selectionLonLat);
      if (m_utmMap)
      {
        m_utmMap->setSelectionLonLat(state.selectionLonLat);
      }
      updateCoordinateLabels(state.selectionLonLat);
    }
    else
    {
      m_map->clearSelection();
      if (m_utmMap)
      {
        m_utmMap->clearSelection();
      }
      updateCoordinateLabels(QRectF());
    }

    QVector<BasemapLayer> layers;
    if (!state.layers.isEmpty())
    {
      for (const MapPreparationCore::ProjectBasemapLayer &pl : state.layers)
      {
        if (!Basemap::isSupported(pl.id))
        {
          continue;
        }
        if (Basemap::isFileLayer(pl.id))
        {
          const QString path = !pl.filePath.isEmpty() ? pl.filePath : Basemap::filePathFromId(pl.id);
          if (!QFileInfo::exists(path))
          {
            continue; // skip missing files silently; user can re-import
          }
        }
        BasemapLayer layer;
        layer.id = pl.id;
        layer.visible = pl.visible;
        layer.opacity = pl.opacity;
        layer.filePath = pl.filePath;
        if (Basemap::isFileLayer(layer.id) && layer.filePath.isEmpty())
        {
          layer.filePath = Basemap::filePathFromId(layer.id);
        }
        layers.push_back(layer);
      }
    }
    if (layers.isEmpty())
    {
      // Legacy .mpt without layers[] — keep defaults, check only basemapId.
      layers = m_map->layers();
      for (BasemapLayer &layer : layers)
      {
        layer.visible = (layer.id == state.basemapId);
      }
    }
    bool any = false;
    for (const BasemapLayer &layer : layers)
    {
      any = any || layer.visible;
    }
    if (!any && !layers.isEmpty())
    {
      layers[0].visible = true;
    }
    // Append any known basemaps missing from the saved list (new app versions).
    const QStringList known = Basemap::allIds();
    for (const QString &id : known)
    {
      bool found = false;
      for (const BasemapLayer &layer : layers)
      {
        if (layer.id == id)
        {
          found = true;
          break;
        }
      }
      if (!found)
      {
        layers.push_back({id, false, 1.0});
      }
    }
    m_map->setLayers(layers);
    if (m_utmMap)
    {
      m_utmMap->setLayers(layers);
    }
    populateBasemapList();
  }

  rebuildZoomCombo();
  rebuildDetailLevelCombo();
  const int detailIdx = m_detailLevelCombo->findData(state.detailZoom);
  if (detailIdx >= 0)
  {
    m_detailLevelCombo->setCurrentIndex(detailIdx);
  }

  updateExportCrsCombo(state.hasSelection ? state.selectionLonLat : QRectF());
  const int crsIdx = m_exportCrsCombo->findData(state.exportEpsg);
  if (crsIdx >= 0)
  {
    m_exportCrsCombo->setCurrentIndex(crsIdx);
  }

  const int fmtIdx = m_formatCombo->findData(state.formatId);
  if (fmtIdx >= 0)
  {
    m_formatCombo->setCurrentIndex(fmtIdx);
  }
  // Prefill export Name from project when unset or legacy "export"; keep custom edits.
  {
    const QString projectName = !state.name.isEmpty()
                                  ? state.name
                                  : QFileInfo(m_mptPath).completeBaseName();
    const QString saved = state.exportName.trimmed();
    const QString useName = (saved.isEmpty() || saved == QStringLiteral("export"))
                              ? (projectName.isEmpty() ? QStringLiteral("export") : projectName)
                              : saved;
    if (m_nameEdit)
    {
      m_nameEdit->setText(useName);
    }
  }
  refreshExportFilename();
  updateDetailGsdLabel();
  updateProjectionLabel();
  m_loadingProject = false;
}

ProjectState MapPreparationWidget::captureProjectState() const
{
  ProjectState s;
  s.name = m_projectName.isEmpty() ? QFileInfo(m_mptPath).completeBaseName() : m_projectName;
  if (m_map)
  {
    s.centerLon = m_map->centerLonLat().x();
    s.centerLat = m_map->centerLonLat().y();
    s.zoom = m_map->zoom();
    if (m_map->hasValidSelection())
    {
      s.hasSelection = true;
      s.selectionLonLat = TileMath::normalizeLonLatRect(m_map->selectionLonLat());
    }
    else
    {
      s.hasSelection = false;
      s.selectionLonLat = QRectF();
    }
    for (const BasemapLayer &layer : m_map->layers())
    {
      MapPreparationCore::ProjectBasemapLayer pl;
      pl.id = layer.id;
      pl.visible = layer.visible;
      pl.opacity = layer.opacity;
      pl.filePath = layer.filePath;
      if (pl.filePath.isEmpty() && Basemap::isFileLayer(pl.id))
      {
        pl.filePath = Basemap::filePathFromId(pl.id);
      }
      s.layers.push_back(pl);
    }
  }
  s.detailZoom = selectedDetailZoom();
  s.exportEpsg = selectedExportEpsg();
  s.basemapId = activeBasemapId();
  s.formatId = m_formatCombo ? m_formatCombo->currentData().toString() : QStringLiteral("cog");
  {
    QString exportName = m_nameEdit ? m_nameEdit->text().trimmed() : QString();
    if (exportName.isEmpty())
    {
      exportName = s.name.isEmpty() ? QStringLiteral("export") : s.name;
    }
    s.exportName = exportName;
  }
  return s;
}

void MapPreparationWidget::setExportFolderFromProject()
{
  if (m_mptPath.isEmpty())
  {
    return;
  }
  QString err;
  ProjectFile::ensureExportDir(m_mptPath, &err);
  m_folderEdit->setText(ProjectFile::exportDirFromMpt(m_mptPath));
}

void MapPreparationWidget::scheduleProjectSave()
{
  if (m_loadingProject || m_mptPath.isEmpty())
  {
    return;
  }
  m_saveDebounce.start();
}

void MapPreparationWidget::saveProjectNow()
{
  if (m_mptPath.isEmpty() || m_loadingProject)
  {
    return;
  }
  QString err;
  if (!ProjectFile::save(m_mptPath, captureProjectState(), &err))
  {
    m_statusLabel->setText(tr("Project save failed: %1").arg(err));
    return;
  }
  RecentProjects::add(m_mptPath);
}

void MapPreparationWidget::onNewProjectClicked()
{
  saveProjectNow();
  ProjectStartupDialog dlg(this);
  if (dlg.exec() != QDialog::Accepted
      || dlg.resultKind() == ProjectStartupDialog::Result::Cancelled
      || dlg.mptPath().isEmpty())
  {
    return;
  }
  loadProject(dlg.mptPath());
}

void MapPreparationWidget::onSaveProjectClicked()
{
  if (m_mptPath.isEmpty())
  {
    QMessageBox::warning(this, tr("Save project"), tr("No project is open."));
    return;
  }
  m_saveDebounce.stop();
  QString err;
  if (!ProjectFile::save(m_mptPath, captureProjectState(), &err))
  {
    QMessageBox::critical(this, tr("Save project"), err);
    return;
  }
  RecentProjects::add(m_mptPath);
  rebuildRecentMenu();
  m_statusLabel->setText(tr("Project saved: %1").arg(m_mptPath));
}

void MapPreparationWidget::onOpenProjectClicked()
{
  saveProjectNow();
  const QString startDir = m_mptPath.isEmpty()
                             ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                             : QFileInfo(m_mptPath).absolutePath();
  const QString path = QFileDialog::getOpenFileName(
    this,
    tr("Open project"),
    startDir,
    tr("Map Preparation Project (*.mpt);;All files (*.*)"));
  if (path.isEmpty())
  {
    return;
  }
  loadProject(path);
}

void MapPreparationWidget::onExitClicked()
{
  close();
}

void MapPreparationWidget::rebuildRecentMenu()
{
  if (!m_recentMenu)
  {
    return;
  }
  m_recentMenu->clear();
  RecentProjects::removeMissing();
  const QStringList recent = RecentProjects::load();
  if (recent.isEmpty())
  {
    QAction *empty = m_recentMenu->addAction(tr("(No recent projects)"));
    empty->setEnabled(false);
    return;
  }
  for (const QString &path : recent)
  {
    QAction *act = m_recentMenu->addAction(path);
    connect(act, &QAction::triggered, this, [this, path]()
    {
      saveProjectNow();
      loadProject(path);
    });
  }
}

void MapPreparationWidget::onMapViewChanged()
{
  scheduleProjectSave();
  updateDetailGsdLabel();
}

void MapPreparationWidget::updateWindowTitle()
{
  if (m_mptPath.isEmpty())
  {
    setWindowTitle(tr("Map Preparation Tool"));
    if (m_projectPathLabel)
    {
      m_projectPathLabel->setText(QStringLiteral("—"));
    }
    return;
  }
  setWindowTitle(tr("Map Preparation Tool — %1").arg(m_projectName));
  if (m_projectPathLabel)
  {
    m_projectPathLabel->setText(m_mptPath);
  }
}

bool MapPreparationWidget::eventFilter(QObject *watched, QEvent *event)
{
  if (m_basemapList
      && (watched == m_basemapList || watched == m_basemapList->viewport()))
  {
    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove)
    {
      auto *de = static_cast<QDragEnterEvent *>(event);
      if (de->mimeData() && de->mimeData()->hasUrls())
      {
        bool any = false;
        for (const QUrl &url : de->mimeData()->urls())
        {
          if (url.isLocalFile()
              && MapPreparationCore::LocalRaster::isSupportedFileName(url.toLocalFile()))
          {
            any = true;
            break;
          }
        }
        if (any)
        {
          de->acceptProposedAction();
          return true;
        }
      }
    }
    else if (event->type() == QEvent::Drop)
    {
      auto *de = static_cast<QDropEvent *>(event);
      if (de->mimeData() && de->mimeData()->hasUrls())
      {
        QStringList paths;
        for (const QUrl &url : de->mimeData()->urls())
        {
          if (url.isLocalFile())
          {
            paths << url.toLocalFile();
          }
        }
        if (!paths.isEmpty())
        {
          importBasemapPaths(paths);
          de->acceptProposedAction();
          return true;
        }
      }
    }
  }
  return QMainWindow::eventFilter(watched, event);
}

void MapPreparationWidget::closeEvent(QCloseEvent *event)
{
  saveProjectNow();
  QMainWindow::closeEvent(event);
}

QString MapPreparationWidget::sanitizeName(const QString &raw)
{
  QString s = raw.trimmed();
  static const QRegularExpression bad(QStringLiteral(R"([\\/:*?"<>|\x00-\x1F]+)"));
  s.replace(bad, QStringLiteral("_"));
  s.replace(QLatin1Char(' '), QLatin1Char('_'));
  static const QRegularExpression multiUnderscore(QStringLiteral("_{2,}"));
  s.replace(multiUnderscore, QStringLiteral("_"));
  while (s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char('_')))
    s.remove(0, 1);
  while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char('_')))
    s.chop(1);
  if (s.isEmpty())
    s = QStringLiteral("export");
  if (s.size() > 80)
    s = s.left(80);
  return s;
}

QString MapPreparationWidget::formatTag(GeoTiffExporter::Format format)
{
  return (format == GeoTiffExporter::Format::Cog) ? QStringLiteral("COG")
                          : QStringLiteral("GeoTIFF");
}

QString MapPreparationWidget::makeExportFilename(const QString &rawName,
                     const QDateTime &when,
                     GeoTiffExporter::Format format) const
{
  const QString stamp = when.toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
  const QString name = sanitizeName(rawName);
  const QString basemapId = activeBasemapId();
  const QString mapType = Basemap::mapTypeTag(basemapId);
  const QString src = Basemap::sourceAbbr(basemapId);
  const int epsg = selectedExportEpsg();
  const QString level = QString::number(selectedDetailZoom());

  // YYYY-MM-DD-HH-MM-SS_<NAME>_<MapType>_<SRC_ABBR>_<PROJECTION>_<FORMAT>_<LEVEL>.tif
  // e.g. 2026-11-17-22-30-00_MyArea_osm_OSM_3857_COG_15.tif
  return QStringLiteral("%1_%2_%3_%4_%5_%6_%7.tif")
    .arg(stamp, name, mapType, src)
    .arg(epsg)
    .arg(formatTag(format), level);
}

void MapPreparationWidget::refreshExportFilename()
{
  m_filenameEdit->setText(makeExportFilename(m_nameEdit->text(),
                         QDateTime::currentDateTime(),
                         selectedFormat()));
  m_filenameTouched = false;
}

QString MapPreparationWidget::buildOutputPath() const
{
  QString name = m_filenameEdit->text().trimmed();
  if (name.isEmpty())
    name = makeExportFilename(m_nameEdit->text(), QDateTime::currentDateTime(), selectedFormat());
  if (!name.endsWith(QLatin1String(".tif"), Qt::CaseInsensitive)
    && !name.endsWith(QLatin1String(".tiff"), Qt::CaseInsensitive))
    {
    name += QStringLiteral(".tif");
  }
  return QDir(m_folderEdit->text().trimmed()).filePath(name);
}

int MapPreparationWidget::selectedDetailZoom() const
{
  if (!m_detailLevelCombo || m_detailLevelCombo->count() == 0)
  {
    return m_preferredDetailZoom;
  }
  const int z = m_detailLevelCombo->currentData().toInt();
  return z >= 0 ? z : m_preferredDetailZoom;
}

int MapPreparationWidget::selectedExportEpsg() const
{
  if (!m_exportCrsCombo || m_exportCrsCombo->count() == 0)
    return 3857;
  const int epsg = m_exportCrsCombo->currentData().toInt();
  return epsg > 0 ? epsg : 3857;
}

GeoTiffExporter::Format MapPreparationWidget::selectedFormat() const
{
  if (m_formatCombo->currentData().toString() == QLatin1String("cog"))
    return GeoTiffExporter::Format::Cog;
  return GeoTiffExporter::Format::GeoTiff;
}

void MapPreparationWidget::downloadSelection()
{
  if (m_exporting)
  {
    return;
  }
  if (!m_map || !m_map->hasValidSelection())
  {
    QMessageBox::warning(this, tr("No selection"), tr("Select a rectangle on the map first."));
    return;
  }

  ExportLayersDialog::Params params;
  params.exportFolder = m_folderEdit ? m_folderEdit->text().trimmed() : QString();
  if (params.exportFolder.isEmpty() && !m_mptPath.isEmpty())
  {
    params.exportFolder = MapPreparationCore::ProjectFile::exportDirFromMpt(m_mptPath);
  }
  params.namePrefix = m_nameEdit ? m_nameEdit->text().trimmed() : m_projectName;
  if (params.namePrefix.isEmpty())
  {
    params.namePrefix = m_projectName.isEmpty() ? QStringLiteral("export") : m_projectName;
  }
  params.selectionLonLat = m_map->selectionLonLat();
  params.defaultDetailZoom = selectedDetailZoom();
  params.defaultFormat = selectedFormat();
  params.defaultEpsg = selectedExportEpsg();

  params.epsgOptions.push_back({tr("Web Mercator (EPSG:3857)"), 3857});
  {
    const GeoCoords::SelectionZones zones = GeoCoords::zonesForRect(params.selectionLonLat);
    if (zones.primaryEpsg > 0)
    {
      params.epsgOptions.push_back(
        {tr("UTM %1 (EPSG:%2)").arg(zones.primary).arg(zones.primaryEpsg), zones.primaryEpsg});
    }
  }

  for (const BasemapLayer &layer : m_map->layers())
  {
    if (!layer.visible || !Basemap::isSupported(layer.id))
    {
      continue;
    }
    ExportLayersDialog::LayerRow row;
    row.basemapId = layer.id;
    row.displayName = Basemap::displayName(layer.id);
    row.filePath = layer.filePath.isEmpty() && Basemap::isFileLayer(layer.id)
                     ? Basemap::filePathFromId(layer.id)
                     : layer.filePath;
    params.layers.push_back(row);
  }
  if (params.layers.isEmpty())
  {
    QMessageBox::warning(this,
                         tr("Export layers"),
                         tr("Check at least one basemap layer in the list first."));
    return;
  }

  ExportLayersDialog dlg(params, this);
  dlg.exec();
  // Sync Name prefix back if user changed it in the dialog (optional convenience).
  // Keep main panel Name as source of truth until next open — do not overwrite custom edits here.
  m_statusLabel->setText(tr("Export dialog closed."));
  m_downloadBtn->setEnabled(m_map->hasValidSelection());
}

void MapPreparationWidget::onExportProgress(const QString &message)
{
  m_statusLabel->setText(message);
}

void MapPreparationWidget::onExportFinished(const QString &path)
{
  m_exporting = false;
  m_progress->setVisible(false);
  m_downloadBtn->setEnabled(m_map->hasValidSelection());
  m_statusLabel->setText(tr("Wrote %1").arg(path));
  QMessageBox::information(this, tr("Export complete"), tr("File written to:\n%1").arg(path));
}

void MapPreparationWidget::onExportFailed(const QString &error)
{
  m_exporting = false;
  m_progress->setVisible(false);
  m_downloadBtn->setEnabled(m_map->hasValidSelection());
  m_statusLabel->setText(tr("Export failed: %1").arg(error));
  QMessageBox::critical(this, tr("Export failed"), error);
}
