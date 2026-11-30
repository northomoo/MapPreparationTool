#include <MapPreparationUi/UtmMapWidget.h>

#include <MapPreparationCore/Basemap.h>
#include <MapPreparationCore/GeoCoords.h>
#include <MapPreparationCore/TileMath.h>
#include <MapPreparationCore/UtmBasemapEngine.h>

#include <QColor>
#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QResizeEvent>
#include <QWheelEvent>
#include <cmath>

using MapPreparationCore::UtmBasemapEngine;
using MapPreparationCore::UtmRenderRequest;

UtmMapWidget::UtmMapWidget(QWidget *parent)
  : QWidget(parent)
  , m_engine(new UtmBasemapEngine(this))
{
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  setMinimumSize(400, 300);
  setCursor(Qt::OpenHandCursor);

  m_layers = {
    {QStringLiteral("osm"), true, 1.0},
    {QStringLiteral("esri"), false, 1.0},
    {QStringLiteral("google_sat"), false, 1.0},
    {QStringLiteral("google_terrain"), false, 1.0},
  };

  m_debounce.setSingleShot(true);
  m_debounce.setInterval(180);
  connect(&m_debounce, &QTimer::timeout, this, &UtmMapWidget::startLayerStackRender);

  connect(m_engine, &UtmBasemapEngine::renderFinished, this, &UtmMapWidget::onLayerFinished);
  connect(m_engine, &UtmBasemapEngine::renderFailed, this, &UtmMapWidget::onLayerFailed);
  connect(m_engine, &UtmBasemapEngine::renderProgress, this, &UtmMapWidget::statusMessage);
}

int UtmMapWidget::utmEpsg() const
{
  return GeoCoords::utmEpsg(m_zone, m_northern);
}

void UtmMapWidget::setUtmCrs(int zone, bool northern)
{
  zone = qBound(1, zone, 60);
  if (zone == m_zone && northern == m_northern)
  {
    return;
  }
  m_zone = zone;
  m_northern = northern;
  m_warped = QImage();
  emit crsChanged();
  scheduleRender();
  update();
}

void UtmMapWidget::setLayers(const QVector<BasemapLayer> &layers)
{
  m_layers = layers;
  scheduleRender();
}

void UtmMapWidget::setSelectionLonLat(const QRectF &lonLatRect)
{
  const QRectF r = TileMath::normalizeLonLatRect(lonLatRect);
  if (!TileMath::isValidLonLatRect(r))
  {
    clearSelection();
    return;
  }
  m_selectionLonLat = r;
  m_hasSelection = true;
  update();
}

void UtmMapWidget::clearSelection()
{
  if (!m_hasSelection)
  {
    return;
  }
  m_hasSelection = false;
  m_selectionLonLat = QRectF();
  update();
}

UtmMapWidget::UtmRect UtmMapWidget::projectLonLatRect(const QRectF &lonLatRect) const
{
  UtmRect out;
  const QRectF r = TileMath::normalizeLonLatRect(lonLatRect);
  if (!TileMath::isValidLonLatRect(r))
  {
    return out;
  }
  const GeoCoords::Utm c0 = GeoCoords::wgs84ToUtmForced(r.left(), r.top(), m_zone, m_northern);
  const GeoCoords::Utm c1 = GeoCoords::wgs84ToUtmForced(r.right(), r.top(), m_zone, m_northern);
  const GeoCoords::Utm c2 = GeoCoords::wgs84ToUtmForced(r.left(), r.bottom(), m_zone, m_northern);
  const GeoCoords::Utm c3 = GeoCoords::wgs84ToUtmForced(r.right(), r.bottom(), m_zone, m_northern);
  if (!c0.valid || !c1.valid || !c2.valid || !c3.valid)
  {
    return out;
  }
  out.westE = qMin(qMin(c0.easting, c1.easting), qMin(c2.easting, c3.easting));
  out.eastE = qMax(qMax(c0.easting, c1.easting), qMax(c2.easting, c3.easting));
  out.southN = qMin(qMin(c0.northing, c1.northing), qMin(c2.northing, c3.northing));
  out.northN = qMax(qMax(c0.northing, c1.northing), qMax(c2.northing, c3.northing));
  out.valid = out.eastE > out.westE && out.northN > out.southN;
  return out;
}

