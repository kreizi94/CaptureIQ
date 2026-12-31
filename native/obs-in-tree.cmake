# Used inside the pinned OBS Studio source tree, not the standalone core.
find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
find_package(CURL REQUIRED)
add_library(captureiq-dock MODULE native/plugin-main.cpp)
target_compile_features(captureiq-dock PRIVATE cxx_std_17)
target_link_libraries(captureiq-dock PRIVATE OBS::libobs OBS::frontend-api Qt6::Core Qt6::Widgets CURL::libcurl)
set(ci_build "$ENV{GITHUB_RUN_NUMBER}")
set(ci_attempt "$ENV{GITHUB_RUN_ATTEMPT}")
if(NOT ci_build MATCHES "^[0-9]+$")
  set(ci_build 0)
endif()
if(NOT ci_attempt MATCHES "^[0-9]+$")
  set(ci_attempt 0)
endif()
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/version.txt" ci_version LIMIT_COUNT 1)
if(NOT ci_version MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
  message(FATAL_ERROR "Invalid CaptureIQ version")
endif()
target_compile_definitions(captureiq-dock PRIVATE CAPTUREIQ_BUILD=${ci_build} CAPTUREIQ_BUILD_ATTEMPT=${ci_attempt} CAPTUREIQ_VERSION="${ci_version}-dev")
set_target_properties_obs(captureiq-dock PROPERTIES PREFIX "")
set_target_properties(captureiq-dock PROPERTIES
  BUILD_WITH_INSTALL_RPATH TRUE
  INSTALL_RPATH "@executable_path/../Frameworks"
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "org.captureiq.dock"
)
