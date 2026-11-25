# MapPreparationTool

Local Qt 5.15 Widgets app for selecting a map rectangle and exporting a georeferenced **GeoTIFF** or **Cloud Optimized GeoTIFF (COG)** (default download CRS: Web Mercator EPSG:3857).

## Layout

| Target | Path | Role |
|--------|------|------|
| **MapPreparationCore** | `core/` | Algorithms, coords (UTM/MGRS), tile math, GeoTIFF/COG export, OpenSSL preload, smoke helper — **no Widgets UI** |
| **MapPreparationUi** | `ui/` | `MapPreparationWidget` (Qt Designer `.ui`) + `MapWidget` (Mercator) + `UtmMapWidget` (warped UTM) |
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

**Optional:** QGIS / OSGeo4W **GDAL** (this machine: `C:\Program Files\QGIS 4.2.3`) speeds up Tab 2 UTM display warps via `gdalwarp` subprocess. Export GeoTIFF/COG still uses the built-in writer (no GDAL link).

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

Smoke / tooling:

```powershell
.\build\MapPreparationTool.exe --gdal-info
.\build\MapPreparationTool.exe --smoke-utm-warp
.\build\MapPreparationTool.exe --smoke-export
.\build\MapPreparationTool.exe --smoke-export --basemap=esri --crs=3857
.\build\MapPreparationTool.exe --smoke-export --crs=32633
.\build\MapPreparationTool.exe --smoke-export-cog
.\build\MapPreparationTool.exe --smoke-export --basemap=srtm
.\build\MapPreparationTool.exe --smoke-project-selection
# files under %TEMP%\MapPreparationToolSmoke\
```

## Projects (`.mpt`)

On GUI startup you **create** or **open** a project:

```
<Parent>/<ProjectName>/
  <ProjectName>.mpt     # JSON project file
  export/               # default download destination
```

The `.mpt` stores at least the **last map viewport** (`view.centerLon` / `centerLat` / `zoom`), plus selection, detail zoom, download CRS, basemap, format, and export name. The viewport is saved on pan/zoom (debounced) and on exit. Downloads write to `<project>/export/` (Export folder field is tied to that path).

CLI smoke/tooling flags skip the project dialog.

## Usage

1. Startup: **Create new project** or **Open existing…** (`.mpt`).  
2. **Basemap list** (left): check / reorder / right-click info + **opacity**. Top checked = download source.  
3. **Tabs:** Web Mercator (scale bar + RF) · **UTM**.  
4. **Draw:** 1st **double-click** start → move → 2nd **double-click** finish. **Ctrl**=square, **Esc** cancels.  
5. **Pan:** **LMB-drag** empty map, or Space+left / MMB / RMB.  
6. **Format:** **OpenStreetMap** defaults to plain **GeoTIFF**; other layers default to **COG**. **Coords (JSON)** Copy / Apply.  
7. Download CRS / Detail Level (≈ m/px) / Name → Download into `export/`.

### Draw vs pan (UX)

| Input | Action |
|--------|--------|
| Double-click (empty) | Start rubber-band |
| Move (no button) | Size rectangle |
| Double-click again | Commit selection |
| Esc | Cancel rubber-band |
| Left-drag (empty map) | Pan view |
| Left-drag (handle / body) | Resize / move (after commit) |
| Space+left / MMB / RMB | Pan |

**Download basemap rule:** topmost **checked** layer in the left list is the export tile source (and zoom limits / attribution). Unchecked layers stay off; at least one must remain checked.

## Search

- **Coordinates:** `53.20456671444715, 8.93752993583253` (lat, lon; spaces OK)  
- **Address:** OpenStreetMap **Nominatim** (`nominatim.openstreetmap.org`) with identifying User-Agent and ~1 req/s rate limit. Clear dialog if nothing found.

## Zoom Level vs Detail Level / Download CRS

| Control | Role |
|---------|------|
| **Zoom Level** | Map *view* zoom only |
| **Download CRS** | GeoTIFF tags / geotransform. Default **Web Mercator EPSG:3857**. Optional **UTM** of selection (EPSG 326xx/327xx). Mosaic stays Mercator tile-native; UTM is axis-aligned tagging (no warp). |
| **Detail Level** | Tile zoom for the export mosaic (basemap min–max). Default ~z15. Output size = **native mosaic** at that zoom (no pixel max cap). Panel shows ≈ **m/px** (Web Mercator GSD at selection/map center). |

