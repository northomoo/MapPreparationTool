#include "MapWidget.h"
#include "Basemap.h"
#include "GeoCoords.h"
#include "TileMath.h"

#include <QEvent>
#include <QFontMetrics>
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
    setCursor(Qt::OpenHandCursor);
}

QRectF MapWidget::selectionLonLat() const
{
    return m_hasSelection ? m_selectionLonLat : QRectF();
}

bool MapWidget::hasValidSelection() const
{
    return m_hasSelection && TileMath::isValidLonLatRect(m_selectionLonLat);
}

void MapWidget::setBasemapId(const QString &id)
{
    if (m_basemapId == id)
        return;
    m_basemapId = id;
    m_tiles.clear();
    m_inflight.clear();
    update();
    requestVisibleTiles();
}

void MapWidget::setShowUtmZones(bool show)
{
    if (m_showUtmZones == show)
        return;
    m_showUtmZones = show;
    update();
}

void MapWidget::drawMouseHud(QPainter &p) const
{
    if (!m_mouseOnMap)
        return;

    const double lon = m_mouseLonLat.x();
    const double lat = m_mouseLonLat.y();
    const GeoCoords::Utm utm = GeoCoords::wgs84ToUtm(lon, lat);
    const QString mgrs = GeoCoords::toMgrs(lon, lat, 5);

    // Explicit lat-then-lon order.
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
    switch (h) {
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
    // Prefer corners over edges when overlapping.
    static const Handle order[] = {
        Handle::NW, Handle::NE, Handle::SE, Handle::SW,
        Handle::N, Handle::E, Handle::S, Handle::W
    };
    for (Handle h : order) {
        const QRect hr = handleRect(h, sel).adjusted(-kHandleHitSlop, -kHandleHitSlop,
                                                     kHandleHitSlop, kHandleHitSlop);
        if (hr.contains(pos))
            return h;
    }
    return Handle::None;
}

Qt::CursorShape MapWidget::cursorForHandle(Handle h)
{
    switch (h) {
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

void MapWidget::applyHandleDrag(Handle h, const QPointF &lonLat)
{
    double west = m_selectionLonLat.left();
    double east = m_selectionLonLat.right();
    double north = m_selectionLonLat.top();
    double south = m_selectionLonLat.bottom();
    const double lon = lonLat.x();
    const double lat = TileMath::clampLat(lonLat.y());

    switch (h) {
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

    // Keep a minimum geographic size; allow crossing then re-normalize.
    constexpr double minSpan = 1e-6;
    if (std::abs(east - west) < minSpan) {
        if (h == Handle::W || h == Handle::NW || h == Handle::SW)
            west = east - minSpan;
        else
            east = west + minSpan;
    }
    if (std::abs(north - south) < minSpan) {
        if (h == Handle::N || h == Handle::NW || h == Handle::NE)
            north = south + minSpan;
        else
            south = north - minSpan;
    }

    const double w = qMin(west, east);
    const double e = qMax(west, east);
    const double n = qMax(north, south);
    const double s = qMin(north, south);
    m_selectionLonLat = QRectF(QPointF(w, n), QPointF(e, s));
    m_hasSelection = true;
    emit selectionChanged(m_selectionLonLat);
}

void MapWidget::drawSelection(QPainter &p) const
{
    const QRect selScreen = selectionScreenRect();
    if (selScreen.isNull() || !selScreen.isValid())
        return;

    p.setPen(QPen(QColor(220, 20, 20), 4, Qt::SolidLine));
    p.setBrush(QColor(220, 20, 20, 55));
    p.drawRect(selScreen);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 180), 1, Qt::SolidLine));
    p.drawRect(selScreen.adjusted(-1, -1, 1, 1));

    // Interactive handles (committed selection only).
    if (m_hasSelection && m_dragMode != DragMode::Select) {
        static const Handle all[] = {
            Handle::NW, Handle::N, Handle::NE, Handle::E,
            Handle::SE, Handle::S, Handle::SW, Handle::W
        };
        for (Handle h : all) {
            const QRect hr = handleRect(h, selScreen);
            const bool hot = (h == m_activeHandle || h == m_hoverHandle);
            p.setPen(QPen(QColor(255, 255, 255), 1));
            p.setBrush(hot ? QColor(255, 80, 80) : QColor(220, 20, 20));
            p.drawRect(hr);
        }
    }
}

void MapWidget::drawUtmOverlay(QPainter &p) const
{
    // Standard 6°-wide UTM zones (1–60). Lightweight lines + labels; no Norway/Svalbard exceptions.
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    const QPen zonePen(QColor(255, 210, 40, 200), 1.5, Qt::DashLine);
    const QPen equatorPen(QColor(255, 140, 40, 220), 2.0, Qt::SolidLine);
    p.setBrush(Qt::NoBrush);

    // Longitude boundaries every 6° from -180 to 180.
    for (int zone = 0; zone <= 60; ++zone) {
        const double lon = -180.0 + 6.0 * zone;
        const QPointF a = worldToScreen(TileMath::lonLatToWorld(lon, 85.0, m_zoom));
        const QPointF b = worldToScreen(TileMath::lonLatToWorld(lon, -85.0, m_zoom));
        // Cull if entirely off-screen horizontally.
        if ((a.x() < -40 && b.x() < -40) || (a.x() > width() + 40 && b.x() > width() + 40))
            continue;
        p.setPen(zonePen);
        p.drawLine(a, b);
    }

    // Equator (N/S hemisphere split).
    {
        const QPointF a = worldToScreen(TileMath::lonLatToWorld(-180.0, 0.0, m_zoom));
        const QPointF b = worldToScreen(TileMath::lonLatToWorld(180.0, 0.0, m_zoom));
        p.setPen(equatorPen);
        p.drawLine(a, b);
    }

    // Zone labels at ~±30° latitude when zoomed in enough.
    if (m_zoom >= 2) {
        QFont font = p.font();
        font.setBold(true);
        font.setPointSizeF(qMax(8.0, font.pointSizeF()));
        p.setFont(font);
        for (int zone = 1; zone <= 60; ++zone) {
            const double lon = -180.0 + 6.0 * (zone - 1) + 3.0; // zone center
            for (double lat : {30.0, -30.0}) {
                const QPointF screen = worldToScreen(TileMath::lonLatToWorld(lon, lat, m_zoom));
                if (screen.x() < -20 || screen.x() > width() + 20 || screen.y() < -20 || screen.y() > height() + 20)
                    continue;
                const QString label = QStringLiteral("%1%2").arg(zone).arg(lat >= 0 ? QLatin1Char('N') : QLatin1Char('S'));
                const QFontMetrics fm(font);
                const QRect textRect = fm.boundingRect(label).adjusted(-4, -2, 4, 2);
                QRect box = textRect;
                box.moveCenter(screen.toPoint());
                p.fillRect(box, QColor(0, 0, 0, 150));
                p.setPen(QColor(255, 230, 80));
                p.drawText(box, Qt::AlignCenter, label);
            }
        }
    }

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

QString MapWidget::tileKey(int z, int x, int y)
{
    return QStringLiteral("%1/%2/%3").arg(z).arg(x).arg(y);
}

void MapWidget::fetchTile(int z, int x, int y)
{
    if (!Basemap::isSupported(m_basemapId))
        return;

    const QString key = tileKey(z, x, y);
    if (m_tiles.contains(key) || m_inflight.contains(key))
        return;

    m_inflight.insert(key);
    const QUrl url(Basemap::tileUrl(m_basemapId, z, x, y));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, Basemap::userAgent());
    req.setAttribute(QNetworkRequest::User, key);

    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QString key = reply->request().attribute(QNetworkRequest::User).toString();
        m_inflight.remove(key);
        if (reply->error() == QNetworkReply::NoError) {
            QImage img;
            if (img.loadFromData(reply->readAll())) {
                m_tiles.insert(key, img);
                update();
            }
        }
        reply->deleteLater();
    });
}

