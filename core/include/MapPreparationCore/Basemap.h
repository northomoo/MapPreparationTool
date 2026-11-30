#pragma once

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

// Shared basemap helpers for map display and export downloads.
namespace Basemap
{

inline QStringList allIds()
{
  return {
    QStringLiteral("osm"),
    QStringLiteral("srtm"),
    QStringLiteral("esri"),
    QStringLiteral("google_sat"),
    QStringLiteral("google_terrain"),
    QStringLiteral("copernicus"),
  };
}

// Local image / GeoTIFF basemap: id = "file:" + absolute path (forward slashes).
inline bool isFileLayer(const QString &id)
{
  return id.startsWith(QStringLiteral("file:"));
}

inline QString fileLayerId(const QString &absolutePath)
{
  const QString abs = QFileInfo(absolutePath).absoluteFilePath();
  return QStringLiteral("file:") + QDir::fromNativeSeparators(abs);
}

inline QString filePathFromId(const QString &id)
{
  if (!isFileLayer(id))
  {
    return QString();
  }
  return QDir::toNativeSeparators(id.mid(5));
}

inline bool isSupported(const QString &id)
{
  return allIds().contains(id) || isFileLayer(id);
}

// Layers that currently have a free slippy XYZ endpoint wired for display/export.
inline bool canFetchTiles(const QString &id)
{
  if (isFileLayer(id))
  {
    return false;
  }
  return id == QStringLiteral("osm")
       || id == QStringLiteral("srtm")
       || id == QStringLiteral("esri")
       || id == QStringLiteral("google_sat")
       || id == QStringLiteral("google_terrain");
}

// Local rasters export via GDAL crop/warp (not tile fetch).
inline bool canExportLayer(const QString &id)
{
  return canFetchTiles(id) || isFileLayer(id);
}

inline bool isUnofficialGoogle(const QString &id)
{
  return id == QStringLiteral("google_sat") || id == QStringLiteral("google_terrain");
}

// AWS Terrain Tiles (Terrarium RGB) — elevation encoded in colour channels.
inline bool isTerrariumRgb(const QString &id)
{
  return id == QStringLiteral("srtm");
}

inline bool isElevationLayer(const QString &id)
{
  return id == QStringLiteral("srtm") || id == QStringLiteral("copernicus");
}

inline QString displayName(const QString &id)
{
  if (isFileLayer(id))
  {
    const QString path = filePathFromId(id);
    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
  }
  if (id == QStringLiteral("esri"))
  {
    return QStringLiteral("Esri World Imagery");
  }
  if (id == QStringLiteral("osm"))
  {
    return QStringLiteral("OpenStreetMap");
  }
  if (id == QStringLiteral("srtm"))
  {
    return QStringLiteral("SRTM elevation (AWS Terrarium)");
  }
  if (id == QStringLiteral("copernicus"))
  {
    return QStringLiteral("Copernicus DEM (stub — no free XYZ)");
  }
  if (id == QStringLiteral("google_sat"))
  {
    return QStringLiteral("Google Satellite (unofficial)");
  }
  if (id == QStringLiteral("google_terrain"))
  {
    return QStringLiteral("Google Terrain (unofficial)");
  }
  if (id == QStringLiteral("google"))
  {
    return QStringLiteral("Google Maps");
  }
  return id;
}

// Short MapType tag for export filenames (kind of imagery / DEM).
inline QString mapTypeTag(const QString &id)
{
  if (isFileLayer(id))
  {
    return QStringLiteral("raster");
  }
  if (id == QStringLiteral("osm"))
  {
    return QStringLiteral("osm");
  }
  if (id == QStringLiteral("srtm"))
  {
    return QStringLiteral("srtm");
  }
  if (id == QStringLiteral("copernicus"))
  {
    return QStringLiteral("copernicus");
  }
  if (id == QStringLiteral("google_terrain"))
  {
    return QStringLiteral("topo");
  }
  if (id == QStringLiteral("esri") || id == QStringLiteral("google_sat"))
  {
    return QStringLiteral("ortho");
  }
  return QStringLiteral("map");
}

// Default export format id for a basemap (`geotiff` | `cog`).
// OpenStreetMap prefers plain GeoTIFF; other layers default to COG.
inline QString preferredFormatId(const QString &id)
{
  if (id == QStringLiteral("osm") || isFileLayer(id))
  {
    return QStringLiteral("geotiff");
  }
  return QStringLiteral("cog");
}

// Source abbreviation for export filenames (provider id).
inline QString sourceAbbr(const QString &id)
{
  if (isFileLayer(id))
  {
    return QStringLiteral("FILE");
  }
  if (id == QStringLiteral("osm"))
  {
    return QStringLiteral("OSM");
  }
  if (id == QStringLiteral("google_terrain"))
  {
    return QStringLiteral("GTER");
  }
  if (id == QStringLiteral("google_sat"))
  {
    return QStringLiteral("GSAT");
  }
  if (id == QStringLiteral("esri"))
  {
    return QStringLiteral("ESRI");
  }
  if (id == QStringLiteral("srtm"))
  {
    return QStringLiteral("SRTM");
  }
  if (id == QStringLiteral("copernicus"))
  {
    return QStringLiteral("COP");
  }
  return QStringLiteral("SRC");
}

// Slippy-map tile URL (empty if not fetchable).
// Google mt*.google.com/vt URLs are unofficial (no API key), may break / ToS — use at own risk.
// SRTM: AWS Open Data Terrain Tiles (Terrarium), free, no API key — primarily SRTM/GMTED/NED blend.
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
    const int s = (x + y) % 4;
    return QStringLiteral("https://mt%1.google.com/vt/lyrs=s&x=%2&y=%3&z=%4").arg(s).arg(x).arg(y).arg(z);
  }
  if (id == QStringLiteral("google_terrain"))
  {
    const int s = (x + y) % 4;
    return QStringLiteral("https://mt%1.google.com/vt/lyrs=p&x=%2&y=%3&z=%4").arg(s).arg(x).arg(y).arg(z);
  }
  if (id == QStringLiteral("srtm"))
  {
    // 256×256 PNG, Terrarium encoding. Registry: https://registry.opendata.aws/terrain-tiles/
    return QStringLiteral("https://s3.amazonaws.com/elevation-tiles-prod/terrarium/%1/%2/%3.png")
      .arg(z)
      .arg(x)
      .arg(y);
  }
  if (id == QStringLiteral("copernicus"))
  {
    // No free public XYZ wired: CDSE needs registration; AWS GLO-30/90 are COG tiles not slippy.
    return QString();
  }
  return QStringLiteral("https://tile.openstreetmap.org/%1/%2/%3.png").arg(z).arg(x).arg(y);
}

