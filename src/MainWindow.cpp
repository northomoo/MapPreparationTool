#include "MainWindow.h"
#include "GeoTiffExporter.h"
#include "MapWidget.h"

#include <QComboBox>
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
#include <QSplitter>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QVBoxLayout>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_exporter(new GeoTiffExporter(this))
{
    setWindowTitle(tr("MapPreparationTool"));
    resize(1280, 800);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    setCentralWidget(splitter);

    m_map = new MapWidget(splitter);
    splitter->addWidget(m_map);

    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);

    auto *settingsBox = new QGroupBox(tr("Export settings"), right);
    auto *form = new QFormLayout(settingsBox);

    m_basemapCombo = new QComboBox(settingsBox);
    m_basemapCombo->addItem(tr("OpenStreetMap"), QStringLiteral("osm"));
    m_basemapCombo->addItem(tr("Google Maps (TODO — needs API key)"), QStringLiteral("google"));
    m_basemapCombo->addItem(tr("Esri World Imagery (TODO)"), QStringLiteral("esri"));
    // Keep non-OSM entries visible but mark them inactive in the map widget.
    form->addRow(tr("Basemap"), m_basemapCombo);

    m_resolutionCombo = new QComboBox(settingsBox);
    // Longest-side pixel targets; export picks OSM zoom then scales to this size.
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

    m_filenameEdit = new QLineEdit(settingsBox);
    m_filenameEdit->setText(QStringLiteral("map_export"));
    form->addRow(tr("Filename"), m_filenameEdit);

    m_formatCombo = new QComboBox(settingsBox);
    m_formatCombo->addItem(tr("GeoTIFF (.tif)"), QStringLiteral("geotiff"));
    m_formatCombo->addItem(tr("CloudOptimized GeoTIFF (TODO)"), QStringLiteral("cog"));
    m_formatCombo->addItem(tr("JPG (TODO)"), QStringLiteral("jpg"));
    if (auto *model = qobject_cast<QStandardItemModel *>(m_formatCombo->model())) {
        if (model->item(1))
            model->item(1)->setEnabled(false);
        if (model->item(2))
            model->item(2)->setEnabled(false);
    }
    form->addRow(tr("Format"), m_formatCombo);

    rightLayout->addWidget(settingsBox);

    auto *coordsBox = new QGroupBox(tr("Selection (WGS84 / EPSG:4326)"), right);
    auto *coordsForm = new QFormLayout(coordsBox);
    m_westLabel = new QLabel(tr("—"), coordsBox);
    m_eastLabel = new QLabel(tr("—"), coordsBox);
    m_northLabel = new QLabel(tr("—"), coordsBox);
    m_southLabel = new QLabel(tr("—"), coordsBox);
    m_extentLabel = new QLabel(tr("—"), coordsBox);
    m_westLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_eastLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_northLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_southLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_extentLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_extentLabel->setWordWrap(true);
    coordsForm->addRow(tr("West"), m_westLabel);
    coordsForm->addRow(tr("East"), m_eastLabel);
    coordsForm->addRow(tr("North"), m_northLabel);
    coordsForm->addRow(tr("South"), m_southLabel);
    coordsForm->addRow(tr("Extent"), m_extentLabel);
    rightLayout->addWidget(coordsBox);

    m_downloadBtn = new QPushButton(tr("Download selected rectangle"), right);
    m_downloadBtn->setEnabled(false);
    rightLayout->addWidget(m_downloadBtn);

    m_progress = new QProgressBar(right);
    m_progress->setRange(0, 0);
    m_progress->setVisible(false);
    rightLayout->addWidget(m_progress);

    m_statusLabel = new QLabel(tr("Draw a rectangle with right-drag (or Shift+left-drag)."), right);
    m_statusLabel->setWordWrap(true);
    rightLayout->addWidget(m_statusLabel);
    rightLayout->addStretch(1);

    splitter->addWidget(right);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({900, 320});

    connect(m_map, &MapWidget::selectionChanged, this, &MainWindow::onSelectionChanged);
    connect(m_basemapCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onBasemapChanged);
    connect(browseBtn, &QPushButton::clicked, this, &MainWindow::browseFolder);
    connect(m_downloadBtn, &QPushButton::clicked, this, &MainWindow::downloadSelection);
    connect(m_exporter, &GeoTiffExporter::progress, this, &MainWindow::onExportProgress);
    connect(m_exporter, &GeoTiffExporter::finished, this, &MainWindow::onExportFinished);
    connect(m_exporter, &GeoTiffExporter::failed, this, &MainWindow::onExportFailed);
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
    if (r.isNull() || !(r.right() > r.left() && r.top() > r.bottom())) {
        m_westLabel->setText(tr("—"));
        m_eastLabel->setText(tr("—"));
        m_northLabel->setText(tr("—"));
        m_southLabel->setText(tr("—"));
        m_extentLabel->setText(tr("—"));
        return;
    }
    const double dLon = r.right() - r.left();
    const double dLat = r.top() - r.bottom();
    m_westLabel->setText(fmt(r.left()));
    m_eastLabel->setText(fmt(r.right()));
    m_northLabel->setText(fmt(r.top()));
    m_southLabel->setText(fmt(r.bottom()));
    m_extentLabel->setText(
        tr("W %1  →  E %2\nN %3  →  S %4\nΔlon %5°  Δlat %6°")
            .arg(fmt(r.left()), fmt(r.right()), fmt(r.top()), fmt(r.bottom()))
            .arg(fmt(dLon), fmt(dLat)));
}