void MapWidget::requestVisibleTiles()
{
    if (!Basemap::isSupported(m_basemapId)) {
        update();
        return;
    }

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

    for (int x = x0; x <= x1; ++x) {
        for (int y = y0; y <= y1; ++y)
            fetchTile(m_zoom, x, y);
    }
}

void MapWidget::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(30, 40, 50));

    if (!Basemap::isSupported(m_basemapId)) {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter,
                   tr("Basemap \"%1\" is not available.\nUse OpenStreetMap or Esri World Imagery.").arg(m_basemapId));
    } else {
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

        for (int x = x0; x <= x1; ++x) {
            for (int y = y0; y <= y1; ++y) {
                const QString key = tileKey(m_zoom, x, y);
                const QPointF topLeftScreen = worldToScreen(QPointF(x * TileMath::kTileSize, y * TileMath::kTileSize));
                const QRect target(qRound(topLeftScreen.x()), qRound(topLeftScreen.y()),
                                   TileMath::kTileSize, TileMath::kTileSize);
                if (m_tiles.contains(key)) {
                    p.drawImage(target, m_tiles.value(key));
                } else {
                    p.fillRect(target, QColor(45, 55, 65));
                }
            }
        }
    }

    if (m_showUtmZones)
        drawUtmOverlay(p);

    drawSelection(p);
    drawMouseHud(p); // HUD above selection so coords stay readable

    p.setPen(QColor(220, 220, 220));
    p.drawText(8, 18,
               tr("LMB: pan  |  Handles: resize  |  RMB / Shift+LMB: select  |  Wheel: zoom (%1)").arg(m_zoom));

    if (Basemap::isSupported(m_basemapId)) {
        p.setPen(QColor(240, 240, 240));
        const QString attr = Basemap::attribution(m_basemapId);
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
    if (event->angleDelta().y() > 0)
        m_zoom = qMin(19, m_zoom + 1);
    else
        m_zoom = qMax(2, m_zoom - 1);

    const QPointF afterWorld = TileMath::lonLatToWorld(before.x(), before.y(), m_zoom);
    const QPointF screen = event->position();
    const QPointF newCenterWorld(afterWorld.x() - (screen.x() - width() / 2.0),
                                 afterWorld.y() - (screen.y() - height() / 2.0));
    m_centerLonLat = TileMath::worldToLonLat(newCenterWorld, m_zoom);
    m_centerLonLat.setY(TileMath::clampLat(m_centerLonLat.y()));

    m_tiles.clear();
    m_inflight.clear();
    requestVisibleTiles();
    update();
    event->accept();
}

