# Plan 14's test plugins, built for the plugin check and the ui check only: never copied into dist. Each goes to
# test-plugins/<name>/bin/64bit/<name>.dll, the layout of %ProgramData%\obs-studio\plugins.
function(yavcu_test_plugin name source)
  add_library(${name} MODULE ${source})
  target_link_libraries(${name} PRIVATE OBS::libobs)
  yavcu_common(${name})
  set(dir "${CMAKE_BINARY_DIR}/test-plugins/${name}/bin/64bit")
  # The generator expression keeps the Visual Studio generator from adding a per-configuration folder.
  set_target_properties(${name} PROPERTIES
    PREFIX ""
    OUTPUT_NAME ${name}
    LIBRARY_OUTPUT_DIRECTORY "${dir}$<0:>"
    RUNTIME_OUTPUT_DIRECTORY "${dir}$<0:>")
endfunction()
yavcu_test_plugin(yavcu-test-ok yavcu_test_ok.cpp)
yavcu_test_plugin(yavcu-test-fail yavcu_test_fail.cpp)
yavcu_test_plugin(yavcu-test-crash yavcu_test_crash.cpp)
