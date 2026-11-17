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
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSplitter>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_exporter(new GeoTiffExporter(this))
{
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

    auto *settingsBox = new QGroupBox(tr("Export settings"), right);
    auto *form = new QFormLayout(settingsBox);

    m_basemapCombo = new QComboBox(settingsBox);
    m_basemapCombo->addItem(tr("OpenStreetMap"), QStringLiteral("osm"));
    m_basemapCombo->addItem(tr("Esri World Imagery"), QStringLiteral("esri"));
    m_basemapCombo->addItem(tr("Google Satellite (unofficial)"), QStringLiteral("google_sat"));
    m_basemapCombo->addItem(tr("Google Terrain (unofficial)"), QStringLiteral("google_terrain"));
    form->addRow(tr("Basemap"), m_basemapCombo);

    m_projectionCombo = new QComboBox(settingsBox);
    m_projectionCombo->addItem(tr("Web Mercator (EPSG:3857)"),
                               static_cast<int>(MapWidget::ProjectionMode::WebMercator));
    m_projectionCombo->addItem(tr("UTM focus (grid; tiles stay Mercator)"),
                               static_cast<int>(MapWidget::ProjectionMode::UtmFocus));
    m_projectionCombo->setToolTip(
        tr("Basemap imagery is always Web Mercator. UTM focus highlights the active zone grid."));
    form->addRow(tr("Map projection"), m_projectionCombo);

    m_projectionLabel = new QLabel(settingsBox);
    m_projectionLabel->setWordWrap(true);
    m_projectionLabel->setStyleSheet(QStringLiteral("QLabel { color: #444; font-size: 11px; }"));
    form->addRow(tr("Active CRS"), m_projectionLabel);

    m_utmCheck = new QCheckBox(tr("Show UTM zones"), settingsBox);
    m_utmCheck->setToolTip(tr("Overlay standard 6° UTM zone boundaries and labels (N/S)."));
    form->addRow(QString(), m_utmCheck);

    m_resolutionCombo = new QComboBox(settingsBox);
    m_resolutionCombo->addItem(tr("1024 px (longest side)"), 1024);
    m_resolutionCombo->addItem(tr("2048 px (longest side)"), 2048);
    m_resolutionCombo->addItem(tr("4096 px (longest side)"), 4096);
    m_resolutionCombo->setCurrentIndex(1);
    form->addRow(tr("Resolution"), m_resolutionCombo);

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
    m_filenameEdit->setPlaceholderText(tr("YYYY-MM-DD-HH-MM-SS_<NAME>_GeoTIFF.tif"));
    form->addRow(tr("Filename"), m_filenameEdit);
    refreshExportFilename();

    rightLayout->addWidget(settingsBox);

    auto *basemapBox = new QGroupBox(tr("Basemap info"), right);
    auto *basemapLayout = new QVBoxLayout(basemapBox);
    m_basemapInfoLabel = new QLabel(basemapBox);
    m_basemapInfoLabel->setWordWrap(true);
    m_basemapInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_basemapInfoLabel->setStyleSheet(QStringLiteral("QLabel { color: #333; }"));
    basemapLayout->addWidget(m_basemapInfoLabel);
    rightLayout->addWidget(basemapBox);
    updateBasemapInfo();

    auto *coordsBox = new QGroupBox(tr("Selection (WGS84 — lat, lon)"), right);
    auto *coordsForm = new QFormLayout(coordsBox);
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

    m_downloadBtn = new QPushButton(tr("Download selected rectangle"), right);
    m_downloadBtn->setEnabled(false);
    rightLayout->addWidget(m_downloadBtn);

    m_progress = new QProgressBar(right);
    m_progress->setRange(0, 0);
    m_progress->setVisible(false);
    rightLayout->addWidget(m_progress);

    m_statusLabel = new QLabel(
        tr("RMB/Shift+LMB select (Ctrl=square); drag inside to move; handles resize (Ctrl=square)."),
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
    connect(m_basemapCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onBasemapChanged);
    connect(m_projectionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onProjectionChanged);
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onFormatChanged);
    connect(m_utmCheck, &QCheckBox::toggled, this, &MainWindow::onUtmToggled);
    updateProjectionLabel();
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
    const bool ok = !lonLatRect.isNull()
                    && lonLatRect.right() > lonLatRect.left()
                    && lonLatRect.top() > lonLatRect.bottom();
    m_downloadBtn->setEnabled(ok && !m_exporting);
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

void MainWindow::onBasemapChanged(int index)
{
    const QString id = m_basemapCombo->itemData(index).toString();
    m_map->setBasemapId(id);
    updateBasemapInfo();
    if (!Basemap::isSupported(id)) {
        m_statusLabel->setText(tr("Basemap \"%1\" is not available.").arg(id));
    } else if (Basemap::isUnofficialGoogle(id)) {
        m_statusLabel->setText(
            tr("%1 active — unofficial tile URL (no API key); may break / ToS. Prefer licensed sources.")
                .arg(Basemap::displayName(id)));
    } else {
        m_statusLabel->setText(tr("%1 basemap active.").arg(Basemap::displayName(id)));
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
                                       GeoTiffExporter::Format format)
{
    const QString stamp = when.toString(QStringLiteral("yyyy-MM-dd-HH-mm-ss"));
    const QString name = sanitizeName(rawName);
    return QStringLiteral("%1_%2_%3.tif").arg(stamp, name, formatTag(format));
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
        QMessageBox::warning(this, tr("Basemap"),
                             tr("Only OpenStreetMap and Esri World Imagery downloads are implemented."));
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
                                selectedFormat());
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
