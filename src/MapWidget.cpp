#include "MapWidget.h"
#include "TileMath.h"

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
    if (m_basemapId != QLatin1String("osm"))
        return;

    const QString key = tileKey(z, x, y);
    if (m_tiles.contains(key) || m_inflight.contains(key))
        return;

    m_inflight.insert(key);
    // OSM tile usage policy: identify the application via User-Agent.
    const QUrl url(QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png").arg(z).arg(x).arg(y));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("MapPreparationTool/0.1 (local MVP; Qt; contact: local-dev)"));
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
    if (m_basemapId != QLatin1String("osm")) {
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

    if (m_basemapId != QLatin1String("osm")) {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter,
                   tr("Basemap \"%1\" is not available in MVP.\nOpenStreetMap only.").arg(m_basemapId));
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

    // Selection rectangle (screen space while dragging, or projected from lon/lat).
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
        p.setPen(QPen(QColor(0, 180, 255), 2, Qt::DashLine));
        p.setBrush(QColor(0, 180, 255, 40));
        p.drawRect(selScreen);
    }

    p.setPen(QColor(220, 220, 220));
    p.drawText(8, 18, tr("LMB drag: pan  |  RMB / Shift+LMB drag: select rectangle  |  Wheel: zoom (%1)").arg(m_zoom));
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

    // Keep the cursor lon/lat under the same screen position.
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
    }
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
            // lon/lat rectangle: left=west, top=north, right=east, bottom=south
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
