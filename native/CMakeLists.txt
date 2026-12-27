cmake_minimum_required(VERSION 3.27)
project(liftoff CXX)
set(CMAKE_CXX_STANDARD 26)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wimplicit-fallthrough)

find_package(PkgConfig REQUIRED)
pkg_check_modules(deps REQUIRED IMPORTED_TARGET hyprland libdrm libinput libudev pangocairo pixman-1 wayland-server xkbcommon lua)
add_library(liftoff SHARED main.cpp)
# No hidden visibility: Hyprland's managers are inline variables in its headers
# (g_pEventLoopManager and the rest), and hiding them gives the plugin null copies
# of its own. Our code keeps to itself through anonymous namespaces instead.
set_target_properties(liftoff PROPERTIES PREFIX "")
# Only the headers: every symbol comes from the running Hyprland.
target_include_directories(liftoff SYSTEM PRIVATE ${deps_INCLUDE_DIRS})

enable_testing()
add_executable(swipe-test tests/swipe.cpp)
add_test(NAME swipe COMMAND swipe-test)
add_executable(touch-test tests/touch.cpp)
add_test(NAME touch COMMAND touch-test)

# Only for a throwaway Hyprland; never installed.
add_library(probe SHARED EXCLUDE_FROM_ALL tests/probe.cpp)
set_target_properties(probe PROPERTIES PREFIX "")
target_include_directories(probe SYSTEM PRIVATE ${deps_INCLUDE_DIRS})

# Only for finding out how touch events arrive on a device; never installed.
add_library(touchprobe SHARED EXCLUDE_FROM_ALL tests/touchprobe.cpp)
set_target_properties(touchprobe PROPERTIES PREFIX "")
target_include_directories(touchprobe SYSTEM PRIVATE ${deps_INCLUDE_DIRS})
