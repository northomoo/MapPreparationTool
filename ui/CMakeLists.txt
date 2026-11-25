add_library(MapPreparationUi STATIC
  src/MapWidget.cpp
  src/UtmMapWidget.cpp
  src/MapPreparationWidget.cpp
  src/ProjectStartupDialog.cpp
  src/ExportLayersDialog.cpp
  include/MapPreparationUi/MapWidget.h
  include/MapPreparationUi/UtmMapWidget.h
  include/MapPreparationUi/MapPreparationWidget.h
  include/MapPreparationUi/ProjectStartupDialog.h
  include/MapPreparationUi/ExportLayersDialog.h
  forms/MapPreparationWidget.ui
)

add_library(MapPreparation::Ui ALIAS MapPreparationUi)

set_target_properties(MapPreparationUi PROPERTIES
  AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/forms"
)

target_include_directories(MapPreparationUi
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(MapPreparationUi
  PUBLIC
    MapPreparation::Core
    Qt5::Widgets
    Qt5::Network
)
