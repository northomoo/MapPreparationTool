#pragma once

#include <MapPreparationCore/TileMath.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QPointF>
#include <QRectF>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>
#include <cmath>

// Selection coordinate IO: GeoJSON-style lon,lat (EPSG:4326). Accepts JSON or loose text.
namespace KmlCoords
{

inline QString ringFromLonLatRect(const QRectF &lonLatRect)
{
  if (!TileMath::isValidLonLatRect(lonLatRect))
  {
    return QString();
  }
  const double w = lonLatRect.left();
  const double e = lonLatRect.right();
  const double n = lonLatRect.top();
  const double s = lonLatRect.bottom();
  // Closed GeoJSON Polygon ring: [lon, lat], order NW→NE→SE→SW→NW.
  QJsonArray ring;
  auto push = [&](double lon, double lat)
  {
    QJsonArray pt;
    pt.append(lon);
    pt.append(lat);
    ring.append(pt);
  };
  push(w, n);
  push(e, n);
  push(e, s);
  push(w, s);
  push(w, n);

  QJsonArray rings;
  rings.append(ring);
  QJsonObject poly;
  poly.insert(QStringLiteral("type"), QStringLiteral("Polygon"));
  poly.insert(QStringLiteral("coordinates"), rings);
  return QString::fromUtf8(QJsonDocument(poly).toJson(QJsonDocument::Compact));
}

inline void assignLonLat(double a, double b, bool aIsLon, double *lonOut, double *latOut)
{
  if (aIsLon)
  {
    *lonOut = a;
    *latOut = b;
  }
  else
  {
    *lonOut = b;
    *latOut = a;
  }
}

// Detect order for a pair. Prefer lon,lat (GeoJSON) when ambiguous.
inline bool pairLooksLikeLonLat(double a, double b)
{
  if (std::fabs(a) > 90.0 && std::fabs(b) <= 90.0)
  {
    return true; // a must be lon
  }
  if (std::fabs(b) > 90.0 && std::fabs(a) <= 90.0)
  {
    return false; // b must be lon → lat,lon
  }
  return true; // both in ±90: assume lon,lat
}

inline bool normalizePair(double a, double b, double *lonOut, double *latOut, QString *errorOut)
{
  const bool lonLat = pairLooksLikeLonLat(a, b);
  double lon = 0;
  double lat = 0;
  assignLonLat(a, b, lonLat, &lon, &lat);
  if (!qIsFinite(lon) || !qIsFinite(lat))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Non-finite coordinate.");
    }
    return false;
  }
  if (lon < -180.0 || lon > 180.0 || lat < -90.0 || lat > 90.0)
  {
    // Try swapped order once.
    assignLonLat(a, b, !lonLat, &lon, &lat);
    if (lon < -180.0 || lon > 180.0 || lat < -90.0 || lat > 90.0)
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Coordinate out of range: %1,%2").arg(a).arg(b);
      }
      return false;
    }
  }
  *lonOut = lon;
  *latOut = lat;
  return true;
}

inline bool appendPoint(QVector<QPointF> *pts, double a, double b, QString *errorOut)
{
  double lon = 0;
  double lat = 0;
  if (!normalizePair(a, b, &lon, &lat, errorOut))
  {
    return false;
  }
  pts->push_back(QPointF(lon, lat));
  return true;
}

