#include "Basemap.h"
#include "GeoTiffExporter.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QLibrary>
#include <QTimer>
#include <cstdio>

static void preloadOpenSsl()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList search = {
        appDir,
        appDir + QStringLiteral("/../third_party/openssl-1.1/bin"),
        QStringLiteral("C:/Users/Norbert/MapPreparationTool/third_party/openssl-1.1/bin"),
    };
    for (const QString &dir : search) {
        const QString crypto = QDir(dir).filePath(QStringLiteral("libcrypto-1_1-x64.dll"));
        const QString ssl = QDir(dir).filePath(QStringLiteral("libssl-1_1-x64.dll"));
        if (!QFile::exists(crypto) || !QFile::exists(ssl))
            continue;
        QLibrary libCrypto(crypto);
        QLibrary libSsl(ssl);
        if (libCrypto.load() && libSsl.load())
            return;
    }
    QLibrary(QStringLiteral("libcrypto-1_1-x64")).load();
    QLibrary(QStringLiteral("libssl-1_1-x64")).load();
}

static int runSmokeExport(QApplication &app,
                          const QString &fileName,
                          const QString &basemapId,
                          GeoTiffExporter::Format format)
{
    const QString outDir = QDir::temp().filePath(QStringLiteral("MapPreparationToolSmoke"));
    QDir().mkpath(outDir);
    const QString outPath = QDir(outDir).filePath(fileName);
    const QString logPath = QDir(outDir).filePath(QStringLiteral("smoke.log"));
    auto logLine = [logPath](const QString &line) {
        std::fprintf(stderr, "%s\n", qPrintable(line));
        QFile f(logPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            f.write(line.toUtf8());
            f.write("\n");
        }
    };
    logLine(QStringLiteral("smoke start format=%1 basemap=%2 -> %3")
                .arg(format == GeoTiffExporter::Format::Cog ? QStringLiteral("cog") : QStringLiteral("geotiff"),
                     basemapId,
                     outPath));

    auto *exporter = new GeoTiffExporter(&app);
    QObject::connect(exporter, &GeoTiffExporter::progress, &app, [logLine](const QString &m) {
        logLine(QStringLiteral("[progress] %1").arg(m));
    });
    QObject::connect(exporter, &GeoTiffExporter::finished, &app, [&, logLine](const QString &path) {
        logLine(QStringLiteral("[ok] %1").arg(path));
        app.exit(0);
    });
    QObject::connect(exporter, &GeoTiffExporter::failed, &app, [&, logLine](const QString &err) {
        logLine(QStringLiteral("[fail] %1").arg(err));
        app.exit(1);
    });
    QTimer::singleShot(0, exporter, [=]() {
        exporter->exportRectangle(QRectF(QPointF(13.35, 52.54), QPointF(13.42, 52.50)),
                                  1024,
                                  outPath,
                                  basemapId,
                                  format);
    });
    QTimer::singleShot(180000, &app, [&, logLine]() {
        logLine(QStringLiteral("[fail] smoke timed out"));
        app.exit(2);
    });
    return app.exec();
}

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication app(argc, argv);
    preloadOpenSsl();
    QApplication::setApplicationName(QStringLiteral("MapPreparationTool"));
    QApplication::setOrganizationName(QStringLiteral("MapPreparationTool"));
    QApplication::setApplicationVersion(QStringLiteral("0.2.0"));

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--smoke-export"))) {
        QString basemap = QStringLiteral("osm");
        for (const QString &a : args) {
            if (a.startsWith(QStringLiteral("--basemap=")))
                basemap = a.mid(QStringLiteral("--basemap=").size());
        }
        if (!Basemap::isSupported(basemap))
            basemap = QStringLiteral("osm");
        return runSmokeExport(app, QStringLiteral("smoke.tif"), basemap, GeoTiffExporter::Format::GeoTiff);
    }
    if (args.contains(QStringLiteral("--smoke-export-cog"))) {
        QString basemap = QStringLiteral("osm");
        for (const QString &a : args) {
            if (a.startsWith(QStringLiteral("--basemap=")))
                basemap = a.mid(QStringLiteral("--basemap=").size());
        }
        if (!Basemap::isSupported(basemap))
            basemap = QStringLiteral("osm");
        return runSmokeExport(app, QStringLiteral("smoke_cog.tif"), basemap, GeoTiffExporter::Format::Cog);
    }

    MainWindow window;
    window.show();
    return app.exec();
}
