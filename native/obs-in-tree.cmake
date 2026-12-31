# Used inside the pinned OBS Studio source tree, not the standalone core.
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
add_library(captureiq-dock MODULE native/plugin-main.cpp)
target_compile_features(captureiq-dock PRIVATE cxx_std_17)
target_link_libraries(captureiq-dock PRIVATE OBS::libobs OBS::frontend-api Qt6::Core Qt6::Widgets)
set_target_properties_obs(captureiq-dock PROPERTIES PREFIX "")
set_target_properties(captureiq-dock PROPERTIES
  BUILD_WITH_INSTALL_RPATH TRUE
  INSTALL_RPATH "@executable_path/../Frameworks"
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "org.captureiq.dock"
)