inline QString attribution(const QString &id)
{
  if (isFileLayer(id))
  {
    return QStringLiteral("Local file: %1").arg(QFileInfo(filePathFromId(id)).fileName());
  }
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
  if (id == QStringLiteral("srtm"))
  {
    return QStringLiteral(
      "Elevation © Mapzen / AWS Terrain Tiles (Open Data) — sources include SRTM, GMTED2010, NED, ETOPO1. "
      "https://registry.opendata.aws/terrain-tiles/");
  }
  if (id == QStringLiteral("copernicus"))
  {
    return QStringLiteral(
      "Copernicus DEM © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 "
      "provided under COPERNICUS by the European Union and ESA. "
      "Official access: Copernicus Data Space Ecosystem (registration). "
      "Public COGs (not XYZ): s3://copernicus-dem-30m / s3://copernicus-dem-90m (AWS Open Data).");
  }
  return QStringLiteral("© OpenStreetMap contributors");
}

inline QString resolutionHints(const QString &id)
{
  if (isFileLayer(id))
  {
    return QStringLiteral(
      "Local raster file (GeoTIFF / image).\n"
      "Display uses georeferencing when GDAL can resolve WGS84 bounds.\n"
      "Export crops the AOI with gdalwarp (requires QGIS/OSGeo4W GDAL).\n"
      "Detail Level is ignored for file exports (source resolution kept).");
  }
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
  if (id == QStringLiteral("srtm"))
  {
    return QStringLiteral(
      "Free AWS Terrarium RGB tiles (no API key), ~30 m class elevation (SRTM-based blend).\n"
      "Zooms 0–15 (above that tiles are upsampled).\n"
      "Display/export convert Terrarium RGB → grayscale elevation visualization "
      "(not a float32 DEM GeoTIFF yet).\n"
      "Keep AOI modest (≤256 tiles at Detail Level).");
  }
  if (id == QStringLiteral("copernicus"))
  {
    return QStringLiteral(
      "STUB — not wired for slippy display/export yet.\n"
      "GLO-30/GLO-90 need CDSE registration for many APIs; "
      "anonymous AWS COG buckets exist but are 1° GeoTIFFs, not XYZ.\n"
      "Mapterhorn offers Copernicus-derived Terrarium WebP (512 px) — not used here "
      "(would need 512-tile path + WebP plugin).\n"
      "Layer is listed so projects can persist the intent; uncheck or ignore until wired.");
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
  if (isFileLayer(id))
  {
    return 22;
  }
  if (id == QStringLiteral("google_sat"))
  {
    return 20;
  }
  if (id == QStringLiteral("google_terrain"))
  {
    return 15;
  }
  if (id == QStringLiteral("esri"))
  {
    return 19;
  }
  if (id == QStringLiteral("srtm"))
  {
    return 15; // AWS Terrain Tiles published max
  }
  if (id == QStringLiteral("copernicus"))
  {
    return 12; // placeholder until XYZ exists
  }
  return 19;
}

inline QString zoomRangeLabel(const QString &id)
{
  return QStringLiteral("z%1–z%2").arg(minZoom(id)).arg(maxZoom(id));
}

inline QString infoBlock(const QString &id)
{
  if (isFileLayer(id))
  {
    // Prefer LocalRaster::infoBlock from the UI (richer GDAL metadata).
    return QStringLiteral("%1\n\n%2\n\n%3")
      .arg(displayName(id), attribution(id), resolutionHints(id));
  }
  return QStringLiteral("%1\n\n%2\n\nZoom levels: %3\n\n%4")
    .arg(displayName(id), attribution(id), zoomRangeLabel(id), resolutionHints(id));
}

// Terrarium: elevation_m = (R * 256 + G + B / 256) - 32768
inline double terrariumElevationMeters(int r, int g, int b)
{
  return (static_cast<double>(r) * 256.0) + static_cast<double>(g)
         + (static_cast<double>(b) / 256.0) - 32768.0;
}

// Convert Terrarium RGB tile to a grayscale elevation visualization for display/export.
inline QImage terrariumToGrayRelief(const QImage &src)
{
  if (src.isNull())
  {
    return src;
  }
  const QImage in = src.convertToFormat(QImage::Format_RGB888);
  const int w = in.width();
  const int h = in.height();
  if (w < 1 || h < 1)
  {
    return in;
  }

  // First pass: robust elevation range for this tile (ignore extremes).
  double vmin = 1e9;
  double vmax = -1e9;
  for (int y = 0; y < h; ++y)
  {
    const uchar *row = in.constScanLine(y);
    for (int x = 0; x < w; ++x)
    {
      const int i = x * 3;
      const double e = terrariumElevationMeters(row[i], row[i + 1], row[i + 2]);
      vmin = std::min(vmin, e);
      vmax = std::max(vmax, e);
    }
  }
  if (!(vmax > vmin))
  {
    vmax = vmin + 1.0;
  }
  // Soften contrast: clamp to a slightly padded range.
  const double pad = (vmax - vmin) * 0.02;
  vmin -= pad;
  vmax += pad;
  const double span = std::max(1.0, vmax - vmin);

  QImage out(w, h, QImage::Format_RGB888);
  for (int y = 0; y < h; ++y)
  {
    const uchar *inRow = in.constScanLine(y);
    uchar *outRow = out.scanLine(y);
    for (int x = 0; x < w; ++x)
    {
      const int i = x * 3;
      const double e = terrariumElevationMeters(inRow[i], inRow[i + 1], inRow[i + 2]);
      const int g = qBound(0, static_cast<int>(std::lround(((e - vmin) / span) * 255.0)), 255);
      outRow[i] = static_cast<uchar>(g);
      outRow[i + 1] = static_cast<uchar>(g);
      outRow[i + 2] = static_cast<uchar>(g);
    }
  }
  return out;
}

// Normalize a fetched tile for the given basemap (Terrarium → gray; pass-through otherwise).
inline QImage prepareTileImage(const QString &id, const QImage &src)
{
  if (src.isNull())
  {
    return src;
  }
  if (isTerrariumRgb(id))
  {
    return terrariumToGrayRelief(src);
  }
  return src;
}

inline QString userAgent()
{
  return QStringLiteral(
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) MapPreparationTool/0.5 (local; Qt)");
}

} // namespace Basemap
