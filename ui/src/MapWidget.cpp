#include <MapPreparationUi/MapWidget.h>
#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GeoCoords.h>
#include <MapPreparationCore/LocalRaster.h>
#include <MapPreparationCore/TileMath.h>

#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNetworkRequest>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QUrl>
#include <QWheelEvent>
#include <cmath>

MapWidget::MapWidget(QWidget *parent)
  : QWidget(parent)
{
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  setMinimumSize(400, 300);
  setCursor(Qt::CrossCursor);
  // Top of list = topmost drawn / download source.
  // SRTM checked by default (elevation under OSM); Copernicus stub present, unchecked.
  m_layers = {
    {QStringLiteral("osm"), true, 1.0},
    {QStringLiteral("srtm"), true, 0.55},
    {QStringLiteral("esri"), false, 1.0},
    {QStringLiteral("google_sat"), false, 1.0},
    {QStringLiteral("google_terrain"), false, 1.0},
    {QStringLiteral("copernicus"), false, 1.0},
  };
  updateFocusUtmFromView();
}

QRectF MapWidget::selectionLonLat() const
{
  return m_hasSelection ? m_selectionLonLat : QRectF();
}

bool MapWidget::hasValidSelection() const
{
  return m_hasSelection && TileMath::isValidLonLatRect(m_selectionLonLat);
}

void MapWidget::setSelectionLonLat(const QRectF &lonLatRect)
{
  const QRectF r = TileMath::normalizeLonLatRect(lonLatRect);
  if (!TileMath::isValidLonLatRect(r))
  {
    clearSelection();
    return;
  }
  m_selectionLonLat = r;
  m_hasSelection = true;
  updateFocusUtmFromView();
  emit selectionChanged(m_selectionLonLat);
  update();
}

void MapWidget::clearSelection()
{
  if (!m_hasSelection)
  {
    return;
  }
  m_hasSelection = false;
  m_selectionLonLat = QRectF();
  emit selectionChanged(QRectF());
  update();
}

void MapWidget::fitLonLatRect(const QRectF &lonLatRect, int marginPx)
{
  const QRectF r = TileMath::normalizeLonLatRect(lonLatRect);
  if (!TileMath::isValidLonLatRect(r) || width() < 2 || height() < 2)
  {
    return;
  }
  const double midLon = 0.5 * (r.left() + r.right());
  const double midLat = 0.5 * (r.top() + r.bottom());
  m_centerLonLat = QPointF(midLon, TileMath::clampLat(midLat));

  const int zMin = basemapMinZoom();
  const int zMax = basemapMaxZoom();
  const int targetW = qMax(1, width() - 2 * marginPx);
  const int targetH = qMax(1, height() - 2 * marginPx);
  int best = zMin;
  for (int z = zMin; z <= zMax; ++z)
  {
    const QPointF tl = TileMath::lonLatToWorld(r.left(), r.top(), z);
    const QPointF br = TileMath::lonLatToWorld(r.right(), r.bottom(), z);
    const double w = std::abs(br.x() - tl.x());
    const double h = std::abs(br.y() - tl.y());
    if (w <= targetW && h <= targetH)
    {
      best = z;
    }
    else
    {
      break;
    }
  }
  if (best != m_zoom)
  {
    m_zoom = best;
    emit zoomChanged(m_zoom);
  }
  m_tiles.clear();
  m_inflight.clear();
  updateFocusUtmFromView();
  if (m_projectionMode == ProjectionMode::UtmFocus)
  {
    emit projectionChanged();
  }
  emit viewChanged();
  requestVisibleTiles();
  update();
}

QString MapWidget::basemapId() const
{
  // Topmost checked *fetchable* layer drives download / zoom limits / attribution.
  for (const BasemapLayer &layer : m_layers)
  {
    if (layer.visible && Basemap::canFetchTiles(layer.id))
    {
      return layer.id;
    }
  }
  for (const BasemapLayer &layer : m_layers)
  {
    if (layer.visible && Basemap::isSupported(layer.id))
    {
      return layer.id;
    }
  }
  return QStringLiteral("osm");
}

void MapWidget::setLayers(const QVector<BasemapLayer> &layers)
{
  m_layers = layers;
  bool anyVisible = false;
  QSet<QString> keepFileIds;
  for (BasemapLayer &layer : m_layers)
  {
    layer.opacity = qBound(0.0, layer.opacity, 1.0);
    if (Basemap::isFileLayer(layer.id) && layer.filePath.isEmpty())
    {
      layer.filePath = Basemap::filePathFromId(layer.id);
    }
    if (Basemap::isFileLayer(layer.id))
    {
      keepFileIds.insert(layer.id);
    }
    if (layer.visible)
    {
      anyVisible = true;
    }
  }
  if (!anyVisible && !m_layers.isEmpty())
  {
    m_layers[0].visible = true;
  }
  // Drop caches for removed file layers.
  for (auto it = m_fileCache.begin(); it != m_fileCache.end(); )
  {
    if (!keepFileIds.contains(it.key()))
    {
      it = m_fileCache.erase(it);
    }
    else
    {
      ++it;
    }
  }
  const int zMin = basemapMinZoom();
  const int zMax = basemapMaxZoom();
  if (m_zoom < zMin || m_zoom > zMax)
  {
    m_zoom = qBound(zMin, m_zoom, zMax);
    emit zoomChanged(m_zoom);
  }
  m_tiles.clear();
  m_inflight.clear();
  emit layersChanged();
  requestVisibleTiles();
  update();
}

void MapWidget::setLayerOpacity(const QString &id, qreal opacity)
{
  opacity = qBound(0.0, opacity, 1.0);
  for (BasemapLayer &layer : m_layers)
  {
    if (layer.id == id)
    {
      if (qFuzzyCompare(layer.opacity, opacity))
      {
        return;
      }
      layer.opacity = opacity;
      emit layersChanged();
      update();
      return;
    }
  }
}

void MapWidget::setLayerVisible(const QString &id, bool visible)
{
  int visibleCount = 0;
  for (const BasemapLayer &layer : m_layers)
  {
    if (layer.visible)
    {
      ++visibleCount;
    }
  }
  for (BasemapLayer &layer : m_layers)
  {
    if (layer.id != id)
    {
      continue;
    }
    if (layer.visible == visible)
    {
      return;
    }
    if (!visible && visibleCount <= 1)
    {
      return; // keep at least one visible
    }
    layer.visible = visible;
    emit layersChanged();
    requestVisibleTiles();
    update();
    return;
  }
}

int MapWidget::basemapMinZoom() const
{
  return Basemap::minZoom(basemapId());
}

int MapWidget::basemapMaxZoom() const
{
  return Basemap::maxZoom(basemapId());
}

void MapWidget::setZoom(int zoom)
{
  const int z = qBound(basemapMinZoom(), zoom, basemapMaxZoom());
  if (z == m_zoom)
    return;
  m_zoom = z;
  m_tiles.clear();
  m_inflight.clear();
  updateFocusUtmFromView();
  if (m_projectionMode == ProjectionMode::UtmFocus)
    emit projectionChanged();
  emit zoomChanged(m_zoom);
  emit viewChanged();
  requestVisibleTiles();
  update();
}

