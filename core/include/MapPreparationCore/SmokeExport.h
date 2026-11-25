#pragma once

#include <MapPreparationCore/GeoTiffExporter.h>

#include <QString>

class QApplication;

namespace MapPreparationCore
{

// Headless GeoTIFF/COG export used by --smoke-export / --smoke-export-cog.
int runSmokeExport(QApplication &app,
           const QString &fileName,
           const QString &basemapId,
           GeoTiffExporter::Format format,
           int outputEpsg = 3857);

// Synthetic Mercator mosaic → UTM via GdalTools (verifies gdalwarp subprocess).
int runSmokeUtmGdalWarp();

// Round-trip selection bbox through ProjectFile save/load.
int runSmokeProjectSelection();

} // namespace MapPreparationCore