inline bool parseJsonArrayOfPositions(const QJsonArray &arr, QVector<QPointF> *pts, QString *errorOut)
{
  for (const QJsonValue &v : arr)
  {
    if (v.isArray())
    {
      const QJsonArray pt = v.toArray();
      if (pt.size() < 2)
      {
        if (errorOut)
        {
          *errorOut = QStringLiteral("JSON position needs at least 2 numbers.");
        }
        return false;
      }
      if (!appendPoint(pts, pt.at(0).toDouble(), pt.at(1).toDouble(), errorOut))
      {
        return false;
      }
      continue;
    }
    if (v.isObject())
    {
      const QJsonObject o = v.toObject();
      if (o.contains(QStringLiteral("lon")) && o.contains(QStringLiteral("lat")))
      {
        if (!appendPoint(pts, o.value(QStringLiteral("lon")).toDouble(),
                         o.value(QStringLiteral("lat")).toDouble(), errorOut))
        {
          return false;
        }
        continue;
      }
      if (o.contains(QStringLiteral("lng")) && o.contains(QStringLiteral("lat")))
      {
        if (!appendPoint(pts, o.value(QStringLiteral("lng")).toDouble(),
                         o.value(QStringLiteral("lat")).toDouble(), errorOut))
        {
          return false;
        }
        continue;
      }
      if (o.contains(QStringLiteral("x")) && o.contains(QStringLiteral("y")))
      {
        if (!appendPoint(pts, o.value(QStringLiteral("x")).toDouble(),
                         o.value(QStringLiteral("y")).toDouble(), errorOut))
        {
          return false;
        }
        continue;
      }
    }
    if (errorOut)
    {
      *errorOut = QStringLiteral("Unsupported JSON position element.");
    }
    return false;
  }
  return true;
}

inline bool parseJsonValue(const QJsonValue &root, QVector<QPointF> *pts, QString *errorOut)
{
  if (root.isArray())
  {
    const QJsonArray arr = root.toArray();
    if (arr.isEmpty())
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Empty JSON array.");
      }
      return false;
    }
    // [[lon,lat],…] or [[[lon,lat],…]] (Polygon rings) or [lon,lat] single
    if (arr.at(0).isDouble() && arr.size() >= 2)
    {
      return appendPoint(pts, arr.at(0).toDouble(), arr.at(1).toDouble(), errorOut);
    }
    if (arr.at(0).isArray())
    {
      const QJsonArray first = arr.at(0).toArray();
      if (!first.isEmpty() && first.at(0).isArray())
      {
        // Polygon coordinates: array of rings — use outer ring.
        return parseJsonArrayOfPositions(first, pts, errorOut);
      }
      return parseJsonArrayOfPositions(arr, pts, errorOut);
    }
    return parseJsonArrayOfPositions(arr, pts, errorOut);
  }

  if (!root.isObject())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("JSON must be an object or array.");
    }
    return false;
  }

  const QJsonObject obj = root.toObject();
  const QString type = obj.value(QStringLiteral("type")).toString();

  if (type == QStringLiteral("Feature"))
  {
    return parseJsonValue(obj.value(QStringLiteral("geometry")), pts, errorOut);
  }
  if (type == QStringLiteral("FeatureCollection"))
  {
    const QJsonArray features = obj.value(QStringLiteral("features")).toArray();
    if (features.isEmpty())
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("FeatureCollection has no features.");
      }
      return false;
    }
    return parseJsonValue(features.at(0), pts, errorOut);
  }
  if (type == QStringLiteral("Polygon"))
  {
    const QJsonArray coords = obj.value(QStringLiteral("coordinates")).toArray();
    if (coords.isEmpty() || !coords.at(0).isArray())
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Polygon.coordinates missing outer ring.");
      }
      return false;
    }
    return parseJsonArrayOfPositions(coords.at(0).toArray(), pts, errorOut);
  }
  if (type == QStringLiteral("MultiPolygon"))
  {
    const QJsonArray coords = obj.value(QStringLiteral("coordinates")).toArray();
    if (coords.isEmpty() || !coords.at(0).isArray() || !coords.at(0).toArray().at(0).isArray())
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("MultiPolygon.coordinates missing.");
      }
      return false;
    }
    return parseJsonArrayOfPositions(coords.at(0).toArray().at(0).toArray(), pts, errorOut);
  }
  if (type == QStringLiteral("LineString") || type == QStringLiteral("MultiPoint"))
  {
    return parseJsonArrayOfPositions(obj.value(QStringLiteral("coordinates")).toArray(), pts, errorOut);
  }
  if (obj.contains(QStringLiteral("coordinates")))
  {
    return parseJsonValue(obj.value(QStringLiteral("coordinates")), pts, errorOut);
  }
  if (errorOut)
  {
    *errorOut = QStringLiteral("Unrecognized JSON geometry (expected GeoJSON Polygon / coordinates).");
  }
  return false;
}

