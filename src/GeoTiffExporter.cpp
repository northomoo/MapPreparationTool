#include "GeoTiffExporter.h"
#include "TileMath.h"

#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

GeoTiffExporter::GeoTiffExporter(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
}

void GeoTiffExporter::exportRectangle(const QRectF &lonLatRect,
                                      int longestSidePx,
                                      const QString &outputPath)
{
    m_rect = TileMath::normalizeLonLatRect(lonLatRect);
    m_longestSide = longestSidePx;
    m_outputPath = outputPath;
    m_tiles.clear();
    m_pending = 0;
    m_failedTiles = 0;

    if (!TileMath::isValidLonLatRect(m_rect)) {
        emit failed(tr("Selection is empty."));
        return;
    }
    if (m_outputPath.isEmpty()) {
        emit failed(tr("Output path is empty."));
        return;
    }

    m_zoom = TileMath::zoomForResolution(m_rect, m_longestSide);

    const QPointF tl = TileMath::lonLatToWorld(m_rect.left(), m_rect.top(), m_zoom);
    const QPointF br = TileMath::lonLatToWorld(m_rect.right(), m_rect.bottom(), m_zoom);

    m_tileX0 = static_cast<int>(std::floor(qMin(tl.x(), br.x()) / TileMath::kTileSize));
    m_tileY0 = static_cast<int>(std::floor(qMin(tl.y(), br.y()) / TileMath::kTileSize));
    m_tileX1 = static_cast<int>(std::floor(qMax(tl.x(), br.x()) / TileMath::kTileSize));
    m_tileY1 = static_cast<int>(std::floor(qMax(tl.y(), br.y()) / TileMath::kTileSize));

    const int n = 1 << m_zoom;
    m_tileX0 = qBound(0, m_tileX0, n - 1);
    m_tileX1 = qBound(0, m_tileX1, n - 1);
    m_tileY0 = qBound(0, m_tileY0, n - 1);
    m_tileY1 = qBound(0, m_tileY1, n - 1);

    const int count = (m_tileX1 - m_tileX0 + 1) * (m_tileY1 - m_tileY0 + 1);
    if (count <= 0 || count > 256) {
        emit failed(tr("Selection requires %1 tiles at zoom %2 (limit 256). Zoom out or shrink the rectangle.")
                        .arg(count)
                        .arg(m_zoom));
        return;
    }

    emit progress(tr("Downloading %1 OSM tiles at zoom %2…").arg(count).arg(m_zoom));
    startTileDownloads();
}

void GeoTiffExporter::startTileDownloads()
{
    for (int x = m_tileX0; x <= m_tileX1; ++x) {
        for (int y = m_tileY0; y <= m_tileY1; ++y) {
            const QString key = QStringLiteral("%1/%2/%3").arg(m_zoom).arg(x).arg(y);
            const QUrl url(QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png")
                               .arg(m_zoom)
                               .arg(x)
                               .arg(y));
            QNetworkRequest req(url);
            req.setHeader(QNetworkRequest::UserAgentHeader,
                          QStringLiteral("MapPreparationTool/0.1 (local MVP; Qt; contact: local-dev)"));
            req.setAttribute(QNetworkRequest::User, key);
            ++m_pending;
            QNetworkReply *reply = m_nam->get(req);
            connect(reply, &QNetworkReply::finished, this, [this, reply]() {
                const QString key = reply->request().attribute(QNetworkRequest::User).toString();
                if (reply->error() == QNetworkReply::NoError) {
                    QImage img;
                    if (img.loadFromData(reply->readAll()))
                        m_tiles.insert(key, img.convertToFormat(QImage::Format_RGB888));
                    else
                        ++m_failedTiles;
                } else {
                    ++m_failedTiles;
                }
                reply->deleteLater();
                onTileFinished();
            });
        }
    }
}

