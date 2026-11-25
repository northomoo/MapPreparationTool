#pragma once

#include <QString>

// Shared basemap helpers for map display and export downloads.
namespace Basemap
{

inline bool isSupported(const QString &id)
{
  return id == QStringLiteral("osm")
       || id == QStringLiteral("esri")
       || id == QStringLiteral("google_sat")
       || id == QStringLiteral("google_terrain");
}

inline bool isUnofficialGoogle(const QString &id)
{
  return id == QStringLiteral("google_sat") || id == QStringLiteral("google_terrain");
}

inline QString displayName(const QString &id)
{
  if (id == QStringLiteral("esri"))
    return QStringLiteral("Esri World Imagery");
  if (id == QStringLiteral("osm"))
    return QStringLiteral("OpenStreetMap");
  if (id == QStringLiteral("google_sat"))
    return QStringLiteral("Google Satellite (unofficial)");
  if (id == QStringLiteral("google_terrain"))
    return QStringLiteral("Google Terrain (unofficial)");
  if (id == QStringLiteral("google"))
    return QStringLiteral("Google Maps");
  return id;
}

// Short MapType tag for export filenames.
inline QString mapTypeTag(const QString &id)
{
  if (id == QStringLiteral("osm"))
    return QStringLiteral("osm");
  if (id == QStringLiteral("google_terrain"))
    return QStringLiteral("topo");
  if (id == QStringLiteral("esri") || id == QStringLiteral("google_sat"))
    return QStringLiteral("ortho");
  return QStringLiteral("map");
}

// Slippy-map tile URL.
// Google mt*.google.com/vt URLs are unofficial (no API key), may break / ToS — use at own risk.
inline QString tileUrl(const QString &id, int z, int x, int y)
{
  if (id == QStringLiteral("esri"))
  {
    return QStringLiteral(
           "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/%1/%2/%3")
      .arg(z)
      .arg(y)
      .arg(x);
  }
  if (id == QStringLiteral("google_sat"))
  {
    // lyrs=s — satellite. Subdomain rotation mt0–mt3.
    const int s = (x + y) % 4;
    return QStringLiteral("https://mt%1.google.com/vt/lyrs=s&x=%2&y=%3&z=%4").arg(s).arg(x).arg(y).arg(z);
  }
  if (id == QStringLiteral("google_terrain"))
  {
    // lyrs=p — terrain + labels (topographic-style). Unofficial.
    const int s = (x + y) % 4;
    return QStringLiteral("https://mt%1.google.com/vt/lyrs=p&x=%2&y=%3&z=%4").arg(s).arg(x).arg(y).arg(z);
  }
  return QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png").arg(z).arg(x).arg(y);
}

inline QString attribution(const QString &id)
{
  if (id == QStringLiteral("esri"))
  {
    return QStringLiteral(
      "Tiles © Esri — Source: Esri, Maxar, Earthstar Geographics, and the GIS User Community");
  }
  if (id == QStringLiteral("google_sat") || id == QStringLiteral("google_terrain"))
  {
    return QStringLiteral(
      "Google tiles via unofficial URL (no API key) — may break / ToS; prefer official Google Maps Platform");
  }
  return QStringLiteral("© OpenStreetMap contributors");
}

inline QString resolutionHints(const QString &id)
{
  if (id == QStringLiteral("esri"))
  {
    return QStringLiteral(
      "Slippy zooms ~0–19 (imagery most useful z12–19).\n"
      "Tile size 256 px.\n"
      "Export size = native mosaic at Detail Level zoom (no pixel max cap).\n"
      "For detailed rooftops/roads prefer z16–19 source tiles (small bbox).");
  }
  if (id == QStringLiteral("google_sat"))
  {
    return QStringLiteral(
      "UNOFFICIAL — no API key; rate limits / blocks possible.\n"
      "Typical zooms 0–20; imagery detail often z14–20.\n"
      "Tile size 256 px. Export = mosaic at Detail Level (no max-px cap).\n"
      "Keep exports light; do not bulk-scrape.");
  }
  if (id == QStringLiteral("google_terrain"))
  {
    return QStringLiteral(
      "UNOFFICIAL topographic/terrain style (lyrs=p).\n"
      "Useful overview zooms z6–14; less detail than satellite at high z.\n"
      "Tile size 256 px. Export = mosaic at Detail Level (no max-px cap).\n"
      "May break without notice; prefer licensed sources for production.");
  }
  return QStringLiteral(
    "Slippy zooms 0–19 (OSM cartography).\n"
    "Tile size 256 px.\n"
    "Export size = native mosaic at Detail Level zoom (no pixel max cap).\n"
    "Street-level detail typically z15–18; keep bbox modest (≤256 tiles).");
}

inline int minZoom(const QString &id)
{
  Q_UNUSED(id);
  return 0;
}

inline int maxZoom(const QString &id)
{
  // Practical slippy maxima for each source.
  if (id == QStringLiteral("google_sat"))
    return 20;
  if (id == QStringLiteral("google_terrain"))
    return 15; // terrain detail falls off; keep modest max
  if (id == QStringLiteral("esri"))
    return 19;
  // OSM
  return 19;
}

inline QString zoomRangeLabel(const QString &id)
{
  return QStringLiteral("z%1–z%2").arg(minZoom(id)).arg(maxZoom(id));
}

inline QString infoBlock(const QString &id)
{
  return QStringLiteral("%1\n\n%2\n\nZoom levels: %3\n\n%4")
    .arg(displayName(id), attribution(id), zoomRangeLabel(id), resolutionHints(id));
}

inline QString userAgent()
{
  // Browser-like UA improves chance of unofficial Google tile responses.
  return QStringLiteral(
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) MapPreparationTool/0.4 (local; Qt)");
}

} // namespace Basemap
