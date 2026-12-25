cmake_minimum_required(VERSION 3.21)
project(stock-monitor LANGUAGES CXX RC)

add_executable(stock-monitor WIN32
  src/main.cpp
  src/config.cpp
  src/symbols.cpp
  src/quotes.cpp
  src/refresh.cpp
  src/sessions.cpp
  src/season.cpp
  src/move.cpp
  src/reward.cpp
  src/snap.cpp
  src/render.cpp
  src/trayicon.cpp
  src/stock-monitor.rc
  src/stock-monitor.manifest
)
set_property(SOURCE src/stock-monitor.rc APPEND PROPERTY
  OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/stock-monitor.ico;${CMAKE_CURRENT_SOURCE_DIR}/src/stock-monitor.manifest")

target_compile_features(stock-monitor PRIVATE cxx_std_17)
target_compile_definitions(stock-monitor PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  WINVER=0x0A00 _WIN32_WINNT=0x0A00
)
target_include_directories(stock-monitor PRIVATE src)

if(MSVC)
  target_compile_options(stock-monitor PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/W4;/permissive-;/GS>"
    "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release>>:/O1>")
  set_property(TARGET stock-monitor PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

target_link_libraries(stock-monitor PRIVATE
  user32 gdi32 shell32 dwmapi winhttp comdlg32 advapi32
)
if(MSVC)
  target_link_options(stock-monitor PRIVATE /STACK:8388608)
endif()

set_target_properties(stock-monitor PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}"
)

option(BUILD_TESTING "Include the offline --self-test command" ON)
if(BUILD_TESTING)
  enable_testing()
  target_sources(stock-monitor PRIVATE src/selftest.cpp)
  target_compile_definitions(stock-monitor PRIVATE STOCK_MONITOR_SELFTEST)
  add_test(NAME stock-monitor-selftest COMMAND stock-monitor --self-test)
endif()

# Never stage the working directory: it can include personal settings and test artifacts.
install(TARGETS stock-monitor RUNTIME DESTINATION .)
install(FILES LICENSE DESTINATION .)
