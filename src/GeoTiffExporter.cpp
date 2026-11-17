#include "GeoTiffExporter.h"
#include "Basemap.h"
#include "GeoCoords.h"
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

TiffEntry makeEntry(quint16 tag, quint16 type, quint32 count, quint32 vor)
{
    return TiffEntry{tag, type, count, vor};
}

void sortEntries(std::vector<TiffEntry> &entries)
{
    std::sort(entries.begin(), entries.end(),
              [](const TiffEntry &a, const TiffEntry &b) { return a.tag < b.tag; });
}

QByteArray buildGeoKeys(int epsg, const QByteArray &geoAscii)
{
    QByteArray geoKeys;
    const quint16 keyCount = 4;
    appendU16(geoKeys, 1);
    appendU16(geoKeys, 1);
    appendU16(geoKeys, 0);
    appendU16(geoKeys, keyCount);
    auto appendKey = [&](quint16 key, quint16 tiffType, quint16 count, quint16 value) {
        appendU16(geoKeys, key);
        appendU16(geoKeys, tiffType);
        appendU16(geoKeys, count);
        appendU16(geoKeys, value);
    };
    if (epsg == 4326) {
        // ModelTypeGeographic
        appendKey(1024, 0, 1, 2);
        appendKey(1025, 0, 1, 1);
        appendKey(2048, 0, 1, 4326);
        appendKey(2049, 34737, static_cast<quint16>(geoAscii.size()), 0);
    } else {
        // ModelTypeProjected — Web Mercator / UTM (mosaic remains tile-native).
        appendKey(1024, 0, 1, 1);
        appendKey(1025, 0, 1, 1);
        appendKey(3072, 0, 1, static_cast<quint16>(epsg));
        appendKey(3073, 34737, static_cast<quint16>(geoAscii.size()), 0);
    }
    return geoKeys;
}

QByteArray geoAsciiForEpsg(int epsg)
{
    if (epsg == 3857)
        return QByteArray("WGS 84 / Pseudo-Mercator|");
    if (epsg == 4326)
        return QByteArray("WGS 84|");
    if (epsg >= 32601 && epsg <= 32660)
        return QByteArray(QStringLiteral("WGS 84 / UTM zone %1N|").arg(epsg - 32600).toUtf8());
    if (epsg >= 32701 && epsg <= 32760)
        return QByteArray(QStringLiteral("WGS 84 / UTM zone %1S|").arg(epsg - 32700).toUtf8());
    return QByteArray(QStringLiteral("EPSG:%1|").arg(epsg).toUtf8());
}

QByteArray extractTileRgb(const QImage &rgb, int tileX, int tileY, int tileSize)
{
    QByteArray tile;
    tile.resize(tileSize * tileSize * 3);
    tile.fill(0);
    for (int row = 0; row < tileSize; ++row) {
        const int srcY = tileY * tileSize + row;
        if (srcY < 0 || srcY >= rgb.height())
            continue;
        const int srcX0 = tileX * tileSize;
        const int copyW = qMin(tileSize, rgb.width() - srcX0);
        if (copyW <= 0)
            continue;
        memcpy(tile.data() + row * tileSize * 3,
               rgb.constScanLine(srcY) + srcX0 * 3,
               static_cast<size_t>(copyW * 3));
    }
    return tile;
}

} // namespace

GeoTiffExporter::GeoTiffExporter(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
}

