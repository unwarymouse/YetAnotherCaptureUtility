# Plan 16, task 1: what Microsoft's 11-on-12 layer does on this PC. Run by hand (not a ctest entry); its results are in
# docs/notes/d3d12-probe-results.md. It links yavcu_output for AmfFrc only.
add_executable(d3d12_probe main.cpp)
target_link_libraries(d3d12_probe PRIVATE yavcu_output d3d11 d3d12 dxgi d3dcompiler)
yavcu_common(d3d12_probe)
