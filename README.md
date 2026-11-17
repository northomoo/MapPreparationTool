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

1. **Draw rectangle:** left-drag on empty map (**no Shift**). **Ctrl** = square.  
2. **Pan:** Space+left-drag, middle-drag, or right-drag. **Zoom Level:** wheel or dropdown (view only).  
3. **Move/resize:** drag selection body / red handles (Ctrl=square).  
4. **Search:** address (Nominatim) or `lat, lon`.  
5. Set **Download DetailLevel** (export tile zoom) and optional **Max size (px)** cap.  
6. Name / filename / format → **Download selected rectangle**.

### Draw vs pan (UX)

| Input | Action |
|--------|--------|
| Left-drag (empty map) | Draw selection |
| Left-drag (handle / body) | Resize / move |
| Space+left-drag, MMB, RMB | Pan |
| Wheel / Zoom Level combo | View zoom (basemap min–max) |

## Search

- **Coordinates:** `53.20456671444715, 8.93752993583253` (lat, lon; spaces OK)  
- **Address:** OpenStreetMap **Nominatim** (`nominatim.openstreetmap.org`) with identifying User-Agent and ~1 req/s rate limit. Clear dialog if nothing found.

## Zoom Level vs Download DetailLevel vs Max size

| Control | Role |
|---------|------|
| **Zoom Level** | Map *view* zoom only |
| **Download DetailLevel** | Tile zoom for the export mosaic (basemap min–max). Default ~z15. **Auto** = derive zoom from Max size (legacy). |
| **Max size (px)** | Longest-side output **cap** (1024 / 2048 / 4096). With an explicit DetailLevel: downscale only if mosaic exceeds the cap. |

## Extent in meters

Besides WGS84 corners, the panel shows **width / height / diagonal (m)** via haversine (W–E at mid-latitude, N–S at mid-longitude) and an approximate area.

## Basemaps

| Id | Status |
|----|--------|
| OpenStreetMap | Working — zooms **0–19** |
| Esri World Imagery | Working — zooms **0–19** |
| Google Satellite | **Unofficial** — zooms **0–20** (may break / ToS) |
| Google Terrain | **Unofficial** — zooms **0–15** |
| Official Google Maps API | Not wired |

**Zoom Level** and **Download DetailLevel** both list that range; view zoom and export mosaic zoom are independent.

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

## Right panel (top → bottom)

1. **Basemap info** — basemap, Zoom Level, projection/CRS, UTM overlay, source notes  
2. **Selection** — search, km label toggle, WGS84 corners / size / UTM zone  
3. **Export settings** — Download DetailLevel, Max size, folder / name / format / filename + Download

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