inline bool parseLooseText(const QString &text, QVector<QPointF> *pts, QString *errorOut)
{
  QString t = text.trimmed();
  t.replace(QLatin1Char('\n'), QLatin1Char(' '));
  t.replace(QLatin1Char('\t'), QLatin1Char(' '));
  t.replace(QLatin1Char(';'), QLatin1Char(' '));
  t.replace(QStringLiteral(", "), QStringLiteral(","));
  while (t.contains(QStringLiteral("  ")))
  {
    t.replace(QStringLiteral("  "), QStringLiteral(" "));
  }
  if (t.isEmpty())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Empty coordinates.");
    }
    return false;
  }

  // Tokenize: "lon,lat" pairs or flat "a b a b …" / "a,b,a,b"
  QVector<double> nums;
  static const QRegularExpression numRe(QStringLiteral(R"(([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?))"));
  auto it = numRe.globalMatch(t);
  while (it.hasNext())
  {
    bool ok = false;
    const double v = it.next().captured(1).toDouble(&ok);
    if (ok)
    {
      nums.push_back(v);
    }
  }
  if (nums.size() < 4 || (nums.size() % 2) != 0)
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Need at least 2 coordinate pairs (4 numbers); got %1 values.")
                    .arg(nums.size());
    }
    return false;
  }
  for (int i = 0; i + 1 < nums.size(); i += 2)
  {
    if (!appendPoint(pts, nums.at(i), nums.at(i + 1), errorOut))
    {
      return false;
    }
  }
  return true;
}

inline bool parseRing(const QString &text, QVector<QPointF> *pointsOut, QString *errorOut = nullptr)
{
  if (pointsOut)
  {
    pointsOut->clear();
  }
  QVector<QPointF> pts;
  const QString trimmed = text.trimmed();
  if (trimmed.isEmpty())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Empty coordinates.");
    }
    return false;
  }

  if (trimmed.startsWith(QLatin1Char('{')) || trimmed.startsWith(QLatin1Char('[')))
  {
    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(trimmed.toUtf8(), &jerr);
    if (jerr.error != QJsonParseError::NoError || doc.isNull())
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Invalid JSON: %1").arg(jerr.errorString());
      }
      return false;
    }
    const QJsonValue root = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
    if (!parseJsonValue(root, &pts, errorOut))
    {
      return false;
    }
  }
  else if (!parseLooseText(trimmed, &pts, errorOut))
  {
    return false;
  }

  if (pts.size() < 2)
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Need at least 2 positions (e.g. 4 corners).");
    }
    return false;
  }
  if (pointsOut)
  {
    *pointsOut = pts;
  }
  return true;
}

inline QRectF bboxFromPoints(const QVector<QPointF> &pts)
{
  if (pts.isEmpty())
  {
    return QRectF();
  }
  double west = pts.first().x();
  double east = pts.first().x();
  double north = pts.first().y();
  double south = pts.first().y();
  for (const QPointF &p : pts)
  {
    west = qMin(west, p.x());
    east = qMax(east, p.x());
    north = qMax(north, p.y());
    south = qMin(south, p.y());
  }
  return QRectF(QPointF(west, north), QPointF(east, south));
}

inline bool parseRingToBBox(const QString &text, QRectF *bboxOut, QString *errorOut = nullptr)
{
  QVector<QPointF> pts;
  if (!parseRing(text, &pts, errorOut))
  {
    return false;
  }
  const QRectF box = bboxFromPoints(pts);
  if (!TileMath::isValidLonLatRect(box))
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Parsed coordinates have empty extent.");
    }
    return false;
  }
  if (bboxOut)
  {
    *bboxOut = box;
  }
  return true;
}

} // namespace KmlCoords