void GeoTiffExporter::onTileFinished()
{
    --m_pending;
    if (m_pending > 0)
        return;

    if (m_tiles.isEmpty()) {
        emit failed(tr("No tiles downloaded (network or OSM blocked)."));
        return;
    }
    if (m_failedTiles > 0)
        emit progress(tr("%1 tile(s) failed; continuing with available tiles.").arg(m_failedTiles));

    if (!stitchAndWrite())
        return;
}

bool GeoTiffExporter::stitchAndWrite()
{
    emit progress(tr("Stitching and writing GeoTIFF…"));

    const int mosaicW = (m_tileX1 - m_tileX0 + 1) * TileMath::kTileSize;
    const int mosaicH = (m_tileY1 - m_tileY0 + 1) * TileMath::kTileSize;
    QImage mosaic(mosaicW, mosaicH, QImage::Format_RGB888);
    mosaic.fill(Qt::black);

    for (int x = m_tileX0; x <= m_tileX1; ++x) {
        for (int y = m_tileY0; y <= m_tileY1; ++y) {
            const QString key = QStringLiteral("%1/%2/%3").arg(m_zoom).arg(x).arg(y);
            if (!m_tiles.contains(key))
                continue;
            const int dx = (x - m_tileX0) * TileMath::kTileSize;
            const int dy = (y - m_tileY0) * TileMath::kTileSize;
            const QImage &tile = m_tiles[key];
            for (int row = 0; row < TileMath::kTileSize; ++row) {
                if (row >= tile.height())
                    break;
                memcpy(mosaic.scanLine(dy + row) + dx * 3,
                       tile.constScanLine(row),
                       static_cast<size_t>(qMin(tile.width(), TileMath::kTileSize) * 3));
            }
        }
    }

    // Crop mosaic to the exact lon/lat rectangle in world-pixel space at m_zoom.
    const QPointF tlWorld = TileMath::lonLatToWorld(m_rect.left(), m_rect.top(), m_zoom);
    const QPointF brWorld = TileMath::lonLatToWorld(m_rect.right(), m_rect.bottom(), m_zoom);
    const double mosaicOriginX = m_tileX0 * TileMath::kTileSize;
    const double mosaicOriginY = m_tileY0 * TileMath::kTileSize;

    const int cropX = qBound(0, static_cast<int>(std::floor(qMin(tlWorld.x(), brWorld.x()) - mosaicOriginX)), mosaicW - 1);
    const int cropY = qBound(0, static_cast<int>(std::floor(qMin(tlWorld.y(), brWorld.y()) - mosaicOriginY)), mosaicH - 1);
    const int cropX2 = qBound(cropX + 1, static_cast<int>(std::ceil(qMax(tlWorld.x(), brWorld.x()) - mosaicOriginX)), mosaicW);
    const int cropY2 = qBound(cropY + 1, static_cast<int>(std::ceil(qMax(tlWorld.y(), brWorld.y()) - mosaicOriginY)), mosaicH);
    QImage cropped = mosaic.copy(QRect(QPoint(cropX, cropY), QPoint(cropX2 - 1, cropY2 - 1)));

    if (cropped.isNull() || cropped.width() < 2 || cropped.height() < 2) {
        emit failed(tr("Cropped image is too small."));
        return false;
    }

    // Scale so longest side matches the requested resolution.
    const int longest = qMax(cropped.width(), cropped.height());
    QImage out = cropped;
    if (longest != m_longestSide) {
        const double scale = static_cast<double>(m_longestSide) / static_cast<double>(longest);
        out = cropped.scaled(qMax(1, qRound(cropped.width() * scale)),
                             qMax(1, qRound(cropped.height() * scale)),
                             Qt::IgnoreAspectRatio,
                             Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_RGB888);
    }

    const double west = m_rect.left();
    const double east = m_rect.right();
    const double north = m_rect.top();
    const double south = m_rect.bottom();
    const double pixelSizeX = (east - west) / out.width();
    const double pixelSizeY = (north - south) / out.height(); // positive north-up magnitude

    if (!writeGeoTiff(out, west, north, pixelSizeX, pixelSizeY, m_outputPath)) {
        emit failed(tr("Failed to write GeoTIFF to %1").arg(m_outputPath));
        return false;
    }

    emit finished(m_outputPath);
    return true;
}