void MapWidget::setShowUtmZones(bool show)
{
  if (m_showUtmZones == show)
    return;
  m_showUtmZones = show;
  update();
}

void MapWidget::setShowExtentLabel(bool show)
{
  if (m_showExtentLabel == show)
    return;
  m_showExtentLabel = show;
  update();
}

void MapWidget::goToLonLat(double lonDeg, double latDeg, int zoom)
{
  m_centerLonLat = QPointF(lonDeg, TileMath::clampLat(latDeg));
  const int zMin = basemapMinZoom();
  const int zMax = basemapMaxZoom();
  int newZoom = m_zoom;
  if (zoom >= 0)
    newZoom = qBound(zMin, zoom, zMax);
  else if (m_zoom < 12)
    newZoom = qBound(zMin, 14, zMax);
  if (newZoom != m_zoom)
  {
    m_zoom = newZoom;
    emit zoomChanged(m_zoom);
  }
  m_tiles.clear();
  m_inflight.clear();
  updateFocusUtmFromView();
  if (m_projectionMode == ProjectionMode::UtmFocus)
  {
    emit projectionChanged();
  }
  emit viewChanged();
  requestVisibleTiles();
  update();
}

QString MapWidget::formatExtentKm(double widthM, double heightM)
{
  auto roundKm = [](double m) -> QString
  {
    const double km = m / 1000.0;
    if (km >= 100.0)
      return QString::number(qRound(km));
    if (km >= 10.0)
      return QString::number(km, 'f', 1);
    if (km >= 1.0)
      return QString::number(km, 'f', 2);
    // Sub-km: show as 0.xx km still, or meters if tiny
    if (m < 100.0)
      return QStringLiteral("%1 m").arg(qRound(m));
    return QString::number(km, 'f', 2);
  };
  const QString w = roundKm(widthM);
  const QString h = roundKm(heightM);
  // Prefer "W × H km" when both are km-style; if either used meters, keep units per part.
  const bool wIsM = w.endsWith(QLatin1String(" m"));
  const bool hIsM = h.endsWith(QLatin1String(" m"));
  if (!wIsM && !hIsM)
    return QStringLiteral("%1 × %2 km").arg(w, h);
  return QStringLiteral("%1 × %2").arg(w, h);
}

void MapWidget::setProjectionMode(ProjectionMode mode)
{
  if (m_projectionMode == mode)
    return;
  m_projectionMode = mode;
  updateFocusUtmFromView();
  emit projectionChanged();
  update();
}

void MapWidget::updateFocusUtmFromView()
{
  const double lon = m_hasSelection
               ? 0.5 * (m_selectionLonLat.left() + m_selectionLonLat.right())
               : m_centerLonLat.x();
  const double lat = m_hasSelection
               ? 0.5 * (m_selectionLonLat.top() + m_selectionLonLat.bottom())
               : m_centerLonLat.y();
  m_focusUtmZone = GeoCoords::zoneFromLon(lon);
  m_focusUtmNorthern = lat >= 0.0;
}

QString MapWidget::projectionStatusText() const
{
  if (m_projectionMode == ProjectionMode::UtmFocus)
  {
    return QStringLiteral("Working CRS: UTM %1%2 (grid) — basemap tiles still Web Mercator EPSG:3857")
      .arg(m_focusUtmZone)
      .arg(m_focusUtmNorthern ? QLatin1Char('N') : QLatin1Char('S'));
  }
  return QStringLiteral("Display CRS: Web Mercator EPSG:3857 — geographic WGS84 / EPSG:4326");
}

void MapWidget::drawMouseHud(QPainter &p) const
{
  if (!m_mouseOnMap)
    return;

  const double lon = m_mouseLonLat.x();
  const double lat = m_mouseLonLat.y();
  const GeoCoords::Utm utm = GeoCoords::wgs84ToUtm(lon, lat);
  const QString mgrs = GeoCoords::toMgrs(lon, lat, 5);

  const QString wgs = QStringLiteral("WGS84  lat %1, lon %2")
              .arg(lat, 0, 'f', 6)
              .arg(lon, 0, 'f', 6);
  const QString utmLine = QStringLiteral("UTM    %1").arg(GeoCoords::formatUtm(utm, 1));
  const QString mgrsLine = QStringLiteral("MGRS   %1").arg(mgrs);

  QFont font = p.font();
  font.setFamily(QStringLiteral("Consolas"));
  if (font.family() != QLatin1String("Consolas"))
    font.setStyleHint(QFont::Monospace);
  font.setPointSize(9);
  p.setFont(font);
  const QFontMetrics fm(font);
  const int lineH = fm.height() + 2;
  const int pad = 8;
  const int textW = qMax(qMax(fm.horizontalAdvance(wgs), fm.horizontalAdvance(utmLine)),
               fm.horizontalAdvance(mgrsLine));
  const int boxW = textW + pad * 2;
  const int boxH = lineH * 3 + pad * 2;
  const QRect box(width() - boxW - 10, 10, boxW, boxH);

  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 170));
  p.drawRoundedRect(box, 4, 4);
  p.setPen(QColor(240, 240, 240));
  p.drawText(box.left() + pad, box.top() + pad + fm.ascent(), wgs);
  p.drawText(box.left() + pad, box.top() + pad + lineH + fm.ascent(), utmLine);
  p.drawText(box.left() + pad, box.top() + pad + lineH * 2 + fm.ascent(), mgrsLine);
}