void GeoTiffExporter::exportRectangle(const QRectF &lonLatRect,
                                      int longestSidePx,
                                      const QString &outputPath,
                                      const QString &basemapId,
                                      Format format,
                                      int detailZoom,
                                      int outputEpsg)
{
    m_rect = TileMath::normalizeLonLatRect(lonLatRect);
    m_longestSide = longestSidePx;
    m_outputPath = outputPath;
    m_basemapId = basemapId;
    m_format = format;
    m_outputEpsg = (outputEpsg > 0) ? outputEpsg : 3857;
    m_tiles.clear();
    m_pending = 0;
    m_failedTiles = 0;
    m_capOnly = false;

    if (!TileMath::isValidLonLatRect(m_rect)) {
        emit failed(tr("Selection is empty."));
        return;
    }
    if (m_outputPath.isEmpty()) {
        emit failed(tr("Output path is empty."));
        return;
    }
    if (!Basemap::isSupported(m_basemapId)) {
        emit failed(tr("Basemap \"%1\" is not supported for download.").arg(m_basemapId));
        return;
    }

    const int zMin = Basemap::minZoom(m_basemapId);
    const int zMax = Basemap::maxZoom(m_basemapId);
    if (detailZoom >= 0) {
        m_zoom = qBound(zMin, detailZoom, zMax);
        m_capOnly = true; // DetailLevel drives source zoom; longestSide is a max-size cap
    } else {
        m_zoom = TileMath::zoomForResolution(m_rect, m_longestSide, zMin, zMax);
    }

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

    emit progress(tr("Downloading %1 %2 tiles at zoom %3 (output EPSG:%4)…")
                      .arg(count)
                      .arg(Basemap::displayName(m_basemapId))
                      .arg(m_zoom)
                      .arg(m_outputEpsg));
    startTileDownloads();
}

bool GeoTiffExporter::computeOutputGeoref(int width, int height,
                                          double *westOut, double *northOut,
                                          double *pixelSizeXOut, double *pixelSizeYOut) const
{
    if (width < 1 || height < 1)
        return false;

    const double westLon = m_rect.left();
    const double eastLon = m_rect.right();
    const double northLat = m_rect.top();
    const double southLat = m_rect.bottom();

    if (m_outputEpsg == 4326) {
        *westOut = westLon;
        *northOut = northLat;
        *pixelSizeXOut = (eastLon - westLon) / width;
        *pixelSizeYOut = (northLat - southLat) / height;
        return *pixelSizeXOut > 0 && *pixelSizeYOut > 0;
    }

    if (m_outputEpsg == 3857) {
        const QPointF nw = GeoCoords::lonLatToWebMercator(westLon, northLat);
        const QPointF se = GeoCoords::lonLatToWebMercator(eastLon, southLat);
        *westOut = nw.x();
        *northOut = nw.y();
        *pixelSizeXOut = (se.x() - nw.x()) / width;
        *pixelSizeYOut = (nw.y() - se.y()) / height;
        return *pixelSizeXOut > 0 && *pixelSizeYOut > 0;
    }

    // UTM 326xx / 327xx — axis-aligned bbox of corners in forced zone (no warp).
    int zone = 0;
    bool northern = true;
    if (m_outputEpsg >= 32601 && m_outputEpsg <= 32660) {
        zone = m_outputEpsg - 32600;
        northern = true;
    } else if (m_outputEpsg >= 32701 && m_outputEpsg <= 32760) {
        zone = m_outputEpsg - 32700;
        northern = false;
    } else {
        return false;
    }

    const QPointF corners[4] = {
        QPointF(westLon, northLat),
        QPointF(eastLon, northLat),
        QPointF(westLon, southLat),
        QPointF(eastLon, southLat),
    };
    double minE = 0, maxE = 0, minN = 0, maxN = 0;
    bool first = true;
    for (const QPointF &c : corners) {
        const GeoCoords::Utm u = GeoCoords::wgs84ToUtmForced(c.x(), c.y(), zone, northern);
        if (!u.valid)
            return false;
        if (first) {
            minE = maxE = u.easting;
            minN = maxN = u.northing;
            first = false;
        } else {
            minE = qMin(minE, u.easting);
            maxE = qMax(maxE, u.easting);
            minN = qMin(minN, u.northing);
            maxN = qMax(maxN, u.northing);
        }
    }
    *westOut = minE;
    *northOut = maxN;
    *pixelSizeXOut = (maxE - minE) / width;
    *pixelSizeYOut = (maxN - minN) / height;
    return *pixelSizeXOut > 0 && *pixelSizeYOut > 0;
}