void UtmMapWidget::fitSelection(const QRectF &lonLatRect, int marginPx)
{
  const UtmRect u = projectLonLatRect(lonLatRect);
  if (!u.valid || width() < 2 || height() < 2)
  {
    return;
  }
  m_centerE = 0.5 * (u.westE + u.eastE);
  m_centerN = 0.5 * (u.southN + u.northN);
  const double spanE = u.eastE - u.westE;
  const double spanN = u.northN - u.southN;
  const int availW = qMax(1, width() - 2 * marginPx);
  const int availH = qMax(1, height() - 2 * marginPx);
  const double mppW = spanE / static_cast<double>(availW);
  const double mppH = spanN / static_cast<double>(availH);
  m_metersPerPixel = qMax(0.5, qMax(mppW, mppH));
  scheduleRender();
  update();
}

void UtmMapWidget::configureForSelection(const QRectF &lonLatRect)
{
  const GeoCoords::SelectionZones zones = GeoCoords::zonesForRect(lonLatRect);
  if (zones.primaryEpsg <= 0)
  {
    emit statusMessage(tr("Selection outside UTM latitude range."));
    return;
  }
  m_zone = zones.primaryZone;
  m_northern = zones.primaryNorthern;
  setSelectionLonLat(lonLatRect);
  emit crsChanged();
  fitSelection(lonLatRect);
  emit statusMessage(tr("UTM view EPSG:%1 — warping Mercator tiles…").arg(utmEpsg()));
}

QString UtmMapWidget::statusText() const
{
  return QStringLiteral("Working CRS: EPSG:%1 (UTM %2%3) — basemap warped from Web Mercator")
    .arg(utmEpsg())
    .arg(m_zone)
    .arg(m_northern ? QLatin1Char('N') : QLatin1Char('S'));
}

QRectF UtmMapWidget::currentViewRect() const
{
  const double halfW = 0.5 * width() * m_metersPerPixel;
  const double halfH = 0.5 * height() * m_metersPerPixel;
  return QRectF(QPointF(m_centerE - halfW, m_centerN + halfH),
                QPointF(m_centerE + halfW, m_centerN - halfH));
}

QPointF UtmMapWidget::screenToUtm(const QPoint &screen) const
{
  const double e = m_centerE + (screen.x() - 0.5 * width()) * m_metersPerPixel;
  const double n = m_centerN - (screen.y() - 0.5 * height()) * m_metersPerPixel;
  return QPointF(e, n);
}

QPoint UtmMapWidget::utmToScreen(double easting, double northing) const
{
  const int x = static_cast<int>(std::lround((easting - m_centerE) / m_metersPerPixel + 0.5 * width()));
  const int y = static_cast<int>(std::lround((m_centerN - northing) / m_metersPerPixel + 0.5 * height()));
  return QPoint(x, y);
}

void UtmMapWidget::scheduleRender()
{
  if (width() < 2 || height() < 2)
  {
    return;
  }
  m_debounce.start();
}

void UtmMapWidget::startLayerStackRender()
{
  m_renderLayers.clear();
  // Paint bottom-first: reverse of list (list top = topmost).
  for (int i = m_layers.size() - 1; i >= 0; --i)
  {
    // File rasters are drawn on the Mercator tab; UTM warp still uses XYZ tiles only.
    if (m_layers[i].visible && Basemap::isSupported(m_layers[i].id)
        && Basemap::canFetchTiles(m_layers[i].id))
    {
      m_renderLayers.push_back(m_layers[i]);
    }
  }
  if (m_renderLayers.isEmpty())
  {
    m_warped = QImage();
    m_rendering = false;
    update();
    emit statusMessage(tr("No checked basemap for UTM warp."));
    return;
  }

  ++m_renderGeneration;
  m_layerIndex = 0;
  m_compositeInFlight = QImage(size(), QImage::Format_ARGB32_Premultiplied);
  m_compositeInFlight.fill(QColor(30, 40, 50));
  m_rendering = true;
  renderNextLayer();
}

