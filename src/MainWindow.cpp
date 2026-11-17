#include "MainWindow.h"
#include "Basemap.h"
#include "GeoCoords.h"
#include "MapWidget.h"
#include "TileMath.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <cmath>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_exporter(new GeoTiffExporter(this))
    , m_searchNam(new QNetworkAccessManager(this))
{
    m_lastNominatimAt.invalidate();
    setWindowTitle(tr("MapPreparationTool"));
    resize(1320, 820);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    setCentralWidget(splitter);

    m_map = new MapWidget(splitter);
    splitter->addWidget(m_map);

    auto *rightScroll = new QScrollArea(splitter);
    rightScroll->setWidgetResizable(true);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *right = new QWidget(rightScroll);
    rightScroll->setWidget(right);
    auto *rightLayout = new QVBoxLayout(right);

    // 1) Basemap info — source, view zoom, projection, attribution
    auto *basemapBox = new QGroupBox(tr("Basemap info"), right);
    auto *basemapForm = new QFormLayout(basemapBox);

    m_basemapCombo = new QComboBox(basemapBox);
    m_basemapCombo->addItem(tr("OpenStreetMap"), QStringLiteral("osm"));
    m_basemapCombo->addItem(tr("Esri World Imagery"), QStringLiteral("esri"));
    m_basemapCombo->addItem(tr("Google Satellite (unofficial)"), QStringLiteral("google_sat"));
    m_basemapCombo->addItem(tr("Google Terrain (unofficial)"), QStringLiteral("google_terrain"));
    basemapForm->addRow(tr("Basemap"), m_basemapCombo);

    m_zoomCombo = new QComboBox(basemapBox);
    m_zoomCombo->setToolTip(tr("Map view zoom only — does not change download detail."));
    basemapForm->addRow(tr("Zoom Level"), m_zoomCombo);

    m_projectionCombo = new QComboBox(basemapBox);
    m_projectionCombo->addItem(tr("Web Mercator (EPSG:3857)"),
                               static_cast<int>(MapWidget::ProjectionMode::WebMercator));
    m_projectionCombo->addItem(tr("UTM focus (grid; tiles stay Mercator)"),
                               static_cast<int>(MapWidget::ProjectionMode::UtmFocus));
    m_projectionCombo->setToolTip(
        tr("Basemap imagery is always Web Mercator. UTM focus highlights the active zone grid."));
    basemapForm->addRow(tr("Map projection"), m_projectionCombo);

    m_projectionLabel = new QLabel(basemapBox);
    m_projectionLabel->setWordWrap(true);
    m_projectionLabel->setStyleSheet(QStringLiteral("QLabel { color: #444; font-size: 11px; }"));
    basemapForm->addRow(tr("Active CRS"), m_projectionLabel);

    m_utmCheck = new QCheckBox(tr("Show UTM zones"), basemapBox);
    m_utmCheck->setToolTip(tr("Overlay standard 6° UTM zone boundaries and labels (N/S)."));
    basemapForm->addRow(QString(), m_utmCheck);

    m_basemapInfoLabel = new QLabel(basemapBox);
    m_basemapInfoLabel->setWordWrap(true);
    m_basemapInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_basemapInfoLabel->setStyleSheet(QStringLiteral("QLabel { color: #333; }"));
    basemapForm->addRow(tr("Source"), m_basemapInfoLabel);
    rightLayout->addWidget(basemapBox);
    updateBasemapInfo();

    // 2) Selection — search + bbox readout
    auto *coordsBox = new QGroupBox(tr("Selection"), right);
    auto *coordsForm = new QFormLayout(coordsBox);

    auto *searchRow = new QWidget(coordsBox);
    auto *searchLayout = new QHBoxLayout(searchRow);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    m_searchEdit = new QLineEdit(searchRow);
    m_searchEdit->setPlaceholderText(tr("Address or lat, lon  (e.g. 53.20, 8.94)"));
    m_searchBtn = new QPushButton(tr("Go"), searchRow);
    m_searchBtn->setFixedWidth(40);
    searchLayout->addWidget(m_searchEdit);
    searchLayout->addWidget(m_searchBtn);
    coordsForm->addRow(tr("Search"), searchRow);

    m_extentLabelCheck = new QCheckBox(tr("Show size label on rectangle (km)"), coordsBox);
    m_extentLabelCheck->setChecked(true);
    m_extentLabelCheck->setToolTip(tr("Draw width × height (rounded km) next to the selection."));
    coordsForm->addRow(QString(), m_extentLabelCheck);

    m_westLabel = new QLabel(tr("—"), coordsBox);
    m_eastLabel = new QLabel(tr("—"), coordsBox);
    m_northLabel = new QLabel(tr("—"), coordsBox);
    m_southLabel = new QLabel(tr("—"), coordsBox);
    m_extentLabel = new QLabel(tr("—"), coordsBox);
    m_metersLabel = new QLabel(tr("—"), coordsBox);
    m_utmZoneLabel = new QLabel(tr("—"), coordsBox);
    for (QLabel *lab : {m_westLabel, m_eastLabel, m_northLabel, m_southLabel,
                        m_extentLabel, m_metersLabel, m_utmZoneLabel}) {
        lab->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lab->setWordWrap(true);
    }
    coordsForm->addRow(tr("North (lat)"), m_northLabel);
    coordsForm->addRow(tr("South (lat)"), m_southLabel);
    coordsForm->addRow(tr("West (lon)"), m_westLabel);
    coordsForm->addRow(tr("East (lon)"), m_eastLabel);
    coordsForm->addRow(tr("Extent"), m_extentLabel);
    coordsForm->addRow(tr("Size (m)"), m_metersLabel);
    coordsForm->addRow(tr("UTM zone"), m_utmZoneLabel);
    rightLayout->addWidget(coordsBox);

    // 3) Export settings — CRS, detail, output path/format
    auto *settingsBox = new QGroupBox(tr("Export settings"), right);
    auto *form = new QFormLayout(settingsBox);

    m_exportCrsCombo = new QComboBox(settingsBox);
    m_exportCrsCombo->setToolTip(
        tr("Download CRS for GeoTIFF tags / geotransform.\n"
           "Default: Web Mercator (EPSG:3857).\n"
           "UTM uses the selection’s primary zone (326xx/327xx).\n"
           "Pixels stay Mercator tile-native; UTM is axis-aligned tagging (no warp)."));
    form->addRow(tr("Download CRS"), m_exportCrsCombo);
    updateExportCrsCombo(QRectF());

    m_detailLevelCombo = new QComboBox(settingsBox);
    m_detailLevelCombo->setToolTip(
        tr("Detail Level: basemap tile zoom used for the export mosaic.\n"
           "Independent of Zoom Level (map view).\n"
           "Auto = pick tile zoom from Max size (legacy)."));
    form->addRow(tr("Detail Level"), m_detailLevelCombo);

    m_resolutionCombo = new QComboBox(settingsBox);
    m_resolutionCombo->addItem(tr("1024 px max longest side"), 1024);
    m_resolutionCombo->addItem(tr("2048 px max longest side"), 2048);
    m_resolutionCombo->addItem(tr("4096 px max longest side"), 4096);
    m_resolutionCombo->setCurrentIndex(1);
    m_resolutionCombo->setToolTip(
        tr("Max size (px): longest-side output cap after stitching.\n"
           "With an explicit DetailLevel, only downscales if mosaic is larger.\n"
           "With Auto DetailLevel, also drives which tile zoom is chosen."));
    form->addRow(tr("Max size (px)"), m_resolutionCombo);

    m_folderEdit = new QLineEdit(settingsBox);
    m_folderEdit->setText(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                          + QStringLiteral("/MapPreparationTool"));
    auto *folderRow = new QWidget(settingsBox);
    auto *folderLayout = new QHBoxLayout(folderRow);
    folderLayout->setContentsMargins(0, 0, 0, 0);
    folderLayout->addWidget(m_folderEdit);
    auto *browseBtn = new QPushButton(tr("…"), folderRow);
    browseBtn->setFixedWidth(32);
    folderLayout->addWidget(browseBtn);
    form->addRow(tr("Target folder"), folderRow);

    m_nameEdit = new QLineEdit(settingsBox);
    m_nameEdit->setPlaceholderText(tr("e.g. Berlin-center"));
    m_nameEdit->setText(QStringLiteral("export"));
    form->addRow(tr("Name"), m_nameEdit);

    m_formatCombo = new QComboBox(settingsBox);
    m_formatCombo->addItem(tr("GeoTIFF (.tif)"), QStringLiteral("geotiff"));
    m_formatCombo->addItem(tr("Cloud Optimized GeoTIFF (COG)"), QStringLiteral("cog"));
    m_formatCombo->addItem(tr("JPG (TODO)"), QStringLiteral("jpg"));
    if (auto *model = qobject_cast<QStandardItemModel *>(m_formatCombo->model())) {
        if (model->item(2))
            model->item(2)->setEnabled(false);
    }
    form->addRow(tr("Format"), m_formatCombo);

    m_filenameEdit = new QLineEdit(settingsBox);
    m_filenameEdit->setPlaceholderText(
        tr("YYYY-MM-DD-HH-MM-SS_<NAME>_<MapType>_<EPSG>_<FORMAT>_<LEVEL>.tif"));
    form->addRow(tr("Filename"), m_filenameEdit);
    refreshExportFilename();
    rightLayout->addWidget(settingsBox);

    m_downloadBtn = new QPushButton(tr("Download selected rectangle"), right);
    m_downloadBtn->setEnabled(false);
    rightLayout->addWidget(m_downloadBtn);

    m_progress = new QProgressBar(right);
    m_progress->setRange(0, 0);
    m_progress->setVisible(false);
    rightLayout->addWidget(m_progress);

    m_statusLabel = new QLabel(
        tr("LMB drag draws rectangle; Space/MMB/RMB pans; handles resize; Ctrl=square."),
        right);
    m_statusLabel->setWordWrap(true);
    rightLayout->addWidget(m_statusLabel);
    rightLayout->addStretch(1);

    splitter->addWidget(rightScroll);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({920, 380});

    connect(m_map, &MapWidget::selectionChanged, this, &MainWindow::onSelectionChanged);
    connect(m_map, &MapWidget::projectionChanged, this, &MainWindow::onMapProjectionChanged);
    connect(m_map, &MapWidget::zoomChanged, this, &MainWindow::onMapZoomChanged);
    connect(m_basemapCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onBasemapChanged);
    connect(m_projectionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onProjectionChanged);
    connect(m_zoomCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onZoomComboChanged);
    connect(m_detailLevelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onDetailLevelChanged);
    connect(m_exportCrsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onExportCrsChanged);
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onFormatChanged);
    connect(m_utmCheck, &QCheckBox::toggled, this, &MainWindow::onUtmToggled);
    connect(m_extentLabelCheck, &QCheckBox::toggled, this, &MainWindow::onExtentLabelToggled);
    connect(m_searchBtn, &QPushButton::clicked, this, &MainWindow::onSearchGo);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, &MainWindow::onSearchGo);
    updateProjectionLabel();
    rebuildZoomCombo();
    rebuildDetailLevelCombo();
    connect(browseBtn, &QPushButton::clicked, this, &MainWindow::browseFolder);
    connect(m_downloadBtn, &QPushButton::clicked, this, &MainWindow::downloadSelection);
    connect(m_exporter, &GeoTiffExporter::progress, this, &MainWindow::onExportProgress);
    connect(m_exporter, &GeoTiffExporter::finished, this, &MainWindow::onExportFinished);
    connect(m_exporter, &GeoTiffExporter::failed, this, &MainWindow::onExportFailed);
    connect(m_nameEdit, &QLineEdit::textChanged, this, [this](const QString &) {
        if (!m_filenameTouched)
            refreshExportFilename();
    });
    connect(m_filenameEdit, &QLineEdit::textEdited, this, [this](const QString &) {
        m_filenameTouched = true;
    });
}

