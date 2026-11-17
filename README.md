# MapPreparationTool (MVP)

Local Qt 5.15 Widgets app for selecting a map rectangle and exporting a georeferenced **GeoTIFF** (WGS84 / EPSG:4326).

## Requirements (this machine)

- Qt **5.15.2** MinGW 64-bit: `C:\Users\Norbert\Qt\5.15.2\mingw81_64`
- MinGW toolchain: `C:\Users\Norbert\Qt\Tools\mingw810_64\bin`
- CMake 3.16+ and Ninja (already installed via WinGet)
- **OpenSSL 1.1** DLLs (`libssl-1_1-x64.dll`, `libcrypto-1_1-x64.dll`) for HTTPS OSM tiles — vendored under `third_party/openssl-1.1/bin` and copied next to the exe on build

**Not required for MVP:** GDAL (GeoTIFF tags are written by a small built-in writer).

## Why not QWebEngineView + Leaflet?

Qt **WebEngine is not available for MinGW** on Windows (only `win64_msvc2019_64`), and this PC has **no MSVC/Visual Studio** install. MVP therefore uses a **native OSM slippy-map widget** (same UX: pan, zoom, rectangle select, OSM tiles). A WebEngine/Leaflet backend can replace `MapWidget` later when an MSVC Qt kit is present.

## Open / build / run

PowerShell:

```powershell
$env:PATH = "C:\Users\Norbert\Qt\Tools\mingw810_64\bin;C:\Users\Norbert\Qt\5.15.2\mingw81_64\bin;C:\Users\Norbert\MapPreparationTool\third_party\openssl-1.1\bin;" + $env:PATH

cd C:\Users\Norbert\MapPreparationTool
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH="C:/Users/Norbert/Qt/5.15.2/mingw81_64" -DCMAKE_BUILD_TYPE=Release
cmake --build build
.\build\MapPreparationTool.exe
```

Headless export smoke test:

```powershell
.\build\MapPreparationTool.exe --smoke-export
# writes %TEMP%\MapPreparationToolSmoke\smoke.tif
```

## Usage

1. **Pan:** left-drag  
2. **Zoom:** mouse wheel  
3. **Select rectangle:** right-drag (or Shift+left-drag)  
4. Set **resolution**, **folder**, **filename**, keep format **GeoTIFF**  
5. Click **Download selected rectangle** — only the selected bbox is fetched/stitched (not the whole viewport unless they match)

## Resolution choices

Dropdown values are **longest-side pixel targets**: **1024 / 2048 / 4096**.

Export flow:

1. Pick an OSM zoom where the bbox’s longer edge is about that many pixels  
2. Download only tiles intersecting the bbox  
3. Crop to the exact WGS84 rectangle  
4. Scale so the longest side equals the chosen size  

Pixel size in the GeoTIFF is then `(Δlon / width)` and `(Δlat / height)` degrees.

## GeoTIFF implementation

- **No GDAL** on this machine → custom uncompressed RGB GeoTIFF writer  
- Tags: `ModelTiepoint`, `ModelPixelScale`, `GeoKeyDirectory` (Geographic / WGS 84 / EPSG:4326)  
- Readable by QGIS and GDAL-based tools for basic display/georeference checks  

## Known limits (MVP)

| Topic | Status |
|--------|--------|
| Basemap | **OSM only** — Google / Esri listed in UI but not wired (no API key) |
| Map engine | Native tiles, not Leaflet/WebEngine (see above) |
| Formats | GeoTIFF only — COG and JPG disabled/TODO |
| Tile cap | Max **256** OSM tiles per export (shrink selection or lower resolution) |
| Attribution | OSM tiles; respect [OSM tile usage policy](https://operations.osmfoundation.org/policies/tiles/) for heavy use |

## Project layout

```
MapPreparationTool/
  CMakeLists.txt
  README.md
  src/
    main.cpp
    MainWindow.*
    MapWidget.*      # OSM map + selection
    GeoTiffExporter.*# tile download + GeoTIFF
    TileMath.h
```
