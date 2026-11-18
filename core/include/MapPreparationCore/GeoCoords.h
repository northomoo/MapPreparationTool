#pragma once

#include <QtGlobal>
#include <QtMath>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Lightweight WGS84 ↔ UTM / MGRS helpers (standard zones; no Norway/Svalbard exceptions).
namespace GeoCoords
{

struct Utm
{
  int zone = 0;          // 1–60
  bool northern = true;  // false = southern hemisphere
  double easting = 0;    // meters
  double northing = 0;   // meters
  bool valid = false;
};

inline int zoneFromLon(double lonDeg)
{
  double lon = lonDeg;
  while (lon < -180.0)
    lon += 360.0;
  while (lon >= 180.0)
    lon -= 360.0;
  int z = static_cast<int>(std::floor((lon + 180.0) / 6.0)) + 1;
  return qBound(1, z, 60);
}

inline QString zoneLabel(int zone, bool northern)
{
  return QStringLiteral("%1%2").arg(zone).arg(northern ? QLatin1Char('N') : QLatin1Char('S'));
}

// EPSG projected CRS: 326xx (N) / 327xx (S).
inline int utmEpsg(int zone, bool northern)
{
  zone = qBound(1, zone, 60);
  return (northern ? 32600 : 32700) + zone;
}

// WGS84 lon/lat → Web Mercator meters (EPSG:3857).
inline QPointF lonLatToWebMercator(double lonDeg, double latDeg)
{
  constexpr double R = 6378137.0;
  const double lat = qBound(-85.05112878, latDeg, 85.05112878);
  const double x = R * qDegreesToRadians(lonDeg);
  const double y = R * std::log(std::tan(M_PI / 4.0 + qDegreesToRadians(lat) / 2.0));
  return QPointF(x, y);
}

inline QPointF webMercatorToLonLat(double x, double y)
{
  constexpr double R = 6378137.0;
  const double lon = qRadiansToDegrees(x / R);
  const double lat = qRadiansToDegrees(2.0 * std::atan(std::exp(y / R)) - M_PI / 2.0);
  return QPointF(lon, lat);
}

inline bool parseUtmEpsg(int epsg, int *zoneOut, bool *northernOut)
{
  if (epsg >= 32601 && epsg <= 32660)
  {
    if (zoneOut)
    {
      *zoneOut = epsg - 32600;
    }
    if (northernOut)
    {
      *northernOut = true;
    }
    return true;
  }
  if (epsg >= 32701 && epsg <= 32760)
  {
    if (zoneOut)
    {
      *zoneOut = epsg - 32700;
    }
    if (northernOut)
    {
      *northernOut = false;
    }
    return true;
  }
  return false;
}

// UTM → WGS84 (Snyder / USGS Bulletin 1532 inverse).
inline QPointF utmToLonLat(double easting, double northing, int zone, bool northern)
{
  zone = qBound(1, zone, 60);
  constexpr double a = 6378137.0;
  constexpr double f = 1.0 / 298.257223563;
  constexpr double k0 = 0.9996;
  const double e2 = f * (2.0 - f);
  const double e1 = (1.0 - std::sqrt(1.0 - e2)) / (1.0 + std::sqrt(1.0 - e2));
  const double ep2 = e2 / (1.0 - e2);

  double x = easting - 500000.0;
  double y = northing;
  if (!northern)
  {
    y -= 10000000.0;
  }

  const double e4 = e2 * e2;
  const double e6 = e4 * e2;
  const double M = y / k0;
  const double mu = M / (a * (1.0 - e2 / 4.0 - 3.0 * e4 / 64.0 - 5.0 * e6 / 256.0));
  const double e1_2 = e1 * e1;
  const double e1_3 = e1_2 * e1;
  const double e1_4 = e1_2 * e1_2;
  const double phi1 = mu
    + (3.0 * e1 / 2.0 - 27.0 * e1_3 / 32.0) * std::sin(2.0 * mu)
    + (21.0 * e1_2 / 16.0 - 55.0 * e1_4 / 32.0) * std::sin(4.0 * mu)
    + (151.0 * e1_3 / 96.0) * std::sin(6.0 * mu)
    + (1097.0 * e1_4 / 512.0) * std::sin(8.0 * mu);

  const double sinPhi = std::sin(phi1);
  const double cosPhi = std::cos(phi1);
  const double tanPhi = std::tan(phi1);
  const double N1 = a / std::sqrt(1.0 - e2 * sinPhi * sinPhi);
  const double T1 = tanPhi * tanPhi;
  const double C1 = ep2 * cosPhi * cosPhi;
  const double R1 = a * (1.0 - e2) / std::pow(1.0 - e2 * sinPhi * sinPhi, 1.5);
  const double D = x / (N1 * k0);
  const double D2 = D * D;
  const double D3 = D2 * D;
  const double D4 = D2 * D2;
  const double D5 = D4 * D;
  const double D6 = D4 * D2;

  const double lat = phi1
    - (N1 * tanPhi / R1)
        * (D2 / 2.0
           - (5.0 + 3.0 * T1 + 10.0 * C1 - 4.0 * C1 * C1 - 9.0 * ep2) * D4 / 24.0
           + (61.0 + 90.0 * T1 + 298.0 * C1 + 45.0 * T1 * T1 - 252.0 * ep2 - 3.0 * C1 * C1)
                 * D6 / 720.0);
  const double lon0 = qDegreesToRadians(-183.0 + 6.0 * zone);
  const double lon = lon0
    + (D - (1.0 + 2.0 * T1 + C1) * D3 / 6.0
       + (5.0 - 2.0 * C1 + 28.0 * T1 - 3.0 * C1 * C1 + 8.0 * ep2 + 24.0 * T1 * T1) * D5 / 120.0)
          / cosPhi;

  return QPointF(qRadiansToDegrees(lon), qRadiansToDegrees(lat));
}

inline char latitudeBand(double latDeg)
{
  // MGRS latitude bands C–X (omit I, O), 8° each from 80°S to 84°N.
  static const char bands[] = "CDEFGHJKLMNPQRSTUVWX";
  if (latDeg < -80.0 || latDeg > 84.0)
    return '?';
  int idx = static_cast<int>(std::floor((latDeg + 80.0) / 8.0));
  idx = qBound(0, idx, 19);
  return bands[idx];
}

// WGS84 → UTM (USGS Bulletin 1532 / Snyder formulas).
inline Utm wgs84ToUtm(double lonDeg, double latDeg)
{
  Utm out;
  if (!qIsFinite(lonDeg) || !qIsFinite(latDeg) || latDeg < -80.0 || latDeg > 84.0)
    return out;

  out.zone = zoneFromLon(lonDeg);
  out.northern = latDeg >= 0.0;

  constexpr double a = 6378137.0;
  constexpr double f = 1.0 / 298.257223563;
  constexpr double k0 = 0.9996;
  const double e2 = f * (2.0 - f);
  const double ep2 = e2 / (1.0 - e2);

  const double lonOrigin = qDegreesToRadians(-183.0 + 6.0 * out.zone);
  const double lat = qDegreesToRadians(latDeg);
  double lon = qDegreesToRadians(lonDeg);
  // Normalize delta lon to [-π, π]
  double dLon = lon - lonOrigin;
  while (dLon > M_PI)
    dLon -= 2.0 * M_PI;
  while (dLon < -M_PI)
    dLon += 2.0 * M_PI;

  const double N = a / std::sqrt(1.0 - e2 * std::sin(lat) * std::sin(lat));
  const double T = std::tan(lat) * std::tan(lat);
  const double C = ep2 * std::cos(lat) * std::cos(lat);
  const double A = dLon * std::cos(lat);

  const double e4 = e2 * e2;
  const double e6 = e4 * e2;
  const double M = a * ((1.0 - e2 / 4.0 - 3.0 * e4 / 64.0 - 5.0 * e6 / 256.0) * lat
              - (3.0 * e2 / 8.0 + 3.0 * e4 / 32.0 + 45.0 * e6 / 1024.0) * std::sin(2.0 * lat)
              + (15.0 * e4 / 256.0 + 45.0 * e6 / 1024.0) * std::sin(4.0 * lat)
              - (35.0 * e6 / 3072.0) * std::sin(6.0 * lat));

  const double A2 = A * A;
  const double A3 = A2 * A;
  out.easting = k0 * N * (A + (1.0 - T + C) * A3 / 6.0
              + (5.0 - 18.0 * T + T * T + 72.0 * C - 58.0 * ep2) * A2 * A3 / 120.0)
          + 500000.0;

  out.northing = k0 * (M + N * std::tan(lat) * (A2 / 2.0
              + (5.0 - T + 9.0 * C + 4.0 * C * C) * A2 * A2 / 24.0
              + (61.0 - 58.0 * T + T * T + 600.0 * C - 330.0 * ep2) * A2 * A2 * A2 / 720.0));
  if (!out.northern)
    out.northing += 10000000.0;

  out.valid = true;
  return out;
}

// Same as wgs84ToUtm but forces zone / hemisphere (for multi-zone selection tagging).
inline Utm wgs84ToUtmForced(double lonDeg, double latDeg, int zone, bool northern)
{
  Utm out;
  if (!qIsFinite(lonDeg) || !qIsFinite(latDeg) || latDeg < -80.0 || latDeg > 84.0)
    return out;
  out.zone = qBound(1, zone, 60);
  out.northern = northern;

  constexpr double a = 6378137.0;
  constexpr double f = 1.0 / 298.257223563;
  constexpr double k0 = 0.9996;
  const double e2 = f * (2.0 - f);
  const double ep2 = e2 / (1.0 - e2);

  const double lonOrigin = qDegreesToRadians(-183.0 + 6.0 * out.zone);
  const double lat = qDegreesToRadians(latDeg);
  double lon = qDegreesToRadians(lonDeg);
  double dLon = lon - lonOrigin;
  while (dLon > M_PI)
    dLon -= 2.0 * M_PI;
  while (dLon < -M_PI)
    dLon += 2.0 * M_PI;

  const double N = a / std::sqrt(1.0 - e2 * std::sin(lat) * std::sin(lat));
  const double T = std::tan(lat) * std::tan(lat);
  const double C = ep2 * std::cos(lat) * std::cos(lat);
  const double A = dLon * std::cos(lat);

  const double e4 = e2 * e2;
  const double e6 = e4 * e2;
  const double M = a * ((1.0 - e2 / 4.0 - 3.0 * e4 / 64.0 - 5.0 * e6 / 256.0) * lat
              - (3.0 * e2 / 8.0 + 3.0 * e4 / 32.0 + 45.0 * e6 / 1024.0) * std::sin(2.0 * lat)
              + (15.0 * e4 / 256.0 + 45.0 * e6 / 1024.0) * std::sin(4.0 * lat)
              - (35.0 * e6 / 3072.0) * std::sin(6.0 * lat));

  const double A2 = A * A;
  const double A3 = A2 * A;
  out.easting = k0 * N * (A + (1.0 - T + C) * A3 / 6.0
              + (5.0 - 18.0 * T + T * T + 72.0 * C - 58.0 * ep2) * A2 * A3 / 120.0)
          + 500000.0;

  out.northing = k0 * (M + N * std::tan(lat) * (A2 / 2.0
              + (5.0 - T + 9.0 * C + 4.0 * C * C) * A2 * A2 / 24.0
              + (61.0 - 58.0 * T + T * T + 600.0 * C - 330.0 * ep2) * A2 * A2 * A2 / 720.0));
  if (!out.northern)
    out.northing += 10000000.0;

  out.valid = true;
  return out;
}

inline QString formatUtm(const Utm &u, int decimals = 1)
{
  if (!u.valid)
    return QStringLiteral("—");
  return QStringLiteral("%1 %2 E %3 N")
    .arg(zoneLabel(u.zone, u.northern))
    .arg(QString::number(u.easting, 'f', decimals))
    .arg(QString::number(u.northing, 'f', decimals));
}

// MGRS 100 km square column letters (omit I, O); row letters A–V omit I, O.
inline QString toMgrs(double lonDeg, double latDeg, int precision = 5)
{
  // precision: digits per easting/northing (5 ≈ 1 m).
  const Utm u = wgs84ToUtm(lonDeg, latDeg);
  if (!u.valid)
    return QStringLiteral("—");

  precision = qBound(0, precision, 5);
  const char band = latitudeBand(latDeg);
  if (band == '?')
    return QStringLiteral("—");

  static const char *colLetters = "ABCDEFGHJKLMNPQRSTUVWXYZ"; // 24
  static const char *rowLetters = "ABCDEFGHJKLMNPQRSTUV";     // 20

  const int set = ((u.zone - 1) % 6); // 0..5 for letter sets
  // Column: easting / 100000, letter set depends on zone
  const int colIdx = static_cast<int>(std::floor(u.easting / 100000.0)) - 1; // typically 0..7 → letters
  const int colBase = (set % 3) * 8;
  if (colIdx < 0 || colIdx > 7)
    return QStringLiteral("—");
  const char col = colLetters[colBase + colIdx];

  // Row: northing / 100000 mod 20; even zones offset by 5 letters
  int rowIdx = static_cast<int>(std::floor(u.northing / 100000.0)) % 20;
  if (rowIdx < 0)
    rowIdx += 20;
  if ((u.zone % 2) == 0)
    rowIdx = (rowIdx + 5) % 20;
  const char row = rowLetters[rowIdx];

  const double eRem = u.easting - std::floor(u.easting / 100000.0) * 100000.0;
  const double nRem = u.northing - std::floor(u.northing / 100000.0) * 100000.0;

  QString eStr;
  QString nStr;
  if (precision > 0)
  {
    const int div = static_cast<int>(std::pow(10.0, 5 - precision));
    const int eInt = static_cast<int>(std::floor(eRem / div));
    const int nInt = static_cast<int>(std::floor(nRem / div));
    eStr = QStringLiteral("%1").arg(eInt, precision, 10, QLatin1Char('0'));
    nStr = QStringLiteral("%1").arg(nInt, precision, 10, QLatin1Char('0'));
  }

  // Spaced MGRS: "32 U MD 11111 22222"
  return QStringLiteral("%1 %2 %3%4 %5 %6")
    .arg(u.zone)
    .arg(band)
    .arg(col)
    .arg(row)
    .arg(eStr)
    .arg(nStr);
}

struct SelectionZones
{
  QString primary;     // e.g. "33N"
  int primaryZone = 0;
  bool primaryNorthern = true;
  int primaryEpsg = 0; // 326xx / 327xx, 0 if invalid
  QStringList all;     // unique zone labels covered
  bool multi = false;
  QString summary;     // UI text
};

inline SelectionZones zonesForRect(const QRectF &lonLatRect)
{
  SelectionZones out;
  if (!(lonLatRect.right() > lonLatRect.left() && lonLatRect.top() > lonLatRect.bottom()))
  {
    out.summary = QStringLiteral("—");
    return out;
  }

  const double midLon = 0.5 * (lonLatRect.left() + lonLatRect.right());
  const double midLat = 0.5 * (lonLatRect.top() + lonLatRect.bottom());

  QSet<QString> set;
  auto addPoint = [&](double lon, double lat)
  {
    if (lat < -80.0 || lat > 84.0)
      return;
    const bool northern = lat >= 0.0;
    // Sample west/east edges with correct zone-from-lon
    set.insert(zoneLabel(zoneFromLon(lon), northern));
  };

  // Corners + edge midpoints + center (handles multi-zone and N/S straddling).
  addPoint(lonLatRect.left(), lonLatRect.top());
  addPoint(lonLatRect.right(), lonLatRect.top());
  addPoint(lonLatRect.left(), lonLatRect.bottom());
  addPoint(lonLatRect.right(), lonLatRect.bottom());
  addPoint(midLon, lonLatRect.top());
  addPoint(midLon, lonLatRect.bottom());
  addPoint(lonLatRect.left(), midLat);
  addPoint(lonLatRect.right(), midLat);
  addPoint(midLon, midLat);

  // Also sample along lon at mid-lat every zone boundary crossed.
  const int z0 = zoneFromLon(lonLatRect.left());
  const int z1 = zoneFromLon(lonLatRect.right());
  if (z0 <= z1)
  {
    for (int z = z0; z <= z1; ++z)
    {
      if (midLat >= -80.0 && midLat <= 84.0)
        set.insert(zoneLabel(z, midLat >= 0.0));
    }
  }

  out.all = set.values();
  std::sort(out.all.begin(), out.all.end());
  out.primaryNorthern = midLat >= 0.0;
  out.primaryZone = zoneFromLon(midLon);
  out.primary = zoneLabel(out.primaryZone, out.primaryNorthern);
  out.primaryEpsg = (midLat >= -80.0 && midLat <= 84.0)
              ? utmEpsg(out.primaryZone, out.primaryNorthern)
              : 0;
  out.multi = out.all.size() > 1;
  if (out.all.isEmpty())
  {
    out.summary = QStringLiteral("Outside UTM latitude range (±80–84°)");
  }
  else if (!out.multi)
  {
    out.summary = QStringLiteral("UTM %1 (EPSG:%2)").arg(out.primary).arg(out.primaryEpsg);
  }
  else
  {
    out.summary = QStringLiteral("Primary %1 / EPSG:%2 (center)\nSpans: %3")
              .arg(out.primary)
              .arg(out.primaryEpsg)
              .arg(out.all.join(QStringLiteral(", ")));
  }
  return out;
}

} // namespace GeoCoords
