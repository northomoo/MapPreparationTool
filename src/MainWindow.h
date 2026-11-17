#pragma once

#include <QMainWindow>

class MapWidget;
class GeoTiffExporter;
class QComboBox;
class QLineEdit;
class QLabel;
class QPushButton;
class QProgressBar;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void onSelectionChanged(const QRectF &lonLatRect);
    void onBasemapChanged(int index);
    void browseFolder();
    void downloadSelection();
    void onExportProgress(const QString &message);
    void onExportFinished(const QString &path);
    void onExportFailed(const QString &error);

private:
    void updateCoordinateLabels(const QRectF &lonLatRect);
    QString buildOutputPath() const;
    int selectedLongestSide() const;

    MapWidget *m_map = nullptr;
    GeoTiffExporter *m_exporter = nullptr;

    QComboBox *m_basemapCombo = nullptr;
    QComboBox *m_resolutionCombo = nullptr;
    QComboBox *m_formatCombo = nullptr;
    QLineEdit *m_folderEdit = nullptr;
    QLineEdit *m_filenameEdit = nullptr;

    QLabel *m_westLabel = nullptr;
    QLabel *m_eastLabel = nullptr;
    QLabel *m_northLabel = nullptr;
    QLabel *m_southLabel = nullptr;
    QLabel *m_extentLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QProgressBar *m_progress = nullptr;
    QPushButton *m_downloadBtn = nullptr;

    bool m_exporting = false;
};