void UtmMapWidget::renderNextLayer()
{
  if (m_layerIndex >= m_renderLayers.size())
  {
    m_warped = m_compositeInFlight.convertToFormat(QImage::Format_RGB888);
    m_warpedView = currentViewRect();
    m_rendering = false;
    update();
    emit statusMessage(tr("UTM basemap ready (EPSG:%1, %2 layer(s)).")
                         .arg(utmEpsg())
                         .arg(m_renderLayers.size()));
    return;
  }

  const BasemapLayer &layer = m_renderLayers[m_layerIndex];
  const QRectF view = currentViewRect();
  UtmRenderRequest req;
  req.generation = m_renderGeneration;
  req.zone = m_zone;
  req.northern = m_northern;
  req.westE = view.left();
  req.eastE = view.right();
  req.northN = view.top();
  req.southN = view.bottom();
  req.outWidth = width();
  req.outHeight = height();
  req.basemapId = layer.id;
  req.opacity = layer.opacity;
  m_engine->requestRender(req);
}

void UtmMapWidget::onLayerFinished(const QImage &image, const UtmRenderRequest &req)
{
  if (req.generation != m_renderGeneration)
  {
    return;
  }
  QPainter p(&m_compositeInFlight);
  p.setCompositionMode(QPainter::CompositionMode_SourceOver);
  if (req.opacity >= 0.999)
  {
    p.drawImage(0, 0, image);
  }
  else
  {
    p.setOpacity(req.opacity);
    p.drawImage(0, 0, image);
  }
  p.end();
  ++m_layerIndex;
  renderNextLayer();
}

void UtmMapWidget::onLayerFailed(const QString &error, const UtmRenderRequest &req)
{
  if (req.generation != m_renderGeneration)
  {
    return;
  }
  emit statusMessage(error);
  // Skip failed layer; continue stack.
  ++m_layerIndex;
  renderNextLayer();
}

QRect UtmMapWidget::selectionScreenRect() const
{
  if (!m_hasSelection)
  {
    return QRect();
  }
  const UtmRect u = projectLonLatRect(m_selectionLonLat);
  if (!u.valid)
  {
    return QRect();
  }
  const QPoint tl = utmToScreen(u.westE, u.northN);
  const QPoint br = utmToScreen(u.eastE, u.southN);
  return QRect(tl, br).normalized();
}

void UtmMapWidget::drawBasemap(QPainter &p) const
{
  if (m_warped.isNull())
  {
    p.fillRect(rect(), QColor(30, 40, 50));
    return;
  }
  // If camera moved since last warp, approximate by affine place of cached patch.
  if (m_warpedView.width() > 0 && m_warpedView.height() != 0)
  {
    const QPoint tl = utmToScreen(m_warpedView.left(), m_warpedView.top());
    const QPoint br = utmToScreen(m_warpedView.right(), m_warpedView.bottom());
    const QRect dest(tl, br);
    p.drawImage(dest, m_warped);
  }
  else
  {
    p.drawImage(0, 0, m_warped);
  }
}

void UtmMapWidget::drawGrid(QPainter &p) const
{
  // Light kilometer grid in UTM meters.
  const QRectF view = currentViewRect();
  double step = 1000.0;
  const double span = qMax(view.width(), std::abs(view.height()));
  if (span > 50000)
  {
    step = 10000.0;
  }
  else if (span > 15000)
  {
    step = 5000.0;
  }
  else if (span < 3000)
  {
    step = 500.0;
  }

  p.setPen(QPen(QColor(255, 255, 255, 40), 1));
  const double e0 = std::floor(view.left() / step) * step;
  const double n0 = std::floor(view.bottom() / step) * step;
  for (double e = e0; e <= view.right() + step; e += step)
  {
    const QPoint a = utmToScreen(e, view.bottom());
    const QPoint b = utmToScreen(e, view.top());
    p.drawLine(a, b);
  }
  for (double n = n0; n <= view.top() + step; n += step)
  {
    const QPoint a = utmToScreen(view.left(), n);
    const QPoint b = utmToScreen(view.right(), n);
    p.drawLine(a, b);
  }
}