void MapWidget::drawProjectionBadge(QPainter &p) const
{
  const QString text = projectionStatusText();
  QFont font = p.font();
  font.setPointSize(8);
  p.setFont(font);
  const QFontMetrics fm(font);
  const int pad = 6;
  const int w = fm.horizontalAdvance(text) + pad * 2;
  const QRect box(8, 28, qMin(w, width() - 16), fm.height() + pad);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 150));
  p.drawRoundedRect(box, 3, 3);
  p.setPen(m_projectionMode == ProjectionMode::UtmFocus ? QColor(255, 220, 100) : QColor(200, 220, 255));
  p.drawText(box.adjusted(pad, 0, -pad, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
}

void MapWidget::drawScaleBar(QPainter &p) const
{
  // Approximate ground meters/pixel at view center (Web Mercator).
  const double mpp = TileMath::webMercatorMetersPerPixel(m_centerLonLat.y(), m_zoom);
  if (!(mpp > 0.0) || width() < 80)
  {
    return;
  }

  // Target bar ~100 px; pick a nice round ground distance.
  const double targetPx = 100.0;
  const double rawM = mpp * targetPx;
  static const double nice[] = {
    1, 2, 5, 10, 20, 50, 100, 200, 500,
    1000, 2000, 5000, 10000, 20000, 50000,
    100000, 200000, 500000, 1000000, 2000000, 5000000
  };
  double bestM = nice[0];
  for (double candidate : nice)
  {
    bestM = candidate;
    if (candidate >= rawM)
    {
      break;
    }
  }
  const int barPx = qMax(24, qRound(bestM / mpp));

  QString distLabel;
  if (bestM >= 1000.0)
  {
    const double km = bestM / 1000.0;
    distLabel = (km >= 10.0)
                  ? QStringLiteral("%1 km").arg(QString::number(km, 'f', 0))
                  : QStringLiteral("%1 km").arg(QString::number(km, 'f', 1));
  }
  else
  {
    distLabel = QStringLiteral("%1 m").arg(QString::number(bestM, 'f', 0));
  }

  // Representative fraction from screen DPI (meters on ground / meters on map).
  const double dpi = qMax(72.0, static_cast<double>(logicalDpiX()));
  const double metersOnMapPerPx = 0.0254 / dpi;
  const double rf = mpp / metersOnMapPerPx;
  QString rfLabel;
  if (rf >= 1.0e6)
  {
    rfLabel = QStringLiteral("1:%1M").arg(QString::number(rf / 1.0e6, 'f', 1));
  }
  else if (rf >= 1000.0)
  {
    rfLabel = QStringLiteral("1:%1").arg(qRound(rf / 10.0) * 10);
  }
  else
  {
    rfLabel = QStringLiteral("1:%1").arg(qMax(1, qRound(rf)));
  }

  const QString line = QStringLiteral("%1  ·  %2").arg(distLabel, rfLabel);
  QFont font = p.font();
  font.setPointSize(8);
  p.setFont(font);
  const QFontMetrics fm(font);
  const int pad = 6;
  const int textW = fm.horizontalAdvance(line);
  const int boxW = qMax(barPx, textW) + pad * 2;
  const int boxH = fm.height() + pad * 2 + 10;
  QRect box(width() - boxW - 12, height() - boxH - 28, boxW, boxH);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 160));
  p.drawRoundedRect(box, 3, 3);

  const int barY = box.bottom() - pad - 4;
  const int barX0 = box.left() + pad;
  const int barX1 = barX0 + barPx;
  p.setPen(QPen(QColor(255, 255, 255), 2));
  p.drawLine(barX0, barY, barX1, barY);
  p.drawLine(barX0, barY - 4, barX0, barY + 4);
  p.drawLine(barX1, barY - 4, barX1, barY + 4);
  p.setPen(QColor(230, 230, 230));
  p.drawText(box.left() + pad, box.top() + pad + fm.ascent(), line);
}

QRect MapWidget::selectionScreenRect() const
{
  if (m_dragMode == DragMode::Select)
    return QRect(m_selectStart, m_selectCurrent).normalized();
  if (!m_hasSelection)
    return {};
  const QPointF tl = TileMath::lonLatToWorld(m_selectionLonLat.left(), m_selectionLonLat.top(), m_zoom);
  const QPointF br = TileMath::lonLatToWorld(m_selectionLonLat.right(), m_selectionLonLat.bottom(), m_zoom);
  return QRect(worldToScreen(tl).toPoint(), worldToScreen(br).toPoint()).normalized();
}

QRect MapWidget::handleRect(Handle h, const QRect &sel) const
{
  if (sel.isNull() || h == Handle::None)
    return {};
  QPoint c;
  switch (h)
  {
  case Handle::NW: c = sel.topLeft(); break;
  case Handle::N:  c = QPoint(sel.center().x(), sel.top()); break;
  case Handle::NE: c = sel.topRight(); break;
  case Handle::E:  c = QPoint(sel.right(), sel.center().y()); break;
  case Handle::SE: c = sel.bottomRight(); break;
  case Handle::S:  c = QPoint(sel.center().x(), sel.bottom()); break;
  case Handle::SW: c = sel.bottomLeft(); break;
  case Handle::W:  c = QPoint(sel.left(), sel.center().y()); break;
  default: return {};
  }
  const int hs = kHandleSize;
  return QRect(c.x() - hs / 2, c.y() - hs / 2, hs, hs);
}

MapWidget::Handle MapWidget::hitTestHandle(const QPoint &pos) const
{
  if (!m_hasSelection || m_dragMode == DragMode::Select)
    return Handle::None;
  const QRect sel = selectionScreenRect();
  if (sel.isNull())
    return Handle::None;
  static const Handle order[] = {
    Handle::NW, Handle::NE, Handle::SE, Handle::SW,
    Handle::N, Handle::E, Handle::S, Handle::W
  };
  for (Handle h : order)
  {
    const QRect hr = handleRect(h, sel).adjusted(-kHandleHitSlop, -kHandleHitSlop,
                           kHandleHitSlop, kHandleHitSlop);
    if (hr.contains(pos))
      return h;
  }
  return Handle::None;
}

bool MapWidget::hitTestSelectionBody(const QPoint &pos) const
{
  if (!m_hasSelection)
    return false;
  const QRect sel = selectionScreenRect().adjusted(4, 4, -4, -4);
  return sel.contains(pos) && hitTestHandle(pos) == Handle::None;
}

Qt::CursorShape MapWidget::cursorForHandle(Handle h)
{
  switch (h)
  {
  case Handle::N:
  case Handle::S:
    return Qt::SizeVerCursor;
  case Handle::E:
  case Handle::W:
    return Qt::SizeHorCursor;
  case Handle::NW:
  case Handle::SE:
    return Qt::SizeFDiagCursor;
  case Handle::NE:
  case Handle::SW:
    return Qt::SizeBDiagCursor;
  default:
    return Qt::OpenHandCursor;
  }
}

QRectF MapWidget::makeSquareLonLat(const QPointF &anchorLonLat, const QPointF &cursorLonLat, Handle h) const
{
  // Square in screen pixels, then convert corners back to lon/lat.
  const QPointF aScr = worldToScreen(TileMath::lonLatToWorld(anchorLonLat.x(), anchorLonLat.y(), m_zoom));
  const QPointF cScr = worldToScreen(TileMath::lonLatToWorld(cursorLonLat.x(), cursorLonLat.y(), m_zoom));
  const double dx = cScr.x() - aScr.x();
  const double dy = cScr.y() - aScr.y();
  const double side = qMax(std::abs(dx), std::abs(dy));
  if (side < 2.0)
    return m_selectionLonLat;

  QPointF p1;
  QPointF p2;
  const QRect sel = selectionScreenRect();
  if (h == Handle::N || h == Handle::S || h == Handle::E || h == Handle::W)
  {
    if (h == Handle::N)
    {
      p1 = QPointF(sel.center().x() - side / 2.0, cScr.y());
      p2 = QPointF(sel.center().x() + side / 2.0, sel.bottom());
    }
    else if (h == Handle::S)
    {
      p1 = QPointF(sel.center().x() - side / 2.0, sel.top());
      p2 = QPointF(sel.center().x() + side / 2.0, cScr.y());
    }
    else if (h == Handle::W)
    {
      p1 = QPointF(cScr.x(), sel.center().y() - side / 2.0);
      p2 = QPointF(sel.right(), sel.center().y() + side / 2.0);
    }
    else
    {
      p1 = QPointF(sel.left(), sel.center().y() - side / 2.0);
      p2 = QPointF(cScr.x(), sel.center().y() + side / 2.0);
    }
  }
  else
  {
    const double sx = (dx >= 0) ? 1.0 : -1.0;
    const double sy = (dy >= 0) ? 1.0 : -1.0;
    p1 = aScr;
    p2 = QPointF(aScr.x() + sx * side, aScr.y() + sy * side);
  }

  const QPointF a = screenToLonLat(p1.toPoint());
  const QPointF b = screenToLonLat(p2.toPoint());
  return QRectF(QPointF(qMin(a.x(), b.x()), qMax(a.y(), b.y())),
          QPointF(qMax(a.x(), b.x()), qMin(a.y(), b.y())));
}