namespace {

void appendU16(QByteArray &buf, quint16 v)
{
    quint16 le = qToLittleEndian(v);
    buf.append(reinterpret_cast<const char *>(&le), 2);
}

void appendU32(QByteArray &buf, quint32 v)
{
    quint32 le = qToLittleEndian(v);
    buf.append(reinterpret_cast<const char *>(&le), 4);
}

void appendF64(QByteArray &buf, double v)
{
    // Assume host double is IEEE-754; write little-endian bytes.
    quint64 bits = 0;
    static_assert(sizeof(double) == 8, "double must be 8 bytes");
    memcpy(&bits, &v, 8);
    bits = qToLittleEndian(bits);
    buf.append(reinterpret_cast<const char *>(&bits), 8);
}

struct TiffEntry {
    quint16 tag = 0;
    quint16 type = 0;
    quint32 count = 0;
    quint32 valueOrOffset = 0;
};

} // namespace

bool GeoTiffExporter::writeGeoTiff(const QImage &image,
                                   double west, double north,
                                   double pixelSizeX, double pixelSizeY,
                                   const QString &path)
{
    QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    const quint32 width = static_cast<quint32>(rgb.width());
    const quint32 height = static_cast<quint32>(rgb.height());
    const quint32 stripBytes = width * height * 3;

    QByteArray strip;
    strip.reserve(static_cast<int>(stripBytes));
    for (int y = 0; y < rgb.height(); ++y)
        strip.append(reinterpret_cast<const char *>(rgb.constScanLine(y)), rgb.width() * 3);

    // GeoTIFF extras
    // ModelPixelScaleTag (33550): 3 doubles — scaleX, scaleY, scaleZ
    // ModelTiepointTag (33922): 6 doubles — i,j,k,x,y,z  (pixel 0,0 -> west,north)
    // GeoKeyDirectoryTag (34735): shorts
    // GeoAsciiParamsTag (34737): "WGS 84|"
    QByteArray pixelScale;
    appendF64(pixelScale, pixelSizeX);
    appendF64(pixelScale, pixelSizeY);
    appendF64(pixelScale, 0.0);

    QByteArray tiepoints;
    appendF64(tiepoints, 0.0);
    appendF64(tiepoints, 0.0);
    appendF64(tiepoints, 0.0);
    appendF64(tiepoints, west);
    appendF64(tiepoints, north);
    appendF64(tiepoints, 0.0);

    // GeoKeys: Header (1,1,0,N) + N keys
    // GTModelTypeGeoKey=1024 type=SHORT count=1 value=2 (ModelTypeGeographic)
    // GTRasterTypeGeoKey=1025 type=SHORT count=1 value=1 (RasterPixelIsArea)
    // GeographicTypeGeoKey=2048 type=SHORT count=1 value=4326
    // GeogCitationGeoKey=2049 type=ASCII count=7 offset -> "WGS 84|"
    QByteArray geoAscii = QByteArray("WGS 84|");
    QByteArray geoKeys;
    const quint16 keyCount = 4;
    appendU16(geoKeys, 1); // KeyDirectoryVersion
    appendU16(geoKeys, 1); // KeyRevision
    appendU16(geoKeys, 0); // MinorRevision
    appendU16(geoKeys, keyCount);
    // key, TIFFType, count, value/offset
    auto appendKey = [&](quint16 key, quint16 tiffType, quint16 count, quint16 value) {
        appendU16(geoKeys, key);
        appendU16(geoKeys, tiffType);
        appendU16(geoKeys, count);
        appendU16(geoKeys, value);
    };
    appendKey(1024, 0, 1, 2);      // ModelTypeGeographic
    appendKey(1025, 0, 1, 1);      // RasterPixelIsArea
    appendKey(2048, 0, 1, 4326);   // GCS_WGS_84
    appendKey(2049, 34737, static_cast<quint16>(geoAscii.size()), 0); // citation -> GeoAsciiParams

    // BitsPerSample: 3 x uint16 = 8,8,8
    QByteArray bitsPerSample;
    appendU16(bitsPerSample, 8);
    appendU16(bitsPerSample, 8);
    appendU16(bitsPerSample, 8);

    // Layout:
    // [header 8][IFD][extra values][strip]
    // IFD offset at 4 = 8
    const quint16 numEntries = 14;
    const quint32 ifdSize = 2 + numEntries * 12 + 4;
    const quint32 extrasStart = 8 + ifdSize;

    QByteArray extras;
    const quint32 bitsOffset = extrasStart + static_cast<quint32>(extras.size());
    extras.append(bitsPerSample);
    const quint32 scaleOffset = extrasStart + static_cast<quint32>(extras.size());
    extras.append(pixelScale);
    const quint32 tieOffset = extrasStart + static_cast<quint32>(extras.size());
    extras.append(tiepoints);
    const quint32 geoKeyOffset = extrasStart + static_cast<quint32>(extras.size());
    extras.append(geoKeys);
    const quint32 geoAsciiOffset = extrasStart + static_cast<quint32>(extras.size());
    extras.append(geoAscii);

    const quint32 stripOffset = extrasStart + static_cast<quint32>(extras.size());

    auto makeEntry = [](quint16 tag, quint16 type, quint32 count, quint32 vor) {
        TiffEntry e;
        e.tag = tag;
        e.type = type;
        e.count = count;
        e.valueOrOffset = vor;
        return e;
    };

    // TIFF types: 1=BYTE 2=ASCII 3=SHORT 4=LONG 5=RATIONAL 12=DOUBLE
    std::vector<TiffEntry> entries = {
        makeEntry(256, 4, 1, width),                 // ImageWidth
        makeEntry(257, 4, 1, height),                // ImageLength
        makeEntry(258, 3, 3, bitsOffset),            // BitsPerSample
        makeEntry(259, 3, 1, 1),                     // Compression = none
        makeEntry(262, 3, 1, 2),                     // Photometric = RGB
        makeEntry(273, 4, 1, stripOffset),           // StripOffsets
        makeEntry(277, 3, 1, 3),                     // SamplesPerPixel
        makeEntry(278, 4, 1, height),                // RowsPerStrip
        makeEntry(279, 4, 1, stripBytes),            // StripByteCounts
        makeEntry(284, 3, 1, 1),                     // PlanarConfiguration = chunky
        makeEntry(33550, 12, 3, scaleOffset),         // ModelPixelScaleTag
        makeEntry(33922, 12, 6, tieOffset),          // ModelTiepointTag
        makeEntry(34735, 3, static_cast<quint32>((4 + keyCount * 4)), geoKeyOffset), // GeoKeyDirectory
        makeEntry(34737, 2, static_cast<quint32>(geoAscii.size()), geoAsciiOffset),  // GeoAsciiParams
    };

    // Sort by tag id (TIFF requires ascending order).
    std::sort(entries.begin(), entries.end(), [](const TiffEntry &a, const TiffEntry &b) {
        return a.tag < b.tag;
    });

    QByteArray file;
    file.append(char(0x49)); // II little-endian
    file.append(char(0x49));
    appendU16(file, 42);
    appendU32(file, 8); // offset to first IFD

    appendU16(file, numEntries);
    for (const TiffEntry &e : entries) {
        appendU16(file, e.tag);
        appendU16(file, e.type);
        appendU32(file, e.count);
        appendU32(file, e.valueOrOffset);
    }
    appendU32(file, 0); // next IFD

    file.append(extras);
    file.append(strip);

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (f.write(file) != file.size())
        return false;
    f.close();
    return true;
}
