# Plan 18, task 1: which swap chain setups Windows flips straight to the screen on this PC. Run by hand (not a ctest entry); its
# results are in docs/notes/fullscreen-probe-results.md.
add_executable(fullscreen_probe main.cpp)
target_link_libraries(fullscreen_probe PRIVATE d3d11 dxgi)
yavcu_common(fullscreen_probe)