void MapWidget::mousePressEvent(QMouseEvent *event)
{
    m_lastMousePos = event->pos();
    m_mouseOnMap = true;
    m_mouseLonLat = screenToLonLat(event->pos());

    if (event->button() == Qt::LeftButton) {
        const Handle h = hitTestHandle(event->pos());
        if (h != Handle::None) {
            m_dragMode = DragMode::Resize;
            m_activeHandle = h;
            setCursor(cursorForHandle(h));
            return;
        }
    }

    if (event->button() == Qt::RightButton ||
        (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ShiftModifier))) {
        m_dragMode = DragMode::Select;
        m_activeHandle = Handle::None;
        m_selectStart = event->pos();
        m_selectCurrent = event->pos();
        setCursor(Qt::CrossCursor);
    } else if (event->button() == Qt::LeftButton) {
        m_dragMode = DragMode::Pan;
        m_activeHandle = Handle::None;
        setCursor(Qt::ClosedHandCursor);
    }
}

void MapWidget::mouseMoveEvent(QMouseEvent *event)
{
    m_mouseOnMap = true;
    m_mouseLonLat = screenToLonLat(event->pos());

    if (m_dragMode == DragMode::Resize && m_activeHandle != Handle::None) {
        applyHandleDrag(m_activeHandle, m_mouseLonLat);
        update();
        return;
    }

    if (m_dragMode == DragMode::Pan) {
        const QPoint delta = event->pos() - m_lastMousePos;
        m_lastMousePos = event->pos();
        const QPointF centerWorld = TileMath::lonLatToWorld(m_centerLonLat.x(), m_centerLonLat.y(), m_zoom);
        const QPointF newCenterWorld = centerWorld - QPointF(delta.x(), delta.y());
        m_centerLonLat = TileMath::worldToLonLat(newCenterWorld, m_zoom);
        m_centerLonLat.setY(TileMath::clampLat(m_centerLonLat.y()));
        requestVisibleTiles();
        update();
        return;
    }

    if (m_dragMode == DragMode::Select) {
        m_selectCurrent = event->pos();
        update();
        return;
    }

    const Handle hover = hitTestHandle(event->pos());
    if (hover != m_hoverHandle) {
        m_hoverHandle = hover;
        setCursor(hover == Handle::None ? Qt::OpenHandCursor : cursorForHandle(hover));
    }
    update(); // refresh HUD / handle hover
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
    if (m_dragMode == DragMode::Resize
        && (event->button() == Qt::LeftButton)) {
        m_dragMode = DragMode::None;
        m_activeHandle = Handle::None;
        m_hoverHandle = hitTestHandle(event->pos());
        setCursor(m_hoverHandle == Handle::None ? Qt::OpenHandCursor
                                                : cursorForHandle(m_hoverHandle));
        update();
        return;
    }

    if (m_dragMode == DragMode::Select &&
        (event->button() == Qt::RightButton || event->button() == Qt::LeftButton)) {
        m_selectCurrent = event->pos();
        const QRect screenRect = QRect(m_selectStart, m_selectCurrent).normalized();
        if (screenRect.width() >= 4 && screenRect.height() >= 4) {
            const QPointF a = screenToLonLat(screenRect.topLeft());
            const QPointF b = screenToLonLat(screenRect.bottomRight());
            const double west = qMin(a.x(), b.x());
            const double east = qMax(a.x(), b.x());
            const double north = qMax(a.y(), b.y());
            const double south = qMin(a.y(), b.y());
            m_selectionLonLat = QRectF(QPointF(west, north), QPointF(east, south));
            m_hasSelection = true;
            emit selectionChanged(m_selectionLonLat);
        } else {
            m_hasSelection = false;
            m_selectionLonLat = QRectF();
            emit selectionChanged(QRectF());
        }
    }

    m_dragMode = DragMode::None;
    m_activeHandle = Handle::None;
    setCursor(Qt::OpenHandCursor);
    update();
}
