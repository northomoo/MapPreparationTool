#pragma once

#include <QtGlobal>
#include <QtMath>
#include <QPointF>
#include <QRectF>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Web Mercator / OSM slippy-map helpers (EPSG:3857 display, WGS84 lon/lat I/O).
namespace TileMath {

inline constexpr int kTileSize = 256;

inline double lonToWorldX(double lonDeg, int zoom)
{
    const double n = static_cast<double>(1 << zoom);
    return (lonDeg + 180.0) / 360.0 * n * kTileSize;
}

inline double latToWorldY(double latDeg, int zoom)
{
    const double latRad = qDegreesToRadians(latDeg);
    const double n = static_cast<double>(1 << zoom);
    const double mercY = std::log(std::tan(M_PI / 4.0 + latRad / 2.0));
    return (1.0 - mercY / M_PI) / 2.0 * n * kTileSize;
}

inline double worldXToLon(double x, int zoom)
{
    const double n = static_cast<double>(1 << zoom);
    return x / (n * kTileSize) * 360.0 - 180.0;
}

inline double worldYToLat(double y, int zoom)
{
    const double n = static_cast<double>(1 << zoom);
    const double mercY = M_PI * (1.0 - 2.0 * y / (n * kTileSize));
    return qRadiansToDegrees(std::atan(std::sinh(mercY)));
}

inline QPointF lonLatToWorld(double lonDeg, double latDeg, int zoom)
{
    return QPointF(lonToWorldX(lonDeg, zoom), latToWorldY(latDeg, zoom));
}

inline QPointF worldToLonLat(const QPointF &world, int zoom)
{
    return QPointF(worldXToLon(world.x(), zoom), worldYToLat(world.y(), zoom));
}

// Clamp latitude to Web Mercator usable range.
inline double clampLat(double latDeg)
{
    return qBound(-85.05112878, latDeg, 85.05112878);
}

// Geographic rectangle convention (NOT Qt-normalized):
// left=west, right=east, top=north, bottom=south (top >= bottom in latitude).
inline QRectF normalizeLonLatRect(QRectF r)
{
    const double west = qMin(r.left(), r.right());
    const double east = qMax(r.left(), r.right());
    const double north = clampLat(qMax(r.top(), r.bottom()));
    const double south = clampLat(qMin(r.top(), r.bottom()));
    return QRectF(QPointF(west, north), QPointF(east, south));
}

inline bool isValidLonLatRect(const QRectF &r)
{
    return r.right() > r.left() && r.top() > r.bottom();
}

// Choose OSM zoom so that the longer bbox edge maps to ~targetLongestPx pixels.
inline int zoomForResolution(const QRectF &lonLatRect, int targetLongestPx)
{
    const QRectF r = normalizeLonLatRect(lonLatRect);
    if (!isValidLonLatRect(r) || targetLongestPx <= 0)
        return 2;

    int best = 2;
    for (int z = 2; z <= 19; ++z) {
        const QPointF tl = lonLatToWorld(r.left(), r.top(), z);
        const QPointF br = lonLatToWorld(r.right(), r.bottom(), z);
        const double w = std::abs(br.x() - tl.x());
        const double h = std::abs(br.y() - tl.y());
        const double longest = qMax(w, h);
        if (longest >= targetLongestPx) {
            best = z;
            break;
        }
        best = z;
    }
    return best;
}

} // namespace TileMath
