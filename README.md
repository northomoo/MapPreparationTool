# MapPreparationTool

Local Qt 5.15 Widgets app for selecting a map rectangle and exporting a georeferenced **GeoTIFF** or **Cloud Optimized GeoTIFF (COG)** (WGS84 / EPSG:4326).

## Requirements (this machine)

- Qt **5.15.2** MinGW 64-bit: `C:\Users\Norbert\Qt\5.15.2\mingw81_64`
- MinGW toolchain: `C:\Users\Norbert\Qt\Tools\mingw810_64\bin`
- CMake 3.16+ and Ninja (WinGet)
- **OpenSSL 1.1** DLLs under `third_party/openssl-1.1/bin` (copied next to the exe on build) for HTTPS tiles

**Not required:** GDAL — GeoTIFF/COG tags and tiling are written by a built-in writer.

## Why not QWebEngineView + Leaflet?

Qt **WebEngine is not available for MinGW** on Windows, and this PC has **no MSVC**. The app uses a **native slippy-map widget** instead.

## Open / build / run

```powershell
$env:PATH = "C:\Users\Norbert\Qt\Tools\mingw810_64\bin;C:\Users\Norbert\Qt\5.15.2\mingw81_64\bin;C:\Users\Norbert\MapPreparationTool\third_party\openssl-1.1\bin;" + $env:PATH

cd C:\Users\Norbert\MapPreparationTool
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="C:/Users/Norbert/Qt/5.15.2/mingw81_64" -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\MapPreparationTool.exe
```

Smoke tests:

```powershell
.\build\MapPreparationTool.exe --smoke-export
.\build\MapPreparationTool.exe --smoke-export --basemap=esri
.\build\MapPreparationTool.exe --smoke-export-cog
# files under %TEMP%\MapPreparationToolSmoke\
```

## Usage

1. **Pan:** left-drag · **Zoom:** wheel · **Select:** right-drag (or Shift+left-drag) — red rectangle  
2. **Search:** address (Nominatim/OSM) or `lat, lon` — pans/zooms the map  
3. Choose **basemap** / projection; optional UTM zones + **size label on rectangle (km)**  
4. Enter a **Name**; **Filename** auto-fills with timestamp + format tag  
5. Set resolution / folder / format (GeoTIFF or COG)  
6. **Download selected rectangle** — only the selected bbox is fetched

## Search

- **Coordinates:** `53.20456671444715, 8.93752993583253` (lat, lon; spaces OK)  
- **Address:** OpenStreetMap **Nominatim** (`nominatim.openstreetmap.org`) with identifying User-Agent and ~1 req/s rate limit. Clear dialog if nothing found.

## Resolution

Longest-side targets: **1024 / 2048 / 4096** px. Export picks a slippy zoom, crops the bbox, then scales.

## Extent in meters

Besides WGS84 corners, the panel shows **width / height / diagonal (m)** via haversine (W–E at mid-latitude, N–S at mid-longitude) and an approximate area.

## Basemaps

| Id | Status |
|----|--------|
| OpenStreetMap | Working (`tile.openstreetmap.org`) |
| Esri World Imagery | Working — attribution on map |
| Google Satellite / Terrain | **Unofficial** `mt*.google.com/vt/lyrs=s\|p` (no API key). Smoke-tested; may rate-limit, break, or violate ToS — labeled in UI; prefer Google Maps Platform for production |
| Official Google Maps API | Not wired |

## Map projection

- Basemap **tiles are always Web Mercator (EPSG:3857)**.
- UI shows **Active CRS** and a map badge.
- **UTM focus** mode highlights the current UTM zone + ~100 km grid (practical overlay). It does **not** reproject imagery into true UTM (would require warping every tile).

## UTM overlay

Checkbox **Show UTM zones** draws standard 6° zone meridians, the equator, and `NN`/`NS` labels. Lightweight native paint (no WebEngine). Norway/Svalbard exceptions not modeled.

## GeoTIFF / COG (no GDAL)

- **GeoTIFF:** uncompressed RGB strip + `ModelTiepoint` / `ModelPixelScale` / GeoKeys (EPSG:4326)  
- **COG:** pragmatic Cloud Optimized GeoTIFF — **256×256 tiles**, overview IFDs, IFDs-before-data layout, same georeference tags. Uncompressed (no LZW/Deflate dependency). Enough for typical COG-aware readers; not a GDAL `gdal_translate -of COG` clone.

## Filename pattern

From the **Name** field (local time), with a format tag:

- GeoTIFF: `YYYY-MM-DD-HH-MM-SS_<NAME>_GeoTIFF.tif`
- COG: `YYYY-MM-DD-HH-MM-SS_<NAME>_COG.tif`

`<NAME>` is sanitized for filesystem safety. Filename refreshes when Name or Format changes unless you edit Filename manually; empty/untouched filename on download regenerates it.

## Coordinates HUD & UTM

- **Map top-right:** live mouse position — **WGS84 as `lat …, lon …`**, **UTM**, and **MGRS** spaced as `32 U MD 11111 22222`.
- **Selection panel:** corners labeled lat/lon; UTM zone (primary = center; multi-zone note if needed).
- **Selection:** drag **inside** to move; red **handles** to resize; **Ctrl** constrains to a **square** (create or resize); yellow **center** crosshair.
- **Show UTM zones:** optional map overlay of 6° zone boundaries + labels.

## Basemap info panel

Right-side **Basemap info** shows attribution/source notes and typical zoom / export-size hints for the selected basemap.

## Known limits

| Topic | Status |
|--------|--------|
| Map engine | Native tiles, not Leaflet/WebEngine |
| Google basemap | Deferred |
| JPG export | Disabled/TODO |
| COG compression | Uncompressed tiles only |
| Tile cap | Max **256** tiles per export |
| UTM | Standard 6° grid only |

## Project layout

```
MapPreparationTool/
  CMakeLists.txt
  README.md
  src/
    main.cpp
    MainWindow.*
    MapWidget.*
    GeoTiffExporter.*
    Basemap.h
    TileMath.h
  third_party/openssl-1.1/bin/
```
