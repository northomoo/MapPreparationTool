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
    if (id == QLatin1String("google"))
        return QStringLiteral("Google Maps");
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
    return QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png").arg(z).arg(x).arg(y);
}

inline QString attribution(const QString &id)
{
    if (id == QLatin1String("esri")) {
        return QStringLiteral(
            "Tiles © Esri — Source: Esri, Maxar, Earthstar Geographics, and the GIS User Community");
    }
    if (id == QLatin1String("google"))
        return QStringLiteral("Google Maps (not wired — API key required)");
    return QStringLiteral("© OpenStreetMap contributors");
}

inline QString resolutionHints(const QString &id)
{
    if (id == QLatin1String("esri")) {
        return QStringLiteral(
            "Slippy zooms ~0–19 (imagery most useful z12–19).\n"
            "Tile size 256 px.\n"
            "Recommended export longest side: 1024 / 2048 / 4096 px.\n"
            "For detailed rooftops/roads prefer z16–19 source tiles (small bbox).");
    }
    if (id == QLatin1String("google")) {
        return QStringLiteral("Not available in this build.");
    }
    return QStringLiteral(
        "Slippy zooms 0–19 (OSM cartography).\n"
        "Tile size 256 px.\n"
        "Recommended export longest side: 1024 / 2048 / 4096 px.\n"
        "Street-level detail typically z15–18; keep bbox modest (≤256 tiles).");
}

inline QString infoBlock(const QString &id)
{
    return QStringLiteral("%1\n\n%2\n\n%3")
        .arg(displayName(id), attribution(id), resolutionHints(id));
}

inline QString userAgent()
{
    return QStringLiteral("MapPreparationTool/0.3 (local; Qt; contact: local-dev)");
}

} // namespace Basemap
