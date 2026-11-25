#include <MapPreparationCore/UtmBasemapEngine.h>

#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GdalTools.h>
#include <MapPreparationCore/GeoCoords.h>
#include <MapPreparationCore/TileMath.h>

#include <QColor>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QUrl>
#include <QtMath>
#include <cmath>

namespace MapPreparationCore
{

namespace
{

QString tileKey(int z, int x, int y)
{
  return QStringLiteral("%1/%2/%3").arg(z).arg(x).arg(y);
}

} // namespace

UtmBasemapEngine::UtmBasemapEngine(QObject *parent)
  : QObject(parent)
  , m_nam(new QNetworkAccessManager(this))
{
}

int UtmBasemapEngine::suggestSlippyZoom(double metersPerPixel, double midLatDeg, int zMin, int zMax)
{
  // Web Mercator ground resolution ≈ cos(lat) * 156543.03 / 2^z (m/px at equator scale).
  const double cosLat = std::max(0.05, std::cos(qDegreesToRadians(midLatDeg)));
  const double target = qMax(0.05, metersPerPixel);
  int best = zMin;
  for (int z = zMin; z <= zMax; ++z)
  {
    const double res = cosLat * 156543.03392804097 / static_cast<double>(1 << z);
    best = z;
    if (res <= target)
    {
      break;
    }
  }
  return best;
}

QRectF UtmBasemapEngine::geographicCoverage(double westE, double eastE, double southN, double northN,
                                            int zone, bool northern)
{
  const QPointF corners[8] = {
    GeoCoords::utmToLonLat(westE, northN, zone, northern),
    GeoCoords::utmToLonLat(eastE, northN, zone, northern),
    GeoCoords::utmToLonLat(westE, southN, zone, northern),
    GeoCoords::utmToLonLat(eastE, southN, zone, northern),
    GeoCoords::utmToLonLat(0.5 * (westE + eastE), northN, zone, northern),
    GeoCoords::utmToLonLat(0.5 * (westE + eastE), southN, zone, northern),
    GeoCoords::utmToLonLat(westE, 0.5 * (southN + northN), zone, northern),
    GeoCoords::utmToLonLat(eastE, 0.5 * (southN + northN), zone, northern),
  };
  double west = corners[0].x();
  double east = corners[0].x();
  double north = corners[0].y();
  double south = corners[0].y();
  for (const QPointF &c : corners)
  {
    west = qMin(west, c.x());
    east = qMax(east, c.x());
    north = qMax(north, c.y());
    south = qMin(south, c.y());
  }
  // Pad slightly so warp edges have coverage.
  const double padLon = 0.02 * (east - west);
  const double padLat = 0.02 * (north - south);
  return TileMath::normalizeLonLatRect(
    QRectF(QPointF(west - padLon, north + padLat), QPointF(east + padLon, south - padLat)));
}

void UtmBasemapEngine::requestRender(const UtmRenderRequest &req)
{
  if (req.outWidth < 2 || req.outHeight < 2 || !(req.eastE > req.westE) || !(req.northN > req.southN))
  {
    emit renderFailed(tr("Invalid UTM viewport."), req);
    return;
  }
  if (!Basemap::isSupported(req.basemapId))
  {
    emit renderFailed(tr("Basemap \"%1\" is not supported.").arg(req.basemapId), req);
    return;
  }

  m_activeGeneration = req.generation;
  m_req = req;
  m_tiles.clear();
  m_pending = 0;
  m_failed = 0;
  m_busy = true;

  const double mpp = (req.eastE - req.westE) / static_cast<double>(req.outWidth);
  const QPointF midLl = GeoCoords::utmToLonLat(0.5 * (req.westE + req.eastE),
                                               0.5 * (req.southN + req.northN),
                                               req.zone,
                                               req.northern);
  m_slippyZoom = suggestSlippyZoom(mpp,
                                   midLl.y(),
                                   Basemap::minZoom(req.basemapId),
                                   Basemap::maxZoom(req.basemapId));

  emit renderProgress(tr("UTM warp: fetching Mercator tiles at z%1…").arg(m_slippyZoom));
  fetchTiles();
}

void UtmBasemapEngine::fetchTiles()
{
  const QRectF geo = geographicCoverage(m_req.westE, m_req.eastE, m_req.southN, m_req.northN,
                                        m_req.zone, m_req.northern);
  const QPointF tl = TileMath::lonLatToWorld(geo.left(), geo.top(), m_slippyZoom);
  const QPointF br = TileMath::lonLatToWorld(geo.right(), geo.bottom(), m_slippyZoom);
  const int n = 1 << m_slippyZoom;

  m_tileX0 = qBound(0, static_cast<int>(std::floor(qMin(tl.x(), br.x()) / TileMath::kTileSize)), n - 1);
  m_tileY0 = qBound(0, static_cast<int>(std::floor(qMin(tl.y(), br.y()) / TileMath::kTileSize)), n - 1);
  m_tileX1 = qBound(0, static_cast<int>(std::floor(qMax(tl.x(), br.x()) / TileMath::kTileSize)), n - 1);
  m_tileY1 = qBound(0, static_cast<int>(std::floor(qMax(tl.y(), br.y()) / TileMath::kTileSize)), n - 1);

  const int count = (m_tileX1 - m_tileX0 + 1) * (m_tileY1 - m_tileY0 + 1);
  if (count <= 0)
  {
    m_busy = false;
    emit renderFailed(tr("Empty tile range for UTM view."), m_req);
    return;
  }
  if (count > 64)
  {
    m_busy = false;
    emit renderFailed(
      tr("UTM view needs %1 Mercator tiles (limit 64). Zoom in or shrink the viewport.").arg(count),
      m_req);
    return;
  }

  for (int x = m_tileX0; x <= m_tileX1; ++x)
  {
    for (int y = m_tileY0; y <= m_tileY1; ++y)
    {
      const QString key = tileKey(m_slippyZoom, x, y);
      const QString urlStr = Basemap::tileUrl(m_req.basemapId, m_slippyZoom, x, y);
      if (urlStr.isEmpty() || !Basemap::canFetchTiles(m_req.basemapId))
      {
        continue;
      }
      const QUrl url(urlStr);
      QNetworkRequest netReq(url);
      netReq.setHeader(QNetworkRequest::UserAgentHeader, Basemap::userAgent());
      netReq.setAttribute(QNetworkRequest::User, key);
      ++m_pending;
      QNetworkReply *reply = m_nam->get(netReq);
      connect(reply, &QNetworkReply::finished, this, [this, reply]()
      {
        const int gen = m_activeGeneration;
        const QString key = reply->request().attribute(QNetworkRequest::User).toString();
        if (reply->error() == QNetworkReply::NoError)
        {
          QImage img;
          if (img.loadFromData(reply->readAll()))
          {
            if (gen == m_activeGeneration)
            {
              const QImage prepared = Basemap::prepareTileImage(m_req.basemapId, img)
                                        .convertToFormat(QImage::Format_RGB888);
              m_tiles.insert(key, prepared);
            }
          }
          else if (gen == m_activeGeneration)
          {
            ++m_failed;
          }
        }
        else if (gen == m_activeGeneration)
        {
          ++m_failed;
        }
        reply->deleteLater();
        if (gen == m_activeGeneration)
        {
          onTileFinished();
        }
      });
    }
  }
}

void UtmBasemapEngine::onTileFinished()
{
  --m_pending;
  if (m_pending > 0)
  {
    return;
  }
  if (m_tiles.isEmpty())
  {
    m_busy = false;
    emit renderFailed(tr("No Mercator tiles downloaded for UTM warp."), m_req);
    return;
  }
  const GdalPaths gdal = GdalTools::detect();
  if (gdal.valid)
  {
    emit renderProgress(tr("Warping %1 tiles → UTM EPSG:%2 via GDAL gdalwarp…")
                          .arg(m_tiles.size())
                          .arg(GeoCoords::utmEpsg(m_req.zone, m_req.northern)));
  }
  else
  {
    emit renderProgress(tr("Warping %1 tiles → UTM EPSG:%2 (CPU bilinear; GDAL not found)…")
                          .arg(m_tiles.size())
                          .arg(GeoCoords::utmEpsg(m_req.zone, m_req.northern)));
  }
  warpAndEmit();
}

QRgb UtmBasemapEngine::sampleMosaicBilinear(double worldX, double worldY) const
{
  const double mosaicOriginX = m_tileX0 * TileMath::kTileSize;
  const double mosaicOriginY = m_tileY0 * TileMath::kTileSize;
  const double px = worldX - mosaicOriginX;
  const double py = worldY - mosaicOriginY;
  const int mosaicW = (m_tileX1 - m_tileX0 + 1) * TileMath::kTileSize;
  const int mosaicH = (m_tileY1 - m_tileY0 + 1) * TileMath::kTileSize;
  if (px < 0 || py < 0 || px >= mosaicW - 1 || py >= mosaicH - 1)
  {
    return qRgb(40, 50, 60);
  }

  const int x0 = static_cast<int>(std::floor(px));
  const int y0 = static_cast<int>(std::floor(py));
  const double fx = px - x0;
  const double fy = py - y0;

  auto sample = [&](int sx, int sy) -> QRgb
  {
    const int tx = m_tileX0 + sx / TileMath::kTileSize;
    const int ty = m_tileY0 + sy / TileMath::kTileSize;
    const int lx = sx % TileMath::kTileSize;
    const int ly = sy % TileMath::kTileSize;
    const QString key = tileKey(m_slippyZoom, tx, ty);
    if (!m_tiles.contains(key))
    {
      return qRgb(45, 55, 65);
    }
    const QImage &img = m_tiles[key];
    if (lx < 0 || ly < 0 || lx >= img.width() || ly >= img.height())
    {
      return qRgb(45, 55, 65);
    }
    return img.pixel(lx, ly);
  };

  const QRgb c00 = sample(x0, y0);
  const QRgb c10 = sample(x0 + 1, y0);
  const QRgb c01 = sample(x0, y0 + 1);
  const QRgb c11 = sample(x0 + 1, y0 + 1);

  auto lerpChan = [&](int shift) -> int
  {
    const double v00 = (c00 >> shift) & 0xFF;
    const double v10 = (c10 >> shift) & 0xFF;
    const double v01 = (c01 >> shift) & 0xFF;
    const double v11 = (c11 >> shift) & 0xFF;
    const double top = v00 * (1.0 - fx) + v10 * fx;
    const double bot = v01 * (1.0 - fx) + v11 * fx;
    return qBound(0, static_cast<int>(std::lround(top * (1.0 - fy) + bot * fy)), 255);
  };
  return qRgb(lerpChan(16), lerpChan(8), lerpChan(0));
}

QImage UtmBasemapEngine::buildMercatorMosaic(double *mercWestOut,
                                             double *mercNorthOut,
                                             double *mercPixelSizeOut) const
{
  const int mosaicW = (m_tileX1 - m_tileX0 + 1) * TileMath::kTileSize;
  const int mosaicH = (m_tileY1 - m_tileY0 + 1) * TileMath::kTileSize;
  QImage mosaic(mosaicW, mosaicH, QImage::Format_RGB888);
  mosaic.fill(QColor(40, 50, 60));
  QPainter p(&mosaic);
  for (int x = m_tileX0; x <= m_tileX1; ++x)
  {
    for (int y = m_tileY0; y <= m_tileY1; ++y)
    {
      const QString key = tileKey(m_slippyZoom, x, y);
      if (!m_tiles.contains(key))
      {
        continue;
      }
      const int dx = (x - m_tileX0) * TileMath::kTileSize;
      const int dy = (y - m_tileY0) * TileMath::kTileSize;
      p.drawImage(dx, dy, m_tiles.value(key));
    }
  }
  p.end();

  constexpr double R = 6378137.0;
  constexpr double originShift = M_PI * R;
  const double mapSizePx = static_cast<double>(TileMath::kTileSize) * static_cast<double>(1 << m_slippyZoom);
  const double mercPixelSize = (2.0 * originShift) / mapSizePx;
  const double worldOriginX = static_cast<double>(m_tileX0) * TileMath::kTileSize;
  const double worldOriginY = static_cast<double>(m_tileY0) * TileMath::kTileSize;
  if (mercWestOut)
  {
    *mercWestOut = worldOriginX * mercPixelSize - originShift;
  }
  if (mercNorthOut)
  {
    *mercNorthOut = originShift - worldOriginY * mercPixelSize;
  }
  if (mercPixelSizeOut)
  {
    *mercPixelSizeOut = mercPixelSize;
  }
  return mosaic;
}

QImage UtmBasemapEngine::warpCpu() const
{
  const int w = m_req.outWidth;
  const int h = m_req.outHeight;
  QImage out(w, h, QImage::Format_RGB888);
  out.fill(QColor(30, 40, 50));

  const double dE = (m_req.eastE - m_req.westE) / static_cast<double>(w);
  const double dN = (m_req.northN - m_req.southN) / static_cast<double>(h);

  for (int y = 0; y < h; ++y)
  {
    // Image row 0 = north.
    const double northing = m_req.northN - (y + 0.5) * dN;
    uchar *line = out.scanLine(y);
    for (int x = 0; x < w; ++x)
    {
      const double easting = m_req.westE + (x + 0.5) * dE;
      const QPointF ll = GeoCoords::utmToLonLat(easting, northing, m_req.zone, m_req.northern);
      const QPointF world = TileMath::lonLatToWorld(ll.x(), TileMath::clampLat(ll.y()), m_slippyZoom);
      const QRgb rgb = sampleMosaicBilinear(world.x(), world.y());
      const int o = x * 3;
      line[o] = qRed(rgb);
      line[o + 1] = qGreen(rgb);
      line[o + 2] = qBlue(rgb);
    }
  }
  return out;
}

void UtmBasemapEngine::warpAndEmit()
{
  QImage out;
  QString gdalError;
  double mercWest = 0;
  double mercNorth = 0;
  double mercPixelSize = 0;
  const QImage mosaic = buildMercatorMosaic(&mercWest, &mercNorth, &mercPixelSize);
  const int epsg = GeoCoords::utmEpsg(m_req.zone, m_req.northern);

  if (GdalTools::detect().valid)
  {
    out = GdalTools::warpMercatorToUtm(mosaic,
                                       mercWest,
                                       mercNorth,
                                       mercPixelSize,
                                       epsg,
                                       m_req.westE,
                                       m_req.eastE,
                                       m_req.southN,
                                       m_req.northN,
                                       m_req.outWidth,
                                       m_req.outHeight,
                                       &gdalError);
    if (!out.isNull())
    {
      m_lastWarpBackend = QStringLiteral("gdalwarp");
      emit renderProgress(tr("UTM warp via GDAL gdalwarp (EPSG:%1).").arg(epsg));
    }
    else
    {
      emit renderProgress(tr("GDAL warp failed (%1) — falling back to CPU…")
                            .arg(gdalError.isEmpty() ? QStringLiteral("unknown") : gdalError));
    }
  }

  if (out.isNull())
  {
    out = warpCpu();
    m_lastWarpBackend = QStringLiteral("cpu");
    emit renderProgress(tr("UTM warp via CPU bilinear (EPSG:%1).").arg(epsg));
  }

  // Opacity is applied by the UI compositor (multi-layer SourceOver).
  Q_UNUSED(m_req.opacity);

  m_busy = false;
  if (m_failed > 0)
  {
    emit renderProgress(tr("UTM warp done with %1 missing tiles (%2).")
                          .arg(m_failed)
                          .arg(m_lastWarpBackend));
  }
  emit renderFinished(out, m_req);
}

} // namespace MapPreparationCore
