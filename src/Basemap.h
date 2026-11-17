#pragma once

#include <QString>

// Shared basemap helpers for map display and export downloads.
namespace Basemap {

inline bool isSupported(const QString &id)
{
    return id == QLatin1String("osm") || id == QLatin1String("esri");
}

inline QString displayName(const QString &id)
{
    if (id == QLatin1String("esri"))
        return QStringLiteral("Esri World Imagery");
    if (id == QLatin1String("osm"))
        return QStringLiteral("OpenStreetMap");
    return id;
}

// Slippy-map tile URL. Esri uses /tile/{z}/{y}/{x}; OSM uses /{z}/{x}/{y}.png.
inline QString tileUrl(const QString &id, int z, int x, int y)
{
    if (id == QLatin1String("esri")) {
        return QStringLiteral(
                   "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/%1/%2/%3")
            .arg(z)
            .arg(y)
            .arg(x);
    }
    // Default / OSM
    return QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png").arg(z).arg(x).arg(y);
}

inline QString attribution(const QString &id)
{
    if (id == QLatin1String("esri")) {
        return QStringLiteral(
            "Tiles © Esri — Source: Esri, Maxar, Earthstar Geographics, and the GIS User Community");
    }
    return QStringLiteral("© OpenStreetMap contributors");
}

inline QString userAgent()
{
    return QStringLiteral("MapPreparationTool/0.2 (local; Qt; contact: local-dev)");
}

} // namespace Basemap