void MapWidget::applyHandleDrag(Handle h, const QPointF &lonLat, bool square)
{
  if (square)
  {
    // Anchor = opposite corner/edge.
    QPointF anchor;
    switch (h)
    {
    case Handle::NW: anchor = QPointF(m_selectionLonLat.right(), m_selectionLonLat.bottom()); break;
    case Handle::NE: anchor = QPointF(m_selectionLonLat.left(), m_selectionLonLat.bottom()); break;
    case Handle::SE: anchor = QPointF(m_selectionLonLat.left(), m_selectionLonLat.top()); break;
    case Handle::SW: anchor = QPointF(m_selectionLonLat.right(), m_selectionLonLat.top()); break;
    case Handle::N:  anchor = QPointF(0.5 * (m_selectionLonLat.left() + m_selectionLonLat.right()), m_selectionLonLat.bottom()); break;
    case Handle::S:  anchor = QPointF(0.5 * (m_selectionLonLat.left() + m_selectionLonLat.right()), m_selectionLonLat.top()); break;
    case Handle::W:  anchor = QPointF(m_selectionLonLat.right(), 0.5 * (m_selectionLonLat.top() + m_selectionLonLat.bottom())); break;
    case Handle::E:  anchor = QPointF(m_selectionLonLat.left(), 0.5 * (m_selectionLonLat.top() + m_selectionLonLat.bottom())); break;
    default: return;
    }
    m_selectionLonLat = makeSquareLonLat(anchor, lonLat, h);
    m_hasSelection = TileMath::isValidLonLatRect(m_selectionLonLat);
    if (m_hasSelection)
      emit selectionChanged(m_selectionLonLat);
    return;
  }

  double west = m_selectionLonLat.left();
  double east = m_selectionLonLat.right();
  double north = m_selectionLonLat.top();
  double south = m_selectionLonLat.bottom();
  const double lon = lonLat.x();
  const double lat = TileMath::clampLat(lonLat.y());

  switch (h)
  {
  case Handle::NW: west = lon; north = lat; break;
  case Handle::N:  north = lat; break;
  case Handle::NE: east = lon; north = lat; break;
  case Handle::E:  east = lon; break;
  case Handle::SE: east = lon; south = lat; break;
  case Handle::S:  south = lat; break;
  case Handle::SW: west = lon; south = lat; break;
  case Handle::W:  west = lon; break;
  default: return;
  }

  constexpr double minSpan = 1e-6;
  if (std::abs(east - west) < minSpan)
  {
    if (h == Handle::W || h == Handle::NW || h == Handle::SW)
      west = east - minSpan;
    else
      east = west + minSpan;
  }
  if (std::abs(north - south) < minSpan)
  {
    if (h == Handle::N || h == Handle::NW || h == Handle::NE)
      north = south + minSpan;
    else
      south = north - minSpan;
  }

  m_selectionLonLat = QRectF(QPointF(qMin(west, east), qMax(north, south)),
                 QPointF(qMax(west, east), qMin(north, south)));
  m_hasSelection = true;
  emit selectionChanged(m_selectionLonLat);
}

void MapWidget::applySelectionMove(const QPointF &deltaLonLat)
{
  if (!m_hasSelection)
    return;
  m_selectionLonLat.translate(deltaLonLat.x(), deltaLonLat.y());
  // Clamp latitudes into Web Mercator range.
  const double h = m_selectionLonLat.top() - m_selectionLonLat.bottom();
  double north = TileMath::clampLat(m_selectionLonLat.top());
  double south = north - h;
  if (south < -85.05112878)
  {
    south = -85.05112878;
    north = south + h;
  }
  m_selectionLonLat.setTop(north);
  m_selectionLonLat.setBottom(south);
  emit selectionChanged(m_selectionLonLat);
}

void MapWidget::drawSelection(QPainter &p) const
{
  QRect selScreen = selectionScreenRect();
  // Live square constraint while creating with Ctrl.
  if (m_dragMode == DragMode::Select && (QGuiApplication::keyboardModifiers() & Qt::ControlModifier))
  {
    const QPoint a = m_selectStart;
    const QPoint b = m_selectCurrent;
    const int side = qMax(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
    const int sx = (b.x() >= a.x()) ? 1 : -1;
    const int sy = (b.y() >= a.y()) ? 1 : -1;
    selScreen = QRect(a, QPoint(a.x() + sx * side, a.y() + sy * side)).normalized();
  }

  if (selScreen.isNull() || !selScreen.isValid())
    return;

  p.setPen(QPen(QColor(220, 20, 20), 4, Qt::SolidLine));
  p.setBrush(QColor(220, 20, 20, 55));
  p.drawRect(selScreen);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(QColor(255, 255, 255, 180), 1, Qt::SolidLine));
  p.drawRect(selScreen.adjusted(-1, -1, 1, 1));

  // Center point highlight.
  const QPoint c = selScreen.center();
  p.setPen(QPen(Qt::white, 1));
  p.setBrush(QColor(255, 220, 40));
  p.drawEllipse(c, 5, 5);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(QColor(220, 20, 20), 1));
  p.drawLine(c.x() - 8, c.y(), c.x() + 8, c.y());
  p.drawLine(c.x(), c.y() - 8, c.x(), c.y() + 8);

  if (m_showExtentLabel)
    drawExtentLabel(p, selScreen);

  if (m_hasSelection && m_dragMode != DragMode::Select)
  {
    static const Handle all[] = {
      Handle::NW, Handle::N, Handle::NE, Handle::E,
      Handle::SE, Handle::S, Handle::SW, Handle::W
    };
    for (Handle h : all)
    {
      const QRect hr = handleRect(h, selScreen);
      const bool hot = (h == m_activeHandle || h == m_hoverHandle);
      p.setPen(QPen(QColor(255, 255, 255), 1));
      p.setBrush(hot ? QColor(255, 80, 80) : QColor(220, 20, 20));
      p.drawRect(hr);
    }
  }
}

