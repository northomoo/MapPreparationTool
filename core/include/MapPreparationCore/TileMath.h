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
namespace TileMath
{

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

// Approximate Web Mercator ground sample distance (m/px) at latitude for slippy zoom.
inline double webMercatorMetersPerPixel(double latDeg, int zoom)
{
  zoom = qBound(0, zoom, 30);
  const double cosLat = std::max(0.05, std::cos(qDegreesToRadians(clampLat(latDeg))));
  return cosLat * 156543.03392804097 / static_cast<double>(1 << zoom);
}

// Choose slippy-map zoom so that the longer bbox edge maps to ~targetLongestPx pixels.
inline int zoomForResolution(const QRectF &lonLatRect,
               int targetLongestPx,
               int zMin = 0,
               int zMax = 19)
{
  const QRectF r = normalizeLonLatRect(lonLatRect);
  if (!isValidLonLatRect(r) || targetLongestPx <= 0)
    return qBound(zMin, 2, zMax);

  int best = qBound(zMin, 2, zMax);
  for (int z = zMin; z <= zMax; ++z)
  {
    const QPointF tl = lonLatToWorld(r.left(), r.top(), z);
    const QPointF br = lonLatToWorld(r.right(), r.bottom(), z);
    const double w = std::abs(br.x() - tl.x());
    const double h = std::abs(br.y() - tl.y());
    const double longest = qMax(w, h);
    if (longest >= targetLongestPx)
    {
      best = z;
      break;
    }
    best = z;
  }
  return best;
}

// WGS84 mean Earth radius for haversine (meters).
inline constexpr double kEarthRadiusM = 6371008.8;

inline double haversineMeters(double lon1Deg, double lat1Deg, double lon2Deg, double lat2Deg)
{
  const double lat1 = qDegreesToRadians(lat1Deg);
  const double lat2 = qDegreesToRadians(lat2Deg);
  const double dLat = lat2 - lat1;
  const double dLon = qDegreesToRadians(lon2Deg - lon1Deg);
  const double a = std::sin(dLat / 2.0) * std::sin(dLat / 2.0)
           + std::cos(lat1) * std::cos(lat2) * std::sin(dLon / 2.0) * std::sin(dLon / 2.0);
  const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(1.0 - a));
  return kEarthRadiusM * c;
}

struct ExtentMeters
{
  double widthM = 0;     // east–west at mid-latitude
  double heightM = 0;    // north–south at mid-longitude
  double diagonalM = 0;  // NW–SE corner
  double areaM2 = 0;     // width*height planar approx
};

inline ExtentMeters extentMeters(const QRectF &lonLatRect)
{
  ExtentMeters out;
  const QRectF r = normalizeLonLatRect(lonLatRect);
  if (!isValidLonLatRect(r))
    return out;
  const double midLat = 0.5 * (r.top() + r.bottom());
  const double midLon = 0.5 * (r.left() + r.right());
  out.widthM = haversineMeters(r.left(), midLat, r.right(), midLat);
  out.heightM = haversineMeters(midLon, r.top(), midLon, r.bottom());
  out.diagonalM = haversineMeters(r.left(), r.top(), r.right(), r.bottom());
  out.areaM2 = out.widthM * out.heightM;
  return out;
}

} // namespace TileMath