void MainWindow::onSelectionChanged(const QRectF &lonLatRect)
{
    updateCoordinateLabels(lonLatRect);
    updateExportCrsCombo(lonLatRect);
    if (!m_filenameTouched)
        refreshExportFilename();
    const bool ok = !lonLatRect.isNull()
                    && lonLatRect.right() > lonLatRect.left()
                    && lonLatRect.top() > lonLatRect.bottom();
    m_downloadBtn->setEnabled(ok && !m_exporting);
}

void MainWindow::updateExportCrsCombo(const QRectF &lonLatRect)
{
    m_updatingExportCrs = true;
    const int prev = selectedExportEpsg();
    const bool wantUtm = (prev != 3857 && prev != 0);
    m_exportCrsCombo->clear();
    m_exportCrsCombo->addItem(tr("Web Mercator (EPSG:3857)"), 3857);

    const bool valid = !lonLatRect.isNull()
                       && lonLatRect.right() > lonLatRect.left()
                       && lonLatRect.top() > lonLatRect.bottom();
    if (valid) {
        const GeoCoords::SelectionZones zones = GeoCoords::zonesForRect(lonLatRect);
        if (zones.primaryEpsg > 0) {
            m_exportCrsCombo->addItem(
                tr("UTM %1 (EPSG:%2)").arg(zones.primary).arg(zones.primaryEpsg),
                zones.primaryEpsg);
        }
    }

    int idx = 0;
    if (wantUtm) {
        const int utmIdx = m_exportCrsCombo->findData(prev);
        if (utmIdx >= 0)
            idx = utmIdx;
        else if (m_exportCrsCombo->count() > 1)
            idx = 1; // zone changed — keep UTM mode on new primary
    }
    m_exportCrsCombo->setCurrentIndex(idx);
    m_updatingExportCrs = false;
}

