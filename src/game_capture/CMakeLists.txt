# yavcu-game-capture.dll (plan 22): OBS's game capture as a libobs plugin of the program's own. OBS's win-capture files and the
# shared code they use are compiled where they are (nothing under obs-studio/ is copied or changed; GPL-2.0-or-later, like the
# program), with OBS's own options (obs-studio/cmake/windows/compilerconfig.cmake and cmake/common/compiler_common.cmake: C17, /W3);
# the program's /W4 is for its own two files, plugin_main.c (instead of OBS's plugin-main.c: registers game capture only) and
# hook_files.c (instead of game-capture-file-init.c: no copying into ProgramData, no registry). win-capture itself is never loaded.
# The DLL is built beside yavcu.exe (decision 1); the engine opens it with the prebuilt data folder dist\core\win-capture\data.
set(OBS_WIN_CAPTURE "${OBS_ROOT}/plugins/win-capture")
set(OBS_SHARED "${OBS_ROOT}/shared")

find_package(jansson REQUIRED CONFIG)

set(YAVCU_GAME_CAPTURE_OBS_SOURCES
  "${OBS_WIN_CAPTURE}/game-capture.c"
  "${OBS_WIN_CAPTURE}/load-graphics-offsets.c"
  "${OBS_WIN_CAPTURE}/app-helpers.c"
  "${OBS_WIN_CAPTURE}/audio-helpers.c"
  "${OBS_WIN_CAPTURE}/cursor-capture.c"
  "${OBS_WIN_CAPTURE}/nt-stuff.c"
  "${OBS_WIN_CAPTURE}/compat-helpers.c"
  # OBS::ipc-util, OBS::inject-library and OBS::obfuscate: INTERFACE libraries in OBS's tree, whose files join each user.
  "${OBS_SHARED}/ipc-util/ipc-util/pipe-windows.c"
  "${OBS_SHARED}/obs-inject-library/inject-library.c"
  "${OBS_ROOT}/libobs/util/windows/obfuscate.c")
set(YAVCU_GAME_CAPTURE_OWN_SOURCES plugin_main.c hook_files.c)

add_library(yavcu-game-capture MODULE ${YAVCU_GAME_CAPTURE_OBS_SOURCES} ${YAVCU_GAME_CAPTURE_OWN_SOURCES})
target_include_directories(yavcu-game-capture PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${OBS_WIN_CAPTURE}"
  "${OBS_SHARED}/ipc-util"
  "${OBS_SHARED}/obs-inject-library"
  "${OBS_SHARED}/obs-hook-config"
  # util/windows/obfuscate.h, as OBS::obfuscate gives it: libobs's source folder (OBS's install-dev leaves the header out; the
  # other headers there are the same files as install-dev's).
  "${OBS_ROOT}/libobs")
target_link_libraries(yavcu-game-capture PRIVATE OBS::libobs OBS::w32-pthreads jansson::jansson psapi dwmapi shell32 ole32 uuid)
target_compile_options(yavcu-game-capture PRIVATE /utf-8 /permissive- /Zc:preprocessor)
target_compile_definitions(yavcu-game-capture PRIVATE
  OBS_VERSION="33.0.1" NOMINMAX UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
set_source_files_properties(${YAVCU_GAME_CAPTURE_OBS_SOURCES} PROPERTIES COMPILE_OPTIONS "/W3")
set_source_files_properties(${YAVCU_GAME_CAPTURE_OWN_SOURCES} PROPERTIES COMPILE_OPTIONS "/W4")
# OBS's own: "Remove once jansson has been fixed on obs-deps" (the static jansson asks for the static C runtime by default).
target_link_options(yavcu-game-capture PRIVATE /IGNORE:4098)
set_target_properties(yavcu-game-capture PROPERTIES
  PREFIX ""
  C_STANDARD 17
  C_STANDARD_REQUIRED ON
  RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit"
  LIBRARY_OUTPUT_DIRECTORY_RELWITHDEBINFO "${YAVCU_DIST}/bin/64bit")
# The engine opens the DLL at run time, so everything that links the engine (yavcu.exe, the engine check) is built after it.
add_dependencies(yavcu_engine yavcu-game-capture)