void MapWidget::drawExtentLabel(QPainter &p, const QRect &selScreen) const
{
  // Prefer committed geographic selection; while creating, derive from screen rect.
  QRectF lonLat;
  if (m_hasSelection && m_dragMode != DragMode::Select)
  {
    lonLat = m_selectionLonLat;
  }
  else
  {
    const QPointF a = screenToLonLat(selScreen.topLeft());
    const QPointF b = screenToLonLat(selScreen.bottomRight());
    lonLat = QRectF(QPointF(qMin(a.x(), b.x()), qMax(a.y(), b.y())),
            QPointF(qMax(a.x(), b.x()), qMin(a.y(), b.y())));
  }
  if (!TileMath::isValidLonLatRect(lonLat))
    return;

  const TileMath::ExtentMeters ext = TileMath::extentMeters(lonLat);
  const QString text = formatExtentKm(ext.widthM, ext.heightM);

  QFont font = p.font();
  font.setBold(true);
  font.setPointSize(9);
  p.setFont(font);
  const QFontMetrics fm(font);
  const QSize ts = fm.size(0, text);
  const int pad = 5;
  QRect box(0, 0, ts.width() + pad * 2, ts.height() + pad);
  box.moveCenter(QPoint(selScreen.center().x(), selScreen.top() - box.height() / 2 - 6));
  if (box.top() < 2)
    box.moveTop(selScreen.top() + 8);
  if (box.left() < 2)
    box.moveLeft(2);
  if (box.right() > width() - 2)
    box.moveRight(width() - 2);

  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 170));
  p.drawRoundedRect(box, 3, 3);
  p.setPen(QColor(255, 230, 180));
  p.drawText(box, Qt::AlignCenter, text);
}

void MapWidget::drawUtmOverlay(QPainter &p) const
{
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  const QPen zonePen(QColor(255, 210, 40, 200), 1.5, Qt::DashLine);
  const QPen equatorPen(QColor(255, 140, 40, 220), 2.0, Qt::SolidLine);
  p.setBrush(Qt::NoBrush);

  for (int zone = 0; zone <= 60; ++zone)
  {
    const double lon = -180.0 + 6.0 * zone;
    const QPointF a = worldToScreen(TileMath::lonLatToWorld(lon, 85.0, m_zoom));
    const QPointF b = worldToScreen(TileMath::lonLatToWorld(lon, -85.0, m_zoom));
    if ((a.x() < -40 && b.x() < -40) || (a.x() > width() + 40 && b.x() > width() + 40))
      continue;
    p.setPen(zonePen);
    p.drawLine(a, b);
  }
 
 {
    const QPointF a = worldToScreen(TileMath::lonLatToWorld(-180.0, 0.0, m_zoom));
    const QPointF b = worldToScreen(TileMath::lonLatToWorld(180.0, 0.0, m_zoom));
    p.setPen(equatorPen);
    p.drawLine(a, b);
  }
  if (m_zoom >= 2)
  {
    QFont font = p.font();
    font.setBold(true);
    font.setPointSizeF(qMax(8.0, font.pointSizeF()));
    p.setFont(font);
    for (int zone = 1; zone <= 60; ++zone)
    {
      const double lon = -180.0 + 6.0 * (zone - 1) + 3.0;
      for (double lat : {30.0, -30.0})
      {
        const QPointF screen = worldToScreen(TileMath::lonLatToWorld(lon, lat, m_zoom));
        if (screen.x() < -20 || screen.x() > width() + 20 || screen.y() < -20 || screen.y() > height() + 20)
          continue;
        const QString label = QStringLiteral("%1%2").arg(zone).arg(lat >= 0 ? QLatin1Char('N') : QLatin1Char('S'));
        const QFontMetrics fm(font);
        QRect box = fm.boundingRect(label).adjusted(-4, -2, 4, 2);
        box.moveCenter(screen.toPoint());
        p.fillRect(box, QColor(0, 0, 0, 150));
        p.setPen(QColor(255, 230, 80));
        p.drawText(box, Qt::AlignCenter, label);
      }
    }
  }
  p.restore();
}

void MapWidget::drawUtmZoneEdgeLabel(QPainter &p) const
{
  // Prominent zone for selection center (else view center) — top edge of map.
  const QString label = QStringLiteral("%1%2")
                          .arg(m_focusUtmZone)
                          .arg(m_focusUtmNorthern ? QLatin1Char('N') : QLatin1Char('S'));
  QFont font = p.font();
  font.setBold(true);
  font.setPointSizeF(qMax(11.0, font.pointSizeF() + 2.0));
  p.setFont(font);
  const QFontMetrics fm(font);
  const int padX = 10;
  const int padY = 6;
  const QSize textSize = fm.size(0, label);
  QRect box(0, 0, textSize.width() + 2 * padX, textSize.height() + 2 * padY);
  box.moveCenter(QPoint(width() / 2, 0));
  box.moveTop(36); // below help strip / projection badge
  if (box.right() > width() - 8)
  {
    box.moveRight(width() - 8);
  }
  if (box.left() < 8)
  {
    box.moveLeft(8);
  }
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 175));
  p.drawRoundedRect(box, 4, 4);
  p.setPen(QColor(255, 220, 80));
  p.drawText(box, Qt::AlignCenter, label);
}

void MapWidget::drawUtmFocusGrid(QPainter &p) const
{
  // Practical UTM view: denser easting/northing lines for the focus zone, still under Web Mercator tiles.
  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  const double lon0 = -183.0 + 6.0 * m_focusUtmZone;
  const double lon1 = lon0 + 6.0;
  const double latMin = m_focusUtmNorthern ? 0.0 : -80.0;
  const double latMax = m_focusUtmNorthern ? 84.0 : 0.0;

  // Zone fill hint
 
 {
    const QPointF tl = worldToScreen(TileMath::lonLatToWorld(lon0, latMax, m_zoom));
    const QPointF br = worldToScreen(TileMath::lonLatToWorld(lon1, latMin, m_zoom));
    QRectF r(tl, br);
    p.setPen(QPen(QColor(255, 200, 60, 180), 2));
    p.setBrush(QColor(255, 200, 60, 25));
    p.drawRect(r.normalized());
  }

  // Approximate 100 km grid via sampling UTM along mid-latitude.
  const double midLat = m_focusUtmNorthern ? 45.0 : -45.0;
  p.setPen(QPen(QColor(100, 200, 255, 120), 1, Qt::DotLine));
  for (int e = 100000; e <= 900000; e += 100000)
  {
    // Find lon in zone with this easting at midLat by binary search.
    double lo = lon0, hi = lon1;
    for (int i = 0; i < 24; ++i)
    {
      const double mid = 0.5 * (lo + hi);
      const auto u = GeoCoords::wgs84ToUtm(mid, midLat);
      if (u.easting < e)
        lo = mid;
      else
        hi = mid;
    }
    const double lon = 0.5 * (lo + hi);
    const QPointF a = worldToScreen(TileMath::lonLatToWorld(lon, latMax, m_zoom));
    const QPointF b = worldToScreen(TileMath::lonLatToWorld(lon, latMin, m_zoom));
    p.drawLine(a, b);
  }

  p.setPen(QColor(255, 230, 120));
  QFont f = p.font();
  f.setBold(true);
  p.setFont(f);
  const QString label = QStringLiteral("UTM %1%2 focus")
                .arg(m_focusUtmZone)
                .arg(m_focusUtmNorthern ? QLatin1Char('N') : QLatin1Char('S'));
  p.drawText(16, height() - 40, label);
  p.restore();
}