void GeoTiffExporter::startTileDownloads()
{
    for (int x = m_tileX0; x <= m_tileX1; ++x) {
        for (int y = m_tileY0; y <= m_tileY1; ++y) {
            const QString key = QStringLiteral("%1/%2/%3").arg(m_zoom).arg(x).arg(y);
            const QUrl url(Basemap::tileUrl(m_basemapId, m_zoom, x, y));
            QNetworkRequest req(url);
            req.setHeader(QNetworkRequest::UserAgentHeader, Basemap::userAgent());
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
        emit failed(tr("No tiles downloaded (network or basemap blocked)."));
        return;
    }
    if (m_failedTiles > 0)
        emit progress(tr("%1 tile(s) failed; continuing with available tiles.").arg(m_failedTiles));

    if (!stitchAndWrite())
        return;
}

bool GeoTiffExporter::stitchAndWrite()
{
    emit progress(tr("Stitching and writing %1…")
                      .arg(m_format == Format::Cog ? QStringLiteral("COG") : QStringLiteral("GeoTIFF")));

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

    const int longest = qMax(cropped.width(), cropped.height());
    QImage out = cropped;
    const bool needScale = m_capOnly ? (longest > m_longestSide)
                                     : (longest != m_longestSide && m_longestSide > 0);
    if (needScale) {
        const double scale = static_cast<double>(m_longestSide) / static_cast<double>(longest);
        out = cropped.scaled(qMax(1, qRound(cropped.width() * scale)),
                             qMax(1, qRound(cropped.height() * scale)),
                             Qt::IgnoreAspectRatio,
                             Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_RGB888);
    }

    double west = 0, north = 0, pixelSizeX = 0, pixelSizeY = 0;
    if (!computeOutputGeoref(out.width(), out.height(), &west, &north, &pixelSizeX, &pixelSizeY)) {
        emit failed(tr("Could not compute georeference for EPSG:%1.").arg(m_outputEpsg));
        return false;
    }
    if (m_outputEpsg != 3857 && m_outputEpsg != 4326) {
        emit progress(tr("Tagging EPSG:%1 (axis-aligned UTM bbox; pixels remain Mercator tile-native — no warp).")
                          .arg(m_outputEpsg));
    }

    const bool ok = (m_format == Format::Cog)
                        ? writeCog(out, west, north, pixelSizeX, pixelSizeY, m_outputPath)
                        : writeGeoTiff(out, west, north, pixelSizeX, pixelSizeY, m_outputPath);
    if (!ok) {
        emit failed(tr("Failed to write file to %1").arg(m_outputPath));
        return false;
    }

    emit finished(m_outputPath);
    return true;
}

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

    QByteArray geoAscii = geoAsciiForEpsg(m_outputEpsg);
    QByteArray geoKeys = buildGeoKeys(m_outputEpsg, geoAscii);

    QByteArray bitsPerSample;
    appendU16(bitsPerSample, 8);
    appendU16(bitsPerSample, 8);
    appendU16(bitsPerSample, 8);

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

    std::vector<TiffEntry> entries = {
        makeEntry(256, 4, 1, width),
        makeEntry(257, 4, 1, height),
        makeEntry(258, 3, 3, bitsOffset),
        makeEntry(259, 3, 1, 1),
        makeEntry(262, 3, 1, 2),
        makeEntry(273, 4, 1, stripOffset),
        makeEntry(277, 3, 1, 3),
        makeEntry(278, 4, 1, height),
        makeEntry(279, 4, 1, stripBytes),
        makeEntry(284, 3, 1, 1),
        makeEntry(33550, 12, 3, scaleOffset),
        makeEntry(33922, 12, 6, tieOffset),
        makeEntry(34735, 3, 4 + 4 * 4, geoKeyOffset),
        makeEntry(34737, 2, static_cast<quint32>(geoAscii.size()), geoAsciiOffset),
    };
    sortEntries(entries);

    QByteArray file;
    file.append(char(0x49));
    file.append(char(0x49));
    appendU16(file, 42);
    appendU32(file, 8);
    appendU16(file, numEntries);
    for (const TiffEntry &e : entries) {
        appendU16(file, e.tag);
        appendU16(file, e.type);
        appendU32(file, e.count);
        appendU32(file, e.valueOrOffset);
    }
    appendU32(file, 0);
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

bool GeoTiffExporter::writeCog(const QImage &image,
                               double west, double north,
                               double pixelSizeX, double pixelSizeY,
                               const QString &path)
{
    // Pragmatic COG (no GDAL):
    // - 256×256 uncompressed RGB tiles
    // - full-res IFD first, then overview IFDs (NewSubfileType=reduced-res)
    // - all IFDs + tag arrays before tile payloads (IFDs-before-data layout)
    // Compatible with common COG readers for structure; not LZW/DEFLATE compressed.
    constexpr int kCogTile = 256;

    struct Level {
        QImage image;
        double scaleX = 0;
        double scaleY = 0;
        double tieWest = 0;
        double tieNorth = 0;
        bool isOverview = false;
    };

    std::vector<Level> levels;
    {
        Level full;
        full.image = image.convertToFormat(QImage::Format_RGB888);
        full.scaleX = pixelSizeX;
        full.scaleY = pixelSizeY;
        full.tieWest = west;
        full.tieNorth = north;
        full.isOverview = false;
        levels.push_back(full);

        QImage cur = full.image;
        double sx = pixelSizeX;
        double sy = pixelSizeY;
        while (qMax(cur.width(), cur.height()) > kCogTile && qMin(cur.width(), cur.height()) >= 32) {
            const int nw = qMax(1, (cur.width() + 1) / 2);
            const int nh = qMax(1, (cur.height() + 1) / 2);
            cur = cur.scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                      .convertToFormat(QImage::Format_RGB888);
            sx *= 2.0;
            sy *= 2.0;
            Level ov;
            ov.image = cur;
            ov.scaleX = sx;
            ov.scaleY = sy;
            ov.tieWest = west;
            ov.tieNorth = north;
            ov.isOverview = true;
            levels.push_back(ov);
        }
    }

    struct LevelPlan {
        quint16 numEntries = 0;
        quint32 ifdOffset = 0;
        quint32 nextIfdOffset = 0;
        QByteArray extras; // values referenced by IFD (offsets relative to file via absolute)
        std::vector<TiffEntry> entries;
        std::vector<QByteArray> tiles;
        std::vector<quint32> tileByteCounts;
        int tilesX = 0;
        int tilesY = 0;
        quint32 tileDataStart = 0; // filled later
    };

    // First pass: build tile payloads and IFD entry skeletons with placeholder offsets.
    std::vector<LevelPlan> plans;
    plans.reserve(levels.size());

    QByteArray geoAscii = geoAsciiForEpsg(m_outputEpsg);
    QByteArray geoKeys = buildGeoKeys(m_outputEpsg, geoAscii);
    QByteArray bitsPerSample;
    appendU16(bitsPerSample, 8);
    appendU16(bitsPerSample, 8);
    appendU16(bitsPerSample, 8);

    for (const Level &lvl : levels) {
        LevelPlan plan;
        plan.tilesX = (lvl.image.width() + kCogTile - 1) / kCogTile;
        plan.tilesY = (lvl.image.height() + kCogTile - 1) / kCogTile;
        const int nTiles = plan.tilesX * plan.tilesY;
        plan.tiles.reserve(nTiles);
        plan.tileByteCounts.reserve(nTiles);
        for (int ty = 0; ty < plan.tilesY; ++ty) {
            for (int tx = 0; tx < plan.tilesX; ++tx) {
                QByteArray tile = extractTileRgb(lvl.image, tx, ty, kCogTile);
                plan.tileByteCounts.push_back(static_cast<quint32>(tile.size()));
                plan.tiles.push_back(std::move(tile));
            }
        }

        // Extras layout for this IFD (absolute offsets assigned in pass 2).
        // We store raw arrays here; offsets patched when placing extras.
        plan.extras.clear();

        // Build entry list with counts; valueOrOffset filled in pass 2.
        std::vector<TiffEntry> entries;
        entries.push_back(makeEntry(256, 4, 1, static_cast<quint32>(lvl.image.width())));
        entries.push_back(makeEntry(257, 4, 1, static_cast<quint32>(lvl.image.height())));
        entries.push_back(makeEntry(258, 3, 3, 0)); // BitsPerSample -> extras
        entries.push_back(makeEntry(259, 3, 1, 1)); // Compression none
        entries.push_back(makeEntry(262, 3, 1, 2)); // RGB
        if (lvl.isOverview)
            entries.push_back(makeEntry(254, 4, 1, 1)); // NewSubfileType = reduced-resolution
        entries.push_back(makeEntry(277, 3, 1, 3));
        entries.push_back(makeEntry(284, 3, 1, 1));
        entries.push_back(makeEntry(322, 4, 1, kCogTile)); // TileWidth
        entries.push_back(makeEntry(323, 4, 1, kCogTile)); // TileLength
        entries.push_back(makeEntry(324, 4, static_cast<quint32>(nTiles), 0)); // TileOffsets
        entries.push_back(makeEntry(325, 4, static_cast<quint32>(nTiles), 0)); // TileByteCounts

        if (!lvl.isOverview) {
            entries.push_back(makeEntry(33550, 12, 3, 0));
            entries.push_back(makeEntry(33922, 12, 6, 0));
            entries.push_back(makeEntry(34735, 3, 4 + 4 * 4, 0));
            entries.push_back(makeEntry(34737, 2, static_cast<quint32>(geoAscii.size()), 0));
        } else {
            // Overviews still carry pixel scale/tiepoint so viewers georeference them.
            entries.push_back(makeEntry(33550, 12, 3, 0));
            entries.push_back(makeEntry(33922, 12, 6, 0));
        }

        sortEntries(entries);
        plan.entries = std::move(entries);
        plan.numEntries = static_cast<quint16>(plan.entries.size());
        plans.push_back(std::move(plan));
    }

    // Pass 2: assign IFD offsets and extras offsets (IFDs before tile data).
    quint32 cursor = 8; // after header
    for (LevelPlan &plan : plans) {
        plan.ifdOffset = cursor;
        cursor += 2 + static_cast<quint32>(plan.numEntries) * 12 + 4;
    }

    // Place per-IFD extras immediately after all IFDs.
    for (size_t i = 0; i < plans.size(); ++i) {
        LevelPlan &plan = plans[i];
        const Level &lvl = levels[i];
        const int nTiles = plan.tilesX * plan.tilesY;

        auto setOffset = [&](quint16 tag, quint32 off) {
            for (TiffEntry &e : plan.entries) {
                if (e.tag == tag)
                    e.valueOrOffset = off;
            }
        };

        const quint32 bitsOff = cursor;
        cursor += static_cast<quint32>(bitsPerSample.size());
        setOffset(258, bitsOff);

        const quint32 tileOffArray = cursor;
        cursor += static_cast<quint32>(nTiles * 4);
        setOffset(324, tileOffArray);

        const quint32 tileCountArray = cursor;
        cursor += static_cast<quint32>(nTiles * 4);
        setOffset(325, tileCountArray);

        QByteArray pixelScale;
        appendF64(pixelScale, lvl.scaleX);
        appendF64(pixelScale, lvl.scaleY);
        appendF64(pixelScale, 0.0);
        const quint32 scaleOff = cursor;
        cursor += static_cast<quint32>(pixelScale.size());
        setOffset(33550, scaleOff);

        QByteArray tiepoints;
        appendF64(tiepoints, 0.0);
        appendF64(tiepoints, 0.0);
        appendF64(tiepoints, 0.0);
        appendF64(tiepoints, lvl.tieWest);
        appendF64(tiepoints, lvl.tieNorth);
        appendF64(tiepoints, 0.0);
        const quint32 tieOff = cursor;
        cursor += static_cast<quint32>(tiepoints.size());
        setOffset(33922, tieOff);

        quint32 geoKeyOff = 0;
        quint32 geoAsciiOff = 0;
        if (!lvl.isOverview) {
            geoKeyOff = cursor;
            cursor += static_cast<quint32>(geoKeys.size());
            setOffset(34735, geoKeyOff);
            geoAsciiOff = cursor;
            cursor += static_cast<quint32>(geoAscii.size());
            setOffset(34737, geoAsciiOff);
        }

        // Stash serialized extras for this IFD in order bits, offsets-placeholder, counts, scale, tie, geo*
        // Tile offset values themselves are filled in pass 3 once tileDataStart is known.
        plan.extras.clear();
        plan.extras.append(bitsPerSample);
        // placeholder tile offsets (filled later)
        for (int t = 0; t < nTiles; ++t)
            appendU32(plan.extras, 0);
        for (quint32 bc : plan.tileByteCounts)
            appendU32(plan.extras, bc);
        plan.extras.append(pixelScale);
        plan.extras.append(tiepoints);
        if (!lvl.isOverview) {
            plan.extras.append(geoKeys);
            plan.extras.append(geoAscii);
        }

        // Remember where tile-offset array starts inside plan.extras for patching.
        // bitsPerSample is 6 bytes, then tile offsets begin.
        Q_UNUSED(bitsOff);
        Q_UNUSED(tileOffArray);
        Q_UNUSED(tileCountArray);
        Q_UNUSED(scaleOff);
        Q_UNUSED(tieOff);
        Q_UNUSED(geoKeyOff);
        Q_UNUSED(geoAsciiOff);
    }

    const quint32 tileDataBase = cursor;
    quint32 tileCursor = tileDataBase;
    for (LevelPlan &plan : plans) {
        plan.tileDataStart = tileCursor;
        // Patch tile offsets into extras (after 6-byte bitsPerSample).
        const int nTiles = plan.tilesX * plan.tilesY;
        QByteArray patchedOffsets;
        for (int t = 0; t < nTiles; ++t) {
            appendU32(patchedOffsets, tileCursor);
            tileCursor += plan.tileByteCounts[static_cast<size_t>(t)];
        }
        // Replace placeholder zeros in extras.
        const int offsetsPos = bitsPerSample.size(); // 6
        if (plan.extras.size() >= offsetsPos + nTiles * 4) {
            memcpy(plan.extras.data() + offsetsPos, patchedOffsets.constData(),
                   static_cast<size_t>(patchedOffsets.size()));
        }
    }

    // Wire next-IFD links.
    for (size_t i = 0; i < plans.size(); ++i) {
        plans[i].nextIfdOffset = (i + 1 < plans.size()) ? plans[i + 1].ifdOffset : 0;
    }

    // Serialize file.
    QByteArray file;
    file.append(char(0x49));
    file.append(char(0x49));
    appendU16(file, 42);
    appendU32(file, plans.empty() ? 0 : plans[0].ifdOffset);

    // Ensure file grows to first IFD if header-only gap (IFD0 at 8 normally).
    while (static_cast<quint32>(file.size()) < plans[0].ifdOffset)
        file.append('\0');

    for (size_t i = 0; i < plans.size(); ++i) {
        LevelPlan &plan = plans[i];
        while (static_cast<quint32>(file.size()) < plan.ifdOffset)
            file.append('\0');
        appendU16(file, plan.numEntries);
        for (const TiffEntry &e : plan.entries) {
            appendU16(file, e.tag);
            appendU16(file, e.type);
            appendU32(file, e.count);
            appendU32(file, e.valueOrOffset);
        }
        appendU32(file, plan.nextIfdOffset);
    }

    // Append extras for each IFD in order (must match cursor assignment order).
    for (LevelPlan &plan : plans)
        file.append(plan.extras);

    while (static_cast<quint32>(file.size()) < tileDataBase)
        file.append('\0');

    for (LevelPlan &plan : plans) {
        for (const QByteArray &tile : plan.tiles)
            file.append(tile);
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (f.write(file) != file.size())
        return false;
    f.close();
    return true;
}
