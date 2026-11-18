#pragma once

#include <MapPreparationCore/TileMath.h>

#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QPointF>
#include <QtGlobal>

// Compact KML-style lon,lat rings for selection IO.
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
  // Closed ring, KML order lon,lat (NW→NE→SE→SW→NW).
  return QStringLiteral("%1,%2 %3,%2 %3,%4 %1,%4 %1,%2")
    .arg(QString::number(w, 'f', 6),
         QString::number(n, 'f', 6),
         QString::number(e, 'f', 6),
         QString::number(s, 'f', 6));
}

inline bool parseRing(const QString &text, QVector<QPointF> *pointsOut, QString *errorOut = nullptr)
{
  if (pointsOut)
  {
    pointsOut->clear();
  }
  QString t = text.trimmed();
  t.replace(QLatin1Char('\n'), QLatin1Char(' '));
  t.replace(QLatin1Char('\t'), QLatin1Char(' '));
  t.replace(QStringLiteral(", "), QStringLiteral(","));
  while (t.contains(QStringLiteral("  ")))
  {
    t.replace(QStringLiteral("  "), QStringLiteral(" "));
  }
  if (t.isEmpty())
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Empty KML coordinates.");
    }
    return false;
  }

  const QStringList toks = t.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  QVector<QPointF> pts;
  pts.reserve(toks.size());
  for (const QString &tok : toks)
  {
    const QStringList xy = tok.split(QLatin1Char(','));
    if (xy.size() < 2)
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Expected lon,lat pairs (found \"%1\").").arg(tok);
      }
      return false;
    }
    bool okLon = false;
    bool okLat = false;
    const double lon = xy.at(0).toDouble(&okLon);
    const double lat = xy.at(1).toDouble(&okLat);
    if (!okLon || !okLat || !qIsFinite(lon) || !qIsFinite(lat))
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Invalid number in \"%1\".").arg(tok);
      }
      return false;
    }
    if (lon < -180.0 || lon > 180.0 || lat < -90.0 || lat > 90.0)
    {
      if (errorOut)
      {
        *errorOut = QStringLiteral("Coordinate out of range: %1").arg(tok);
      }
      return false;
    }
    pts.push_back(QPointF(lon, lat));
  }
  if (pts.size() < 3)
  {
    if (errorOut)
    {
      *errorOut = QStringLiteral("Need at least 3 lon,lat pairs for a ring.");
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
  // Selection convention: left=west, top=north, right=east, bottom=south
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
      *errorOut = QStringLiteral("Parsed ring has empty extent.");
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
