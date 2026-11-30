add_library(MapPreparationCore STATIC
  src/GeoTiffExporter.cpp
  src/OpenSslPreload.cpp
  src/SmokeExport.cpp
  src/UtmBasemapEngine.cpp
  src/GdalTools.cpp
  src/LocalRaster.cpp
  src/ProjectFile.cpp
  include/MapPreparationCore/Basemap.h
  include/MapPreparationCore/GeoCoords.h
  include/MapPreparationCore/KmlCoords.h
  include/MapPreparationCore/TileMath.h
  include/MapPreparationCore/GeoTiffExporter.h
  include/MapPreparationCore/GdalTools.h
  include/MapPreparationCore/LocalRaster.h
  include/MapPreparationCore/OpenSslPreload.h
  include/MapPreparationCore/ProjectFile.h
  include/MapPreparationCore/SmokeExport.h
  include/MapPreparationCore/UtmBasemapEngine.h
)

add_library(MapPreparation::Core ALIAS MapPreparationCore)

target_include_directories(MapPreparationCore
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(MapPreparationCore
  PUBLIC
    Qt5::Network
    Qt5::Gui
)

# SmokeExport uses QApplication / QTimer from Widgets.
target_link_libraries(MapPreparationCore
  PRIVATE
    Qt5::Widgets
)