QPointF MapWidget::screenToWorld(const QPoint &screen) const
{
  const QPointF centerWorld = TileMath::lonLatToWorld(m_centerLonLat.x(), m_centerLonLat.y(), m_zoom);
  return QPointF(centerWorld.x() + (screen.x() - width() / 2.0),
           centerWorld.y() + (screen.y() - height() / 2.0));
}

QPointF MapWidget::worldToScreen(const QPointF &world) const
{
  const QPointF centerWorld = TileMath::lonLatToWorld(m_centerLonLat.x(), m_centerLonLat.y(), m_zoom);
  return QPointF(width() / 2.0 + (world.x() - centerWorld.x()),
           height() / 2.0 + (world.y() - centerWorld.y()));
}

QPointF MapWidget::screenToLonLat(const QPoint &screen) const
{
  return TileMath::worldToLonLat(screenToWorld(screen), m_zoom);
}

QString MapWidget::tileKey(const QString &basemapId, int z, int x, int y)
{
  return QStringLiteral("%1|%2/%3/%4").arg(basemapId).arg(z).arg(x).arg(y);
}

void MapWidget::fetchTile(const QString &basemapId, int z, int x, int y)
{
  if (!Basemap::canFetchTiles(basemapId))
  {
    return;
  }

  const QString key = tileKey(basemapId, z, x, y);
  if (m_tiles.contains(key) || m_inflight.contains(key))
  {
    return;
  }

  const QString urlStr = Basemap::tileUrl(basemapId, z, x, y);
  if (urlStr.isEmpty())
  {
    return;
  }

  m_inflight.insert(key);
  const QUrl url(urlStr);
  QNetworkRequest req(url);
  req.setHeader(QNetworkRequest::UserAgentHeader, Basemap::userAgent());
  req.setRawHeader("Accept", "image/avif,image/webp,image/apng,image/*,*/*;q=0.8");
  req.setAttribute(QNetworkRequest::User, key);
  req.setAttribute(static_cast<QNetworkRequest::Attribute>(QNetworkRequest::User + 1), basemapId);

  QNetworkReply *reply = m_nam.get(req);
  connect(reply, &QNetworkReply::finished, this, [this, reply]()
  {
    const QString key = reply->request().attribute(QNetworkRequest::User).toString();
    const QString basemapId =
      reply->request().attribute(static_cast<QNetworkRequest::Attribute>(QNetworkRequest::User + 1)).toString();
    m_inflight.remove(key);
    if (reply->error() == QNetworkReply::NoError)
    {
      QImage img;
      if (img.loadFromData(reply->readAll()))
      {
        m_tiles.insert(key, Basemap::prepareTileImage(basemapId, img));
        update();
      }
    }
    reply->deleteLater();
  });
}

void MapWidget::requestVisibleTiles()
{
  const int n = 1 << m_zoom;
  const QPointF tlWorld = screenToWorld(QPoint(0, 0));
  const QPointF brWorld = screenToWorld(QPoint(width(), height()));

  int x0 = static_cast<int>(std::floor(tlWorld.x() / TileMath::kTileSize));
  int y0 = static_cast<int>(std::floor(tlWorld.y() / TileMath::kTileSize));
  int x1 = static_cast<int>(std::floor(brWorld.x() / TileMath::kTileSize));
  int y1 = static_cast<int>(std::floor(brWorld.y() / TileMath::kTileSize));

  x0 = qBound(0, x0, n - 1);
  x1 = qBound(0, x1, n - 1);
  y0 = qBound(0, y0, n - 1);
  y1 = qBound(0, y1, n - 1);

  bool any = false;
  for (const BasemapLayer &layer : m_layers)
  {
    if (!layer.visible || !Basemap::canFetchTiles(layer.id))
    {
      continue;
    }
    any = true;
    for (int x = x0; x <= x1; ++x)
    {
      for (int y = y0; y <= y1; ++y)
      {
        fetchTile(layer.id, m_zoom, x, y);
      }
    }
  }
  if (!any)
  {
    update();
  }
}

void MapWidget::ensureFileLayerCache(const BasemapLayer &layer) const
{
  if (!Basemap::isFileLayer(layer.id))
  {
    return;
  }
  FileLayerCache &cache = m_fileCache[layer.id];
  const QString path = !layer.filePath.isEmpty() ? layer.filePath : Basemap::filePathFromId(layer.id);
  if (cache.attempted && cache.path == path)
  {
    return;
  }
  cache = FileLayerCache{};
  cache.path = path;
  cache.attempted = true;
  const MapPreparationCore::LocalRasterInfo info = MapPreparationCore::LocalRaster::probe(path);
  if (info.hasWgs84Bounds)
  {
    cache.wgs84Bounds = info.wgs84Bounds;
    cache.hasBounds = true;
  }
  QString err;
  cache.image = MapPreparationCore::LocalRaster::loadDisplayImage(path, 4096, &err);
}

void MapWidget::drawFileLayer(QPainter &p, const BasemapLayer &layer) const
{
  ensureFileLayerCache(layer);
  const FileLayerCache cache = m_fileCache.value(layer.id);
  if (cache.image.isNull() || !cache.hasBounds)
  {
    return;
  }
  const QRectF r = cache.wgs84Bounds;
  const QPointF topLeftWorld = TileMath::lonLatToWorld(r.left(), r.top(), m_zoom);
  const QPointF bottomRightWorld = TileMath::lonLatToWorld(r.right(), r.bottom(), m_zoom);
  const QPointF topLeftScreen = worldToScreen(topLeftWorld);
  const QPointF bottomRightScreen = worldToScreen(bottomRightWorld);
  const QRectF target(topLeftScreen, bottomRightScreen);
  if (!target.isValid() || target.width() < 1.0 || target.height() < 1.0)
  {
    return;
  }
  p.drawImage(target, cache.image);
}