void MainWindow::onBasemapChanged(int index)
{
    const QString id = m_basemapCombo->itemData(index).toString();
    m_map->setBasemapId(id);
    if (id != QLatin1String("osm")) {
        m_statusLabel->setText(tr("MVP supports OpenStreetMap only. Google/other basemaps are deferred (no API key / not wired)."));
    } else {
        m_statusLabel->setText(tr("OpenStreetMap basemap active."));
    }
}

void MainWindow::browseFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Target folder"), m_folderEdit->text());
    if (!dir.isEmpty())
        m_folderEdit->setText(dir);
}

QString MainWindow::buildOutputPath() const
{
    QString name = m_filenameEdit->text().trimmed();
    if (name.isEmpty())
        name = QStringLiteral("map_export");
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

void MainWindow::downloadSelection()
{
    if (m_exporting)
        return;
    if (!m_map->hasValidSelection()) {
        QMessageBox::warning(this, tr("No selection"), tr("Select a rectangle on the map first."));
        return;
    }
    if (m_basemapCombo->currentData().toString() != QLatin1String("osm")) {
        QMessageBox::warning(this, tr("Basemap"), tr("Only OpenStreetMap downloads are implemented in MVP."));
        return;
    }
    if (m_formatCombo->currentData().toString() != QLatin1String("geotiff")) {
        QMessageBox::warning(this, tr("Format"), tr("Only GeoTIFF is implemented in MVP."));
        return;
    }

    const QString folder = m_folderEdit->text().trimmed();
    if (!QDir().mkpath(folder)) {
        QMessageBox::critical(this, tr("Folder"), tr("Could not create folder:\n%1").arg(folder));
        return;
    }

    const QString out = buildOutputPath();
    m_exporting = true;
    m_downloadBtn->setEnabled(false);
    m_progress->setVisible(true);
    m_statusLabel->setText(tr("Starting export…"));
    m_exporter->exportRectangle(m_map->selectionLonLat(), selectedLongestSide(), out);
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
    QMessageBox::information(this, tr("Export complete"), tr("GeoTIFF written to:\n%1").arg(path));
}

void MainWindow::onExportFailed(const QString &error)
{
    m_exporting = false;
    m_progress->setVisible(false);
    m_downloadBtn->setEnabled(m_map->hasValidSelection());
    m_statusLabel->setText(tr("Export failed: %1").arg(error));
    QMessageBox::critical(this, tr("Export failed"), error);
}