void MainWindow::onExportCrsChanged(int index)
{
    if (m_updatingExportCrs || index < 0)
        return;
    if (!m_filenameTouched)
        refreshExportFilename();
    const int epsg = selectedExportEpsg();
    if (epsg == 3857) {
        m_statusLabel->setText(tr("Download CRS: Web Mercator EPSG:3857 (default)."));
    } else {
        m_statusLabel->setText(
            tr("Download CRS: EPSG:%1 — GeoTIFF tags in UTM; mosaic stays Mercator tile-native (no warp).")
                .arg(epsg));
    }
}

void MainWindow::updateCoordinateLabels(const QRectF &r)
{
    auto fmt = [](double v) { return QString::number(v, 'f', 6); };
    auto fmtM = [](double v) {
        if (v >= 1000.0)
            return QStringLiteral("%1 km").arg(QString::number(v / 1000.0, 'f', 2));
        return QStringLiteral("%1 m").arg(QString::number(v, 'f', 1));
    };
    auto fmtArea = [](double m2) {
        if (m2 >= 1.0e6)
            return QStringLiteral("%1 km²").arg(QString::number(m2 / 1.0e6, 'f', 3));
        if (m2 >= 1.0e4)
            return QStringLiteral("%1 ha").arg(QString::number(m2 / 1.0e4, 'f', 2));
        return QStringLiteral("%1 m²").arg(QString::number(m2, 'f', 0));
    };

    if (r.isNull() || !(r.right() > r.left() && r.top() > r.bottom())) {
        m_westLabel->setText(tr("—"));
        m_eastLabel->setText(tr("—"));
        m_northLabel->setText(tr("—"));
        m_southLabel->setText(tr("—"));
        m_extentLabel->setText(tr("—"));
        m_metersLabel->setText(tr("—"));
        m_utmZoneLabel->setText(tr("—"));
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
}

void MainWindow::updateBasemapInfo()
{
    const QString id = m_basemapCombo->currentData().toString();
    m_basemapInfoLabel->setText(Basemap::infoBlock(id));
}

void MainWindow::updateProjectionLabel()
{
    m_projectionLabel->setText(m_map->projectionStatusText());
}

void MainWindow::rebuildZoomCombo()
{
    m_updatingZoomCombo = true;
    m_zoomCombo->clear();
    const QString id = m_basemapCombo->currentData().toString();
    const int zMin = Basemap::minZoom(id);
    const int zMax = Basemap::maxZoom(id);
    for (int z = zMin; z <= zMax; ++z) {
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

void MainWindow::onZoomComboChanged(int index)
{
    if (m_updatingZoomCombo || index < 0)
        return;
    const int z = m_zoomCombo->itemData(index).toInt();
    m_map->setZoom(z);
    m_statusLabel->setText(tr("Zoom Level (view) set to z%1. Download DetailLevel is separate.")
                               .arg(z));
}

void MainWindow::rebuildDetailLevelCombo()
{
    m_updatingDetailCombo = true;
    const bool hadItems = m_detailLevelCombo->count() > 0;
    const int prev = hadItems ? selectedDetailZoom() : m_preferredDetailZoom;
    const bool keepAuto = hadItems && prev < 0;
    m_detailLevelCombo->clear();
    m_detailLevelCombo->addItem(tr("Auto (from Max size)"), -1);
    const QString id = m_basemapCombo->currentData().toString();
    const int zMin = Basemap::minZoom(id);
    const int zMax = Basemap::maxZoom(id);
    for (int z = zMin; z <= zMax; ++z) {
        QString tip;
        if (z <= 4)
            tip = tr("world");
        else if (z <= 8)
            tip = tr("region");
        else if (z <= 12)
            tip = tr("city");
        else if (z <= 16)
            tip = tr("streets");
        else
            tip = tr("detail");
        m_detailLevelCombo->addItem(tr("z%1 — %2").arg(z).arg(tip), z);
    }
    int idx = 0;
    if (keepAuto) {
        idx = 0;
    } else {
        const int want = qBound(zMin, (prev >= 0 ? prev : m_preferredDetailZoom), zMax);
        m_preferredDetailZoom = want;
        idx = m_detailLevelCombo->findData(want);
        if (idx < 0)
            idx = 0;
    }
    m_detailLevelCombo->setCurrentIndex(idx);
    m_updatingDetailCombo = false;
}

void MainWindow::onDetailLevelChanged(int index)
{
    if (m_updatingDetailCombo || index < 0)
        return;
    const int z = m_detailLevelCombo->itemData(index).toInt();
    if (z >= 0)
        m_preferredDetailZoom = z;
    if (!m_filenameTouched)
        refreshExportFilename();
    if (z < 0) {
        m_statusLabel->setText(tr("Detail Level: Auto — tile zoom from Max size (px)."));
    } else {
        m_statusLabel->setText(tr("Detail Level: z%1 (export mosaic). Max size remains a pixel cap.")
                                   .arg(z));
    }
}

void MainWindow::onMapZoomChanged(int zoom)
{
    if (m_updatingZoomCombo)
        return;
    const int idx = m_zoomCombo->findData(zoom);
    if (idx >= 0 && idx != m_zoomCombo->currentIndex()) {
        m_updatingZoomCombo = true;
        m_zoomCombo->setCurrentIndex(idx);
        m_updatingZoomCombo = false;
    }
}

void MainWindow::onBasemapChanged(int index)
{
    const QString id = m_basemapCombo->itemData(index).toString();
    m_map->setBasemapId(id);
    updateBasemapInfo();
    rebuildZoomCombo();
    rebuildDetailLevelCombo();
    if (!m_filenameTouched)
        refreshExportFilename();
    if (!Basemap::isSupported(id)) {
        m_statusLabel->setText(tr("Basemap \"%1\" is not available.").arg(id));
    } else if (Basemap::isUnofficialGoogle(id)) {
        m_statusLabel->setText(
            tr("%1 active — unofficial tile URL (no API key); may break / ToS. Prefer licensed sources. Zooms %2.")
                .arg(Basemap::displayName(id), Basemap::zoomRangeLabel(id)));
    } else {
        m_statusLabel->setText(tr("%1 basemap active. Zooms %2.")
                                   .arg(Basemap::displayName(id), Basemap::zoomRangeLabel(id)));
    }
}

void MainWindow::onProjectionChanged(int index)
{
    const auto mode = static_cast<MapWidget::ProjectionMode>(m_projectionCombo->itemData(index).toInt());
    m_map->setProjectionMode(mode);
    updateProjectionLabel();
    m_statusLabel->setText(m_map->projectionStatusText());
}

void MainWindow::onMapProjectionChanged()
{
    updateProjectionLabel();
}

void MainWindow::onFormatChanged(int)
{
    if (!m_filenameTouched)
        refreshExportFilename();
}

void MainWindow::onUtmToggled(bool checked)
{
    m_map->setShowUtmZones(checked);
    m_statusLabel->setText(checked ? tr("UTM zone overlay on.") : tr("UTM zone overlay off."));
}

void MainWindow::onExtentLabelToggled(bool checked)
{
    m_map->setShowExtentLabel(checked);
}

bool MainWindow::tryParseLatLon(const QString &text, double *latOut, double *lonOut) const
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
    if (std::abs(a) <= 90.0 && std::abs(b) <= 180.0) {
        *latOut = a;
        *lonOut = b;
        return true;
    }
    // Swapped order fallback if clearly lon,lat
    if (std::abs(b) <= 90.0 && std::abs(a) <= 180.0) {
        *latOut = b;
        *lonOut = a;
        return true;
    }
    return false;
}

void MainWindow::jumpToLatLon(double lat, double lon)
{
    m_map->goToLonLat(lon, lat, 14);
    m_statusLabel->setText(tr("Centered on lat %1, lon %2")
                               .arg(QString::number(lat, 'f', 6), QString::number(lon, 'f', 6)));
}

void MainWindow::onSearchGo()
{
    const QString q = m_searchEdit->text().trimmed();
    if (q.isEmpty()) {
        QMessageBox::information(this, tr("Search"),
                                 tr("Enter an address or coordinates as lat, lon."));
        return;
    }

    double lat = 0, lon = 0;
    if (tryParseLatLon(q, &lat, &lon)) {
        jumpToLatLon(lat, lon);
        return;
    }

    startNominatimSearch(q);
}

void MainWindow::startNominatimSearch(const QString &query)
{
    // Nominatim usage policy: identify app + max ~1 req/s.
    constexpr qint64 kMinIntervalMs = 1100;
    if (m_lastNominatimAt.isValid() && m_lastNominatimAt.elapsed() < kMinIntervalMs) {
        const int waitMs = static_cast<int>(kMinIntervalMs - m_lastNominatimAt.elapsed());
        m_statusLabel->setText(tr("Waiting %1 ms (Nominatim rate limit)…").arg(waitMs));
        QTimer::singleShot(waitMs, this, [this, query]() { startNominatimSearch(query); });
        return;
    }

    if (m_geocodeReply) {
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
    connect(m_geocodeReply, &QNetworkReply::finished, this, &MainWindow::onGeocodeFinished);
}

void MainWindow::onGeocodeFinished()
{
    QNetworkReply *reply = m_geocodeReply;
    m_geocodeReply = nullptr;
    m_searchBtn->setEnabled(true);
    if (!reply) {
        return;
    }
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        const QString err = reply->errorString();
        m_statusLabel->setText(tr("Geocode failed: %1").arg(err));
        QMessageBox::warning(this, tr("Search"), tr("Geocoding failed:\n%1").arg(err));
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
    if (!doc.isArray() || doc.array().isEmpty()) {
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

void MainWindow::browseFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Target folder"), m_folderEdit->text());
    if (!dir.isEmpty())
        m_folderEdit->setText(dir);
}

QString MainWindow::sanitizeName(const QString &raw)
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

QString MainWindow::formatTag(GeoTiffExporter::Format format)
{
    return (format == GeoTiffExporter::Format::Cog) ? QStringLiteral("COG")
                                                    : QStringLiteral("GeoTIFF");
}

QString MainWindow::makeExportFilename(const QString &rawName,
                                       const QDateTime &when,
                                       GeoTiffExporter::Format format) const
{
    const QString stamp = when.toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
    const QString name = sanitizeName(rawName);
    const QString mapType = Basemap::mapTypeTag(m_basemapCombo->currentData().toString());
    const int epsg = selectedExportEpsg();

    // LEVEL = Detail Level zoom; Auto → resolved numeric zoom when selection known, else "auto".
    QString level;
    const int detail = selectedDetailZoom();
    if (detail >= 0) {
        level = QString::number(detail);
    } else if (m_map && m_map->hasValidSelection()) {
        const QString basemapId = m_basemapCombo->currentData().toString();
        const int z = TileMath::zoomForResolution(m_map->selectionLonLat(),
                                                  selectedLongestSide(),
                                                  Basemap::minZoom(basemapId),
                                                  Basemap::maxZoom(basemapId));
        level = QString::number(z);
    } else {
        level = QStringLiteral("auto");
    }

    // YYYY-MM-DD-HH-MM-SS_<NAME>_<MapType>_<PROJECTION>_<FORMAT>_<LEVEL>.tif
    // e.g. 2026-11-17-22-30-00_MyArea_osm_3857_COG_15.tif
    return QStringLiteral("%1_%2_%3_%4_%5_%6.tif")
        .arg(stamp, name, mapType)
        .arg(epsg)
        .arg(formatTag(format), level);
}

void MainWindow::refreshExportFilename()
{
    m_filenameEdit->setText(makeExportFilename(m_nameEdit->text(),
                                               QDateTime::currentDateTime(),
                                               selectedFormat()));
    m_filenameTouched = false;
}

QString MainWindow::buildOutputPath() const
{
    QString name = m_filenameEdit->text().trimmed();
    if (name.isEmpty())
        name = makeExportFilename(m_nameEdit->text(), QDateTime::currentDateTime(), selectedFormat());
    if (!name.endsWith(QLatin1String(".tif"), Qt::CaseInsensitive)
        && !name.endsWith(QLatin1String(".tiff"), Qt::CaseInsensitive)) {
        name += QStringLiteral(".tif");
    }
    return QDir(m_folderEdit->text().trimmed()).filePath(name);
}

int MainWindow::selectedLongestSide() const
{
    return m_resolutionCombo->currentData().toInt();
}

int MainWindow::selectedDetailZoom() const
{
    if (!m_detailLevelCombo || m_detailLevelCombo->count() == 0)
        return -1;
    return m_detailLevelCombo->currentData().toInt();
}

int MainWindow::selectedExportEpsg() const
{
    if (!m_exportCrsCombo || m_exportCrsCombo->count() == 0)
        return 3857;
    const int epsg = m_exportCrsCombo->currentData().toInt();
    return epsg > 0 ? epsg : 3857;
}

GeoTiffExporter::Format MainWindow::selectedFormat() const
{
    if (m_formatCombo->currentData().toString() == QLatin1String("cog"))
        return GeoTiffExporter::Format::Cog;
    return GeoTiffExporter::Format::GeoTiff;
}

void MainWindow::downloadSelection()
{
    if (m_exporting)
        return;
    if (!m_map->hasValidSelection()) {
        QMessageBox::warning(this, tr("No selection"), tr("Select a rectangle on the map first."));
        return;
    }
    const QString basemap = m_basemapCombo->currentData().toString();
    if (!Basemap::isSupported(basemap)) {
        QMessageBox::warning(this, tr("Basemap"), tr("Selected basemap is not available for download."));
        return;
    }
    const QString fmt = m_formatCombo->currentData().toString();
    if (fmt != QLatin1String("geotiff") && fmt != QLatin1String("cog")) {
        QMessageBox::warning(this, tr("Format"), tr("Only GeoTIFF and COG are implemented."));
        return;
    }

    const QString folder = m_folderEdit->text().trimmed();
    if (!QDir().mkpath(folder)) {
        QMessageBox::critical(this, tr("Folder"), tr("Could not create folder:\n%1").arg(folder));
        return;
    }

    if (m_filenameEdit->text().trimmed().isEmpty() || !m_filenameTouched)
        refreshExportFilename();

    const QString out = buildOutputPath();
    m_exporting = true;
    m_downloadBtn->setEnabled(false);
    m_progress->setVisible(true);
    m_statusLabel->setText(tr("Starting export…"));
    m_exporter->exportRectangle(m_map->selectionLonLat(),
                                selectedLongestSide(),
                                out,
                                basemap,
                                selectedFormat(),
                                selectedDetailZoom(),
                                selectedExportEpsg());
}

void MainWindow::onExportProgress(const QString &message)
{
    m_statusLabel->setText(message);
}

void MainWindow::onExportFinished(const QString &path)
{
    m_exporting = false;
    m_progress->setVisible(false);
    m_downloadBtn->setEnabled(m_map->hasValidSelection());
    m_statusLabel->setText(tr("Wrote %1").arg(path));
    QMessageBox::information(this, tr("Export complete"), tr("File written to:\n%1").arg(path));
}

void MainWindow::onExportFailed(const QString &error)
{
    m_exporting = false;
    m_progress->setVisible(false);
    m_downloadBtn->setEnabled(m_map->hasValidSelection());
    m_statusLabel->setText(tr("Export failed: %1").arg(error));
    QMessageBox::critical(this, tr("Export failed"), error);
}