void MapWidget::drawBasemapLayers(QPainter &p) const
{
  const int n = 1 << m_zoom;
  const QPointF tlWorld = screenToWorld(QPoint(0, 0));
  const QPointF brWorld = screenToWorld(QPoint(width(), height()));
  int x0 = static_cast<int>(std::floor(tlWorld.x() / TileMath::kTileSize));
  int y0 = static_cast<int>(std::floor(tlWorld.y() / TileMath::kTileSize));
  int x1 = static_cast<int>(std::floor(brWorld.x() / TileMath::kTileSize));
  int y1 = static_cast<int>(std::floor(brWorld.y() / TileMath::kTileSize));
  x0 = qBound(0, x0 - 1, n - 1);
  x1 = qBound(0, x1 + 1, n - 1);
  y0 = qBound(0, y0 - 1, n - 1);
  y1 = qBound(0, y1 + 1, n - 1);

  // Draw bottom→top (list is top-first).
  for (int i = m_layers.size() - 1; i >= 0; --i)
  {
    const BasemapLayer &layer = m_layers.at(i);
    if (!layer.visible || !Basemap::isSupported(layer.id))
    {
      continue;
    }
    p.save();
    p.setOpacity(layer.opacity);
    if (Basemap::isFileLayer(layer.id))
    {
      drawFileLayer(p, layer);
      p.restore();
      continue;
    }
    for (int x = x0; x <= x1; ++x)
    {
      for (int y = y0; y <= y1; ++y)
      {
        const QString key = tileKey(layer.id, m_zoom, x, y);
        const QPointF topLeftScreen = worldToScreen(QPointF(x * TileMath::kTileSize, y * TileMath::kTileSize));
        const QRect target(qRound(topLeftScreen.x()), qRound(topLeftScreen.y()),
                   TileMath::kTileSize, TileMath::kTileSize);
        if (m_tiles.contains(key))
        {
          p.drawImage(target, m_tiles.value(key));
        }
        else if (i == m_layers.size() - 1 || layer.opacity >= 0.99)
        {
          // Placeholder only under the bottom-most paint pass / opaque layer.
          p.fillRect(target, QColor(45, 55, 65));
        }
      }
    }
    p.restore();
  }
}

void MapWidget::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.fillRect(rect(), QColor(30, 40, 50));

  drawBasemapLayers(p);

  if (m_projectionMode == ProjectionMode::UtmFocus)
  {
    drawUtmFocusGrid(p);
  }
  if (m_showUtmZones)
  {
    drawUtmOverlay(p);
  }

  drawSelection(p);
  drawProjectionBadge(p);
  drawUtmZoneEdgeLabel(p);
  drawScaleBar(p);
  drawMouseHud(p);

  p.setPen(QColor(220, 220, 220));
  p.drawText(8, 18,
         tr("2×click start→move→2×click finish  |  LMB/Space/MMB/RMB pan  |  Handles move  |  Ctrl square  |  Esc  |  z%1")
           .arg(m_zoom));

  const QString activeId = basemapId();
  if (Basemap::isSupported(activeId))
  {
    p.setPen(QColor(240, 240, 240));
    const QString attr = Basemap::attribution(activeId);
    const QFontMetrics fm(p.font());
    const int w = fm.horizontalAdvance(attr) + 12;
    const QRect attrRect(8, height() - 24, qMin(w, width() - 16), 18);
    p.fillRect(attrRect.adjusted(-4, -2, 4, 2), QColor(0, 0, 0, 140));
    p.drawText(attrRect, Qt::AlignLeft | Qt::AlignVCenter, attr);
  }
}

void MapWidget::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  requestVisibleTiles();
}

void MapWidget::wheelEvent(QWheelEvent *event)
{
  const QPointF before = screenToLonLat(event->position().toPoint());
  const int oldZoom = m_zoom;
  if (event->angleDelta().y() > 0)
    m_zoom = qMin(basemapMaxZoom(), m_zoom + 1);
  else
    m_zoom = qMax(basemapMinZoom(), m_zoom - 1);
  if (m_zoom == oldZoom)
  {
    event->accept();
    return;
  }

  const QPointF afterWorld = TileMath::lonLatToWorld(before.x(), before.y(), m_zoom);
  const QPointF screen = event->position();
  const QPointF newCenterWorld(afterWorld.x() - (screen.x() - width() / 2.0),
                 afterWorld.y() - (screen.y() - height() / 2.0));
  m_centerLonLat = TileMath::worldToLonLat(newCenterWorld, m_zoom);
  m_centerLonLat.setY(TileMath::clampLat(m_centerLonLat.y()));

  m_tiles.clear();
  m_inflight.clear();
  updateFocusUtmFromView();
  if (m_projectionMode == ProjectionMode::UtmFocus)
    emit projectionChanged();
  emit zoomChanged(m_zoom);
  emit viewChanged();
  requestVisibleTiles();
  update();
  event->accept();
}

void MapWidget::keyPressEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Escape && m_dragMode == DragMode::Select)
  {
    cancelSelect();
    event->accept();
    return;
  }
  if (event->key() == Qt::Key_Space && !event->isAutoRepeat())
  {
    m_spaceDown = true;
    if (m_dragMode == DragMode::None)
    {
      setCursor(Qt::OpenHandCursor);
    }
    event->accept();
    return;
  }
  QWidget::keyPressEvent(event);
}

void MapWidget::keyReleaseEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Space && !event->isAutoRepeat())
  {
    m_spaceDown = false;
    if (m_dragMode == DragMode::None)
    {
      const Handle hover = hitTestHandle(mapFromGlobal(QCursor::pos()));
      if (hover != Handle::None)
        setCursor(cursorForHandle(hover));
      else if (hitTestSelectionBody(mapFromGlobal(QCursor::pos())))
        setCursor(Qt::SizeAllCursor);
      else
        setCursor(Qt::CrossCursor);
    }
    event->accept();
    return;
  }
  QWidget::keyReleaseEvent(event);
}

void MapWidget::beginSelectAt(const QPoint &pos)
{
  m_dragMode = DragMode::Select;
  m_activeHandle = Handle::None;
  m_selectStart = pos;
  m_selectCurrent = pos;
  setCursor(Qt::CrossCursor);
  update();
}

void MapWidget::cancelSelect()
{
  if (m_dragMode != DragMode::Select)
  {
    return;
  }
  m_dragMode = DragMode::None;
  m_activeHandle = Handle::None;
  setCursor(Qt::CrossCursor);
  update();
}