void UtmMapWidget::drawSelection(QPainter &p) const
{
  const QRect sel = selectionScreenRect();
  if (!sel.isValid() || sel.width() < 2 || sel.height() < 2)
  {
    return;
  }
  p.setPen(QPen(QColor(255, 200, 40), 2));
  p.setBrush(QColor(255, 200, 40, 35));
  p.drawRect(sel);
}

void UtmMapWidget::drawHud(QPainter &p) const
{
  const QFontMetrics fm(font());
  const QString crs = QStringLiteral("EPSG:%1  UTM %2%3")
                        .arg(utmEpsg())
                        .arg(m_zone)
                        .arg(m_northern ? QLatin1Char('N') : QLatin1Char('S'));
  QString mouseLine = QStringLiteral("—");
  if (m_mouseOnMap)
  {
    mouseLine = QStringLiteral("%1 E  %2 N")
                  .arg(m_mouseUtm.x(), 0, 'f', 1)
                  .arg(m_mouseUtm.y(), 0, 'f', 1);
  }
  const QString scale = QStringLiteral("%1 m/px").arg(m_metersPerPixel, 0, 'f', 1);
  const QString state = m_rendering ? QStringLiteral("warping…") : QStringLiteral("ready");

  const int pad = 8;
  const int lineH = fm.height() + 2;
  const int boxW = qMax(fm.horizontalAdvance(crs),
                        qMax(fm.horizontalAdvance(mouseLine), fm.horizontalAdvance(scale)))
                   + 2 * pad;
  const int boxH = 3 * lineH + 2 * pad;
  const QRect box(8, 8, boxW, boxH);
  p.fillRect(box, QColor(0, 0, 0, 160));
  p.setPen(Qt::white);
  p.drawText(box.left() + pad, box.top() + pad + fm.ascent(), crs);
  p.drawText(box.left() + pad, box.top() + pad + lineH + fm.ascent(), mouseLine);
  p.drawText(box.left() + pad, box.top() + pad + 2 * lineH + fm.ascent(),
             QStringLiteral("%1  ·  %2").arg(scale, state));
}

void UtmMapWidget::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  drawBasemap(p);
  drawGrid(p);
  drawSelection(p);
  drawHud(p);
}

void UtmMapWidget::resizeEvent(QResizeEvent *event)
{
  QWidget::resizeEvent(event);
  scheduleRender();
}

void UtmMapWidget::wheelEvent(QWheelEvent *event)
{
  const QPointF before = screenToUtm(event->position().toPoint());
  const double factor = (event->angleDelta().y() > 0) ? (1.0 / 1.25) : 1.25;
  m_metersPerPixel = qBound(0.25, m_metersPerPixel * factor, 5000.0);
  const QPointF after = screenToUtm(event->position().toPoint());
  m_centerE += before.x() - after.x();
  m_centerN += before.y() - after.y();
  scheduleRender();
  update();
  event->accept();
}

void UtmMapWidget::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
  {
    m_panning = true;
    m_lastMousePos = event->pos();
    setCursor(Qt::ClosedHandCursor);
    event->accept();
    return;
  }
  QWidget::mousePressEvent(event);
}

void UtmMapWidget::mouseMoveEvent(QMouseEvent *event)
{
  m_mouseOnMap = true;
  m_mouseUtm = screenToUtm(event->pos());
  if (m_panning)
  {
    const QPoint delta = event->pos() - m_lastMousePos;
    m_lastMousePos = event->pos();
    m_centerE -= delta.x() * m_metersPerPixel;
    m_centerN += delta.y() * m_metersPerPixel;
    update();
  }
  else
  {
    update();
  }
  event->accept();
}

void UtmMapWidget::mouseReleaseEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton && m_panning)
  {
    m_panning = false;
    setCursor(Qt::OpenHandCursor);
    scheduleRender();
    event->accept();
    return;
  }
  QWidget::mouseReleaseEvent(event);
}

void UtmMapWidget::leaveEvent(QEvent *event)
{
  m_mouseOnMap = false;
  update();
  QWidget::leaveEvent(event);
}
