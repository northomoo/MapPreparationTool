# MapPreparationTool

Local Qt 5.15 Widgets app for selecting a map rectangle and exporting a georeferenced **GeoTIFF** or **Cloud Optimized GeoTIFF (COG)** (default download CRS: Web Mercator EPSG:3857).

## Layout

| Target | Path | Role |
|--------|------|------|
| **MapPreparationCore** | `core/` | Algorithms, coords (UTM/MGRS), tile math, GeoTIFF/COG export, OpenSSL preload, smoke helper — **no Widgets UI** |
| **MapPreparationUi** | `ui/` | `MapPreparationWidget` (Qt Designer `.ui`) + `MapWidget` slippy map |
| **MapPreparationTool** | `app/main.cpp` | Thin app: QApplication + show widget; `--smoke-export` flags |

Style (touched C++): `QStringLiteral`, Allman braces, 2-space indent.

### Unit tests (later)

Add tests against **MapPreparationCore** first (pure helpers in `Basemap` / `GeoCoords` / `TileMath`, then export georef). Example sketch:

```text
tests/CMakeLists.txt  →  enable_testing() + Qt Test or Catch2
target_link_libraries(core_tests PRIVATE MapPreparation::Core)
```

Keep UI out of Core tests.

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
.\build\MapPreparationTool.exe --smoke-export --basemap=esri --crs=3857
.\build\MapPreparationTool.exe --smoke-export --crs=32633
.\build\MapPreparationTool.exe --smoke-export-cog
# files under %TEMP%\MapPreparationToolSmoke\
```

## Usage

1. **Basemap list** (left, **global** — outside tabs): check / reorder / right-click info + **opacity slider+%**. Top checked = download source.  
2. **Tabs** (map only): Web Mercator · UTM scaffold.  
3. **Draw:** 1st **double-click** start → move (**no button hold**) → 2nd **double-click** finish. After commit, optional prompt to configure **UTM tab**. **Ctrl**=square, **Esc** cancels.  
4. **Pan:** **LMB-drag** on empty map, or Space+left / MMB / RMB. Handles/body resize/move after commit.  
5. **Format** defaults to **COG**. KML ring Copy / Apply.  
6. Download CRS / Detail Level / Name → Download.

### Draw vs pan (UX)

| Input | Action |
|--------|--------|
| Double-click (empty) | Start rubber-band |
| Move (no button) | Size rectangle |
| Double-click again | Commit (+ optional UTM-tab dialog) |
| Esc | Cancel rubber-band |
| Left-drag (empty map) | Pan view |
| Left-drag (handle / body) | Resize / move (after commit) |
| Space+left / MMB / RMB | Pan |

**Download basemap rule:** topmost **checked** layer in the left list is the export tile source (and zoom limits / attribution). Unchecked layers stay off; at least one must remain checked.

## Search

- **Coordinates:** `53.20456671444715, 8.93752993583253` (lat, lon; spaces OK)  
- **Address:** OpenStreetMap **Nominatim** (`nominatim.openstreetmap.org`) with identifying User-Agent and ~1 req/s rate limit. Clear dialog if nothing found.

## Zoom Level vs Detail Level vs Max size / Download CRS

| Control | Role |
|---------|------|
| **Zoom Level** | Map *view* zoom only |
| **Download CRS** | GeoTIFF tags / geotransform. Default **Web Mercator EPSG:3857**. Optional **UTM** of selection (EPSG 326xx/327xx). Mosaic stays Mercator tile-native; UTM is axis-aligned tagging (no warp). |
| **Detail Level** | Tile zoom for the export mosaic (basemap min–max). Default ~z15. **Auto** = derive zoom from Max size (legacy). |
| **Max size (px)** | Longest-side output **cap** (1024 / 2048 / 4096). |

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

**Zoom Level** and **Detail Level** both list that range; view zoom and export mosaic zoom are independent.

## Map projection

- Basemap **tiles are always Web Mercator (EPSG:3857)**.
- UI shows **Active CRS** and a map badge.
- **UTM focus** mode highlights the current UTM zone + ~100 km grid (practical overlay). It does **not** reproject imagery into true UTM (would require warping every tile).

## UTM overlay

Checkbox **Show UTM zones** draws standard 6° zone meridians, the equator, and `NN`/`NS` labels. Lightweight native paint (no WebEngine). Norway/Svalbard exceptions not modeled.

## GeoTIFF / COG (no GDAL)

- **GeoTIFF / COG:** uncompressed RGB + `ModelTiepoint` / `ModelPixelScale` / GeoKeys for the chosen **Download CRS** (default EPSG:3857; optional UTM 326xx/327xx). COG: 256×256 tiles + overviews. Mosaic pixels stay Mercator tile-native (UTM tagging = axis-aligned bbox, no warp).

## Filename pattern

`YYYY-MM-DD-HH-MM-SS_<NAME>_<MapType>_<PROJECTION>_<FORMAT>_<LEVEL>.tif`

- MapType: `osm` · `topo` (Google Terrain) · `ortho` (Esri / Google Satellite)
- Projection: `3857` or `32633` etc.
- Format: `GeoTIFF` / `COG`
- Level: Detail Level zoom (`15`, …); Auto uses resolved zoom when selection exists, else `auto`

Example: `2026-11-17-22-30-00_MyArea_osm_3857_COG_15.tif`

`<NAME>` is sanitized. Filename refreshes on Name / Format / basemap / Download CRS unless edited manually.

## Coordinates HUD & UTM

- **Map top-right:** live mouse position — **WGS84 as `lat …, lon …`**, **UTM**, and **MGRS** spaced as `32 U MD 11111 22222`.
- **Selection panel:** corners labeled lat/lon; UTM zone (primary = center; multi-zone note if needed).
- **Selection:** drag **inside** to move; red **handles** to resize; **Ctrl** constrains to a **square** (create or resize); yellow **center** crosshair.
- **Show UTM zones:** optional map overlay of 6° zone boundaries + labels.

## Panels

- **Left (Web Mercator tab):** basemap list (check / reorder / context menu)  
- **Center:** map canvas  
- **Right (top → bottom):** Map view (Zoom / projection / download source) → Selection (incl. KML) → Export settings  
- **UTM tab:** scaffold placeholder (no warped map yet)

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