void MapWidget::commitSelectAt(const QPoint &pos, bool square)
{
  m_selectCurrent = pos;
  QRect screenRect = QRect(m_selectStart, m_selectCurrent).normalized();
  if (square)
  {
    const QPoint a = m_selectStart;
    const QPoint b = m_selectCurrent;
    const int side = qMax(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
    const int sx = (b.x() >= a.x()) ? 1 : -1;
    const int sy = (b.y() >= a.y()) ? 1 : -1;
    screenRect = QRect(a, QPoint(a.x() + sx * side, a.y() + sy * side)).normalized();
  }
  if (screenRect.width() >= 4 && screenRect.height() >= 4)
  {
    const QPointF a = screenToLonLat(screenRect.topLeft());
    const QPointF b = screenToLonLat(screenRect.bottomRight());
    m_selectionLonLat = QRectF(QPointF(qMin(a.x(), b.x()), qMax(a.y(), b.y())),
                   QPointF(qMax(a.x(), b.x()), qMin(a.y(), b.y())));
    m_hasSelection = true;
    updateFocusUtmFromView();
    emit selectionChanged(m_selectionLonLat);
    emit selectionCommitted(m_selectionLonLat);
    if (m_projectionMode == ProjectionMode::UtmFocus)
    {
      emit projectionChanged();
    }
  }
  else
  {
    m_hasSelection = false;
    m_selectionLonLat = QRectF();
    emit selectionChanged(QRectF());
  }
  m_dragMode = DragMode::None;
  m_activeHandle = Handle::None;
  setCursor(hitTestSelectionBody(pos) ? Qt::SizeAllCursor : Qt::CrossCursor);
  update();
}

void MapWidget::mousePressEvent(QMouseEvent *event)
{
  m_lastMousePos = event->pos();
  m_mouseOnMap = true;
  m_mouseLonLat = screenToLonLat(event->pos());

  // While rubber-banding, ignore press (size follows mouse move; finish on 2nd double-click).
  if (m_dragMode == DragMode::Select)
  {
    event->accept();
    return;
  }

  // Pan: middle, right, Space+left, or plain left on empty map (not handle/body).
  const bool panGesture = (event->button() == Qt::MiddleButton)
              || (event->button() == Qt::RightButton)
              || (event->button() == Qt::LeftButton && m_spaceDown);

  if (event->button() == Qt::LeftButton && !m_spaceDown)
  {
    const Handle h = hitTestHandle(event->pos());
    if (h != Handle::None)
    {
      m_dragMode = DragMode::Resize;
      m_activeHandle = h;
      setCursor(cursorForHandle(h));
      return;
    }
    if (hitTestSelectionBody(event->pos()))
    {
      m_dragMode = DragMode::Move;
      m_moveLastLonLat = m_mouseLonLat;
      setCursor(Qt::SizeAllCursor);
      return;
    }
    // Empty map: left-drag pans (selection still starts via double-click).
    m_dragMode = DragMode::Pan;
    m_activeHandle = Handle::None;
    setCursor(Qt::ClosedHandCursor);
    return;
  }

  if (panGesture)
  {
    m_dragMode = DragMode::Pan;
    m_activeHandle = Handle::None;
    setCursor(Qt::ClosedHandCursor);
  }
}

void MapWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
  m_lastMousePos = event->pos();
  m_mouseOnMap = true;
  m_mouseLonLat = screenToLonLat(event->pos());

  if (event->button() != Qt::LeftButton || m_spaceDown)
  {
    QWidget::mouseDoubleClickEvent(event);
    return;
  }

  // Second double-click commits rubber-band (no button-drag required).
  if (m_dragMode == DragMode::Select)
  {
    commitSelectAt(event->pos(), event->modifiers() & Qt::ControlModifier);
    event->accept();
    return;
  }

  if (hitTestHandle(event->pos()) == Handle::None && !hitTestSelectionBody(event->pos()))
  {
    beginSelectAt(event->pos());
    event->accept();
    return;
  }
  QWidget::mouseDoubleClickEvent(event);
}

void MapWidget::mouseMoveEvent(QMouseEvent *event)
{
  m_mouseOnMap = true;
  m_mouseLonLat = screenToLonLat(event->pos());
  const bool square = (event->modifiers() & Qt::ControlModifier);

  if (m_dragMode == DragMode::Resize && m_activeHandle != Handle::None)
  {
    applyHandleDrag(m_activeHandle, m_mouseLonLat, square);
    updateFocusUtmFromView();
    update();
    return;
  }

  if (m_dragMode == DragMode::Move)
  {
    const QPointF delta(m_mouseLonLat.x() - m_moveLastLonLat.x(),
              m_mouseLonLat.y() - m_moveLastLonLat.y());
    m_moveLastLonLat = m_mouseLonLat;
    applySelectionMove(delta);
    updateFocusUtmFromView();
    update();
    return;
  }

  if (m_dragMode == DragMode::Pan)
  {
    const QPoint delta = event->pos() - m_lastMousePos;
    m_lastMousePos = event->pos();
    const QPointF centerWorld = TileMath::lonLatToWorld(m_centerLonLat.x(), m_centerLonLat.y(), m_zoom);
    const QPointF newCenterWorld = centerWorld - QPointF(delta.x(), delta.y());
    m_centerLonLat = TileMath::worldToLonLat(newCenterWorld, m_zoom);
    m_centerLonLat.setY(TileMath::clampLat(m_centerLonLat.y()));
    updateFocusUtmFromView();
    if (m_projectionMode == ProjectionMode::UtmFocus)
      emit projectionChanged();
    requestVisibleTiles();
    update();
    return;
  }

  if (m_dragMode == DragMode::Select)
  {
    m_selectCurrent = event->pos();
    update();
    return;
  }

  const Handle hover = hitTestHandle(event->pos());
  if (hover != m_hoverHandle)
  {
    m_hoverHandle = hover;
    if (m_spaceDown)
      setCursor(Qt::OpenHandCursor);
    else if (hover != Handle::None)
      setCursor(cursorForHandle(hover));
    else if (hitTestSelectionBody(event->pos()))
      setCursor(Qt::SizeAllCursor);
    else
      setCursor(Qt::CrossCursor);
  }
  else if (hover == Handle::None && m_dragMode == DragMode::None)
  {
    if (m_spaceDown)
      setCursor(Qt::OpenHandCursor);
    else
      setCursor(hitTestSelectionBody(event->pos()) ? Qt::SizeAllCursor : Qt::CrossCursor);
  }
  update();
}

void MapWidget::leaveEvent(QEvent *event)
{
  QWidget::leaveEvent(event);
  m_mouseOnMap = false;
  m_hoverHandle = Handle::None;
  update();
}

void MapWidget::mouseReleaseEvent(QMouseEvent *event)
{
  if (m_dragMode == DragMode::Resize && event->button() == Qt::LeftButton)
  {
    m_dragMode = DragMode::None;
    m_activeHandle = Handle::None;
    m_hoverHandle = hitTestHandle(event->pos());
    setCursor(m_hoverHandle == Handle::None
            ? (hitTestSelectionBody(event->pos()) ? Qt::SizeAllCursor : Qt::OpenHandCursor)
            : cursorForHandle(m_hoverHandle));
    update();
    return;
  }

  if (m_dragMode == DragMode::Move && event->button() == Qt::LeftButton)
  {
    m_dragMode = DragMode::None;
    setCursor(hitTestSelectionBody(event->pos()) ? Qt::SizeAllCursor : Qt::OpenHandCursor);
    update();
    return;
  }

  // Select mode finishes on second double-click, not mouse release.
  if (m_dragMode == DragMode::Select)
  {
    event->accept();
    return;
  }

  const bool wasPan = (m_dragMode == DragMode::Pan);
  m_dragMode = DragMode::None;
  m_activeHandle = Handle::None;
  if (wasPan)
  {
    emit viewChanged();
  }
  if (m_spaceDown)
  {
    setCursor(Qt::OpenHandCursor);
  }
  else if (hitTestHandle(event->pos()) != Handle::None)
  {
    setCursor(cursorForHandle(hitTestHandle(event->pos())));
  }
  else if (hitTestSelectionBody(event->pos()))
  {
    setCursor(Qt::SizeAllCursor);
  }
  else
  {
    setCursor(Qt::CrossCursor);
  }
  update();
}
