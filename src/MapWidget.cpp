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

    const QString wgs = QStringLiteral("WGS84  %1, %2")
                            .arg(lon, 0, 'f', 6)
                            .arg(lat, 0, 'f', 6);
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

    drawMouseHud(p);

    // Selection rectangle — bright red, thick stroke for visibility.
    QRect selScreen;
    if (m_dragMode == DragMode::Select) {
        selScreen = QRect(m_selectStart, m_selectCurrent).normalized();
    } else if (m_hasSelection) {
        const QPointF tl = TileMath::lonLatToWorld(m_selectionLonLat.left(), m_selectionLonLat.top(), m_zoom);
        const QPointF br = TileMath::lonLatToWorld(m_selectionLonLat.right(), m_selectionLonLat.bottom(), m_zoom);
        const QPointF tlS = worldToScreen(tl);
        const QPointF brS = worldToScreen(br);
        selScreen = QRect(tlS.toPoint(), brS.toPoint()).normalized();
    }

    if (!selScreen.isNull() && selScreen.isValid()) {
        p.setPen(QPen(QColor(220, 20, 20), 4, Qt::SolidLine));
        p.setBrush(QColor(220, 20, 20, 55));
        p.drawRect(selScreen);
        // Outer contrast edge so it stays visible on red imagery too.
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 180), 1, Qt::SolidLine));
        p.drawRect(selScreen.adjusted(-1, -1, 1, 1));
    }

    p.setPen(QColor(220, 220, 220));
    p.drawText(8, 18, tr("LMB drag: pan  |  RMB / Shift+LMB drag: select  |  Wheel: zoom (%1)").arg(m_zoom));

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
    if (event->button() == Qt::RightButton ||
        (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ShiftModifier))) {
        m_dragMode = DragMode::Select;
        m_selectStart = event->pos();
        m_selectCurrent = event->pos();
        setCursor(Qt::CrossCursor);
    } else if (event->button() == Qt::LeftButton) {
        m_dragMode = DragMode::Pan;
        setCursor(Qt::ClosedHandCursor);
    }
}

void MapWidget::mouseMoveEvent(QMouseEvent *event)
{
    m_mouseOnMap = true;
    m_mouseLonLat = screenToLonLat(event->pos());

    if (m_dragMode == DragMode::Pan) {
        const QPoint delta = event->pos() - m_lastMousePos;
        m_lastMousePos = event->pos();
        const QPointF centerWorld = TileMath::lonLatToWorld(m_centerLonLat.x(), m_centerLonLat.y(), m_zoom);
        const QPointF newCenterWorld = centerWorld - QPointF(delta.x(), delta.y());
        m_centerLonLat = TileMath::worldToLonLat(newCenterWorld, m_zoom);
        m_centerLonLat.setY(TileMath::clampLat(m_centerLonLat.y()));
        requestVisibleTiles();
        update();
    } else if (m_dragMode == DragMode::Select) {
        m_selectCurrent = event->pos();
        update();
    } else {
        update(); // refresh HUD
    }
}

void MapWidget::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    m_mouseOnMap = false;
    update();
}

void MapWidget::mouseReleaseEvent(QMouseEvent *event)
{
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
    setCursor(Qt::OpenHandCursor);
    update();
}