## Extent in meters

Besides WGS84 corners, the panel shows **width / height / diagonal (m)** via haversine (W–E at mid-latitude, N–S at mid-longitude) and an approximate area.

## Basemaps

| Id | Status |
|----|--------|
| OpenStreetMap (`osm`) | Working — zooms **0–19** |
| **SRTM** (`srtm`) | Working — **AWS Terrain Tiles** (Terrarium RGB), free, no API key. Zooms **0–15**. Display/export as grayscale elevation viz (not float32 DEM). Default **checked**. |
| Esri World Imagery (`esri`) | Working — zooms **0–19** |
| Google Satellite | **Unofficial** — zooms **0–20** (may break / ToS) |
| Google Terrain | **Unofficial** — zooms **0–15** |
| **Copernicus DEM** (`copernicus`) | **Stub** — listed (default **unchecked**); no free XYZ wired. CDSE APIs need registration; AWS `copernicus-dem-30m` / `-90m` are 1° COGs, not slippy. Export MapType tag reserved: `copernicus`. |
| Official Google Maps API | Not wired |

### Elevation sources (detail)

**SRTM / AWS Terrain Tiles**

- XYZ: `https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png` (256 px PNG)
- Encoding: Terrarium — `elevation_m = R*256 + G + B/256 − 32768`
- License / attribution: AWS Open Data Registry [Terrain Tiles](https://registry.opendata.aws/terrain-tiles/) (Mapzen-era blend; sources include **SRTM**, GMTED2010, NED, ETOPO1)
- This app converts Terrarium RGB → per-tile grayscale for map + GeoTIFF/COG export (`MapType` = `srtm`)

**Copernicus DEM**

- Official: [Copernicus Data Space Ecosystem](https://dataspace.copernicus.eu/) — GLO-30/GLO-90 free for general public **with account** for many access paths; cite © DLR / Airbus under COPERNICUS by EU & ESA
- Anonymous COGs: AWS Open Data `s3://copernicus-dem-30m` and `s3://copernicus-dem-90m` (not XYZ; would need mosaic/reproject pipeline)
- Related open hillshade XYZ (not wired): [Mapterhorn](https://mapterhorn.com/data-access/) Terrarium WebP 512 px (Copernicus GLO-30 baseline) — skipped for now (tile size / WebP)
- Layer exists in the basemap list + `.mpt` persistence so projects can keep the intent; tiles/export stay disabled until a 256-px path is added

**Zoom Level** and **Detail Level** both list that range; view zoom and export mosaic zoom are independent.

## Map projection

- **Tab 1** basemap tiles stay **Web Mercator (EPSG:3857)** slippy.
- **Tab 2 (UTM)** fetches Mercator tiles covering the UTM viewport, then warps them into the selection zone CRS (EPSG 326xx/327xx).
- UI shows **Active CRS** / Tab 2 status (`gdalwarp` vs CPU). Tab 1 still has optional **UTM focus** grid overlays on Mercator tiles.

### Tab 2 warp (how it works)

1. Camera is in **UTM meters** (center easting/northing + meters/pixel).
2. Geographic bbox covering the UTM view → choose slippy zoom ≈ view m/px.
3. Download ≤ **64** Mercator tiles; stitch to a georeferenced Mercator mosaic (EPSG:3857).
4. **Preferred:** `gdalwarp` subprocess (QGIS/OSGeo4W) → UTM window PNG → `QImage`. Sets `GDAL_DATA`, `PROJ_DATA`/`PROJ_LIB`, `GDAL_DRIVER_PATH`, and prepends QGIS `bin` to `PATH`.
5. **Fallback:** per-pixel CPU bilinear if GDAL is missing or `gdalwarp` fails.
6. Checked basemap layers composite bottom→top with opacity; last patch cached while pan/zoom debounces (~180 ms).

### GDAL discovery (this PC)

| Item | Path |
|------|------|
| Install root | `C:\Program Files\QGIS 4.2.3` |
| `gdalwarp` | `C:\Program Files\QGIS 4.2.3\bin\gdalwarp.exe` |
| `GDAL_DATA` | `C:\Program Files\QGIS 4.2.3\apps\gdal\share\gdal` |
| `PROJ_DATA` | `C:\Program Files\QGIS 4.2.3\share\proj` |
| Start Menu | `…\Start Menu\Programs\QGIS 4.2.3` → shortcuts into that root |

Also checks `OSGEO4W_ROOT`, `C:\OSGeo4W*`, other `Program Files\QGIS *`, and `PATH`. No MinGW link to QGIS’s MSVC GDAL — subprocess only. Probe: `MapPreparationTool.exe --gdal-info`.

**Limits / tradeoffs:** viewport-sized mosaic only; >64 source tiles → zoom in; CPU fallback can hitch; export GeoTIFF pixels remain Mercator-native (UTM tags axis-aligned, no export warp).

## UTM overlay (Tab 1)

Checkbox **Show UTM zones** (default **on**) draws standard 6° zone meridians, the equator, and per-zone labels. The map also shows a top-edge badge for the active zone (`32N` / `32S`) from selection center, else view center. Norway/Svalbard exceptions not modeled.

## GeoTIFF / COG (built-in writer)

- **GeoTIFF / COG:** uncompressed RGB + `ModelTiepoint` / `ModelPixelScale` / GeoKeys for the chosen **Download CRS** (default EPSG:3857; optional UTM 326xx/327xx). COG: 256×256 tiles + overviews. Mosaic pixels stay Mercator tile-native (UTM tagging = axis-aligned bbox, no warp).

## Filename pattern

`YYYY-MM-DD-HH-MM-SS_<NAME>_<MapType>_<SRC_ABBR>_<PROJECTION>_<FORMAT>_<LEVEL>.tif`

- MapType: `osm` · `topo` (Google Terrain) · `ortho` (Esri / Google Satellite) · `srtm` · `copernicus`
- SRC_ABBR: `OSM` · `GTER` · `GSAT` · `ESRI` · `SRTM` · `COP`
- Projection: `3857` or `32633` etc.
- Format: `GeoTIFF` / `COG`
- Level: Detail Level zoom (`15`, …)

Example: `2026-11-17-22-30-00_MyArea_osm_OSM_3857_COG_15.tif`

`<NAME>` is sanitized. Filename refreshes on Name / Format / basemap / Download CRS unless edited manually (export dialog preview uses the same pattern).

## Coordinates HUD & UTM

- **Map top-right:** live mouse position — **WGS84 as `lat …, lon …`**, **UTM**, and **MGRS** spaced as `32 U MD 11111 22222`.
- **Selection panel:** corners labeled lat/lon; UTM zone (primary = center; multi-zone note if needed); **Coords (JSON)** GeoJSON Polygon copy/apply (`[lon,lat]`).
- **Selection:** drag **inside** to move; red **handles** to resize; **Ctrl** constrains to a **square** (create or resize); yellow **center** crosshair.
- **Show UTM zones:** default-on map overlay of 6° zone boundaries + top-edge zone badge.

## Panels

- **Left:** basemap list (check / reorder / context menu) — global for both tabs  
- **Center:** Tab 1 Mercator / Tab 2 UTM-warped canvas  
- **Right (top → bottom):** Map view (Zoom / projection / download source) → Selection (incl. JSON coords) → Export settings  

## Known limits

| Topic | Status |
|--------|--------|
| Map engine | Native tiles, not Leaflet/WebEngine |
| Google basemap | Unofficial URLs |
| JPG export | Disabled/TODO |
| COG compression | Uncompressed tiles only |
| Tile cap | Max **256** tiles per export; **64** Mercator tiles per UTM viewport warp |
| UTM display | True warp on Tab 2 (AOI viewport); standard 6° zones only |
| UTM export | Tags only (no pixel warp) |

## Project layout

```
MapPreparationTool/
  CMakeLists.txt
  README.md
  app/main.cpp
  core/   MapPreparationCore (GeoCoords, UtmBasemapEngine, export…)
  ui/     MapPreparationUi (MapWidget, UtmMapWidget, forms…)
  third_party/openssl-1.1/bin/
```
