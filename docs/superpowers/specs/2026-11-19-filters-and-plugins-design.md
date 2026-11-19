# Filters and plugins: design

Date: 2026-11-19. Item 1 of HANDOFF's "Next plans" (the original design, `2026-11-14-yavcu-design.md`, sections 3 and 12,
step 3). The owner chose it on 2026-11-19 and wants all four uses: OBS's video filters (picture tweaks), OBS's audio filters
(clean-up), VST audio plugins, and third-party OBS plugins. Two plans: plan 14 loads the plugins, plan 15 builds the filter
windows. Plan 15 does not need plan 14's third-party loading to work (OBS's own filters are loaded today), but it comes after
it so the Add menus list third-party filters from the start.

Decisions of the owner (2026-11-19):
- Plugins: load every plugin found, a crash guard skips one that crashed the program while loading, and a Plugins dialog turns
  any off ("Auto + crash guard + list").
- The preview window shows the filtered picture, the same as the main window (no unfiltered toggle).
- The settings panel is OBS's own properties panel, compiled in, with keyboard fixes on top.
- No import of filters from OBS, no filter presets.

## Plan 14: plugins

### What the owner gets
- Third-party OBS plugins load at start, from:
  1. `%ProgramData%\obs-studio\plugins\<name>\bin\64bit\<name>.dll` (data in `...\<name>\data`), OBS's current layout;
  2. the legacy layout of an installed OBS: `<install>\obs-plugins\64bit\<name>.dll` with data in
     `<install>\data\obs-plugins\<name>`. `<install>` is the default value of `HKLM\SOFTWARE\OBS Studio`; no key, no
     legacy folder. That folder also holds OBS's own plugins: a DLL whose name is one of OBS's plugins (the folder names
     under `obs-studio/plugins` of the vendored source, plus every name under `dist\core`) is never loaded from there.
  A name found in both places loads from the first; the second is listed as "not loaded: a plugin of the same name is
  loaded". A name equal to one of OBS's own plugins is never loaded from `%ProgramData%` either.
- OBS's own plugins: the five loaded today (`win-dshow`, `win-wasapi`, `obs-filters`, `obs-vst`, `nv-filters`) plus
  `obs-vst3` (its scanner, `obs-vst3-scanner.exe`, is already in `dist\bin\64bit`). The rest stay unloaded for the reasons
  in `engine.cpp` (frontend-tools crashes, win-capture rewrites the machine-wide hook folder, rtmp-services contacts
  obsproject.com) and because they add nothing here. They are loaded as today (the safe list), before the third-party ones.
- Help > &Plugins... (object name `plugins`): a dialog listing every plugin found, OBS's own included, one row each: the
  name, the folder, the state ("loaded", "turned off", "failed to load", "closed the program while loading", "not loaded: a
  plugin of the same name is loaded", "OBS's own, not used by this program"), and a tick box "Load" for third-party ones
  (OBS's own rows have no tick box). Changes apply at the next start; the dialog says so in a line under the list. OK saves,
  Cancel discards. The list is keyboard reachable (a table with one row per plugin; Space toggles the tick of the current
  row). Ticking a crashed plugin tries it again at the next start.
- The crash guard: third-party plugins are loaded one at a time (`obs_open_module` and `obs_init_module`). Before each, the
  program writes the plugin's name and DLL path to `plugin_loading.txt` in the settings folder (where `yavcu.ini` is) and
  flushes it; after the plugin's `obs_init_module` returns (whether it succeeded or not) the file is deleted. At start, an
  existing `plugin_loading.txt` means that plugin crashed the program while loading: it is added to `[plugins] crashed`, the
  file is deleted, the plugin is not loaded, and a box tells the owner once for that crash: "The plugin <name> closed the
  program while it was loading, so it is not loaded any more. Help > Plugins... can try it again." (posted like the other
  notices; recorded instead of shown in a check's window). A crash after loading is not caught (it cannot be tied to a
  plugin).
- A plugin that fails without crashing (a missing DLL it needs, built for a newer libobs than 33.0.1, its load function
  returns false) is logged with libobs's reason and listed as "failed to load"; the rest load.
- Plugins that use the OBS frontend API get empty answers (`obs-frontend-api.dll` is shipped without a frontend behind it).
  One that crashes on that is caught by the guard.
- `yavcu.ini`, new group `[plugins]`: `off` (comma-separated plugin names the owner turned off) and `crashed` (names that
  crashed while loading). A name in `crashed` is not loaded; ticking it in the dialog removes it from `crashed` (and from
  `off`). Unknown names are kept as they are.

### How it works
- `src/core/plugin_list.{h,cpp}` (pure, unit-tested): from the found candidates (name, DLL path, data path, origin), OBS's own
  plugin names, and the `[plugins]` keys, decides each row's state and which to load, in order. Also reads and writes the
  marker file's text.
- `src/engine/plugin_loader.{h,cpp}`: finds the candidates (the two folders, the registry), runs the marker protocol, loads
  each with `obs_open_module` / `obs_init_module`, records the outcome per plugin; `Engine::start` calls it after
  `obs_load_core_modules` and before `obs_post_load_modules`. `Engine::plugins()` returns the rows for the dialog.
- Checks pass their own settings folder and may pass an extra plugin folder (`--plugin-folder <dir>`, checks only) used
  instead of the two real ones, so a check never loads the owner's plugins and never touches their marker file.
- Two test plugins are built with the program into `build\test-plugins` (never into `dist`): `yavcu-test-fail` (its
  `obs_module_load` returns false) and `yavcu-test-crash` (its `obs_module_load` calls `abort()`); plus `yavcu-test-ok`,
  which registers one video filter (`yavcu_test_filter`, a pass-through) so plan 15's checks can see a third-party filter.

### Checks
- Unit: `plugin_list` (every state, the order, OBS's names refused in both places, the duplicate rule, `off`/`crashed`, the
  marker's text), the `[plugins]` keys (round trip, unknown names kept).
- Engine check: the six OBS plugins load; `obs_get_source_properties("vst_filter")` and the VST 3 filter type exist.
- A plugin check (`yavcu.exe --check plugins`, a ctest entry): runs the program as a child process three times with a
  temporary settings folder and `--plugin-folder build\test-plugins`: the first run dies in `yavcu-test-crash`; the marker
  names it; the second run lists it as "closed the program while loading", loads `yavcu-test-ok`, lists `yavcu-test-fail` as
  "failed to load", and has no marker afterwards; the third run with `off=yavcu-test-ok` does not load it.
- ui check: the Plugins dialog by keyboard (opens from Help, rows and states, Space toggles, OK writes `[plugins]`, Cancel
  does not); the crash notice recorded once.

## Plan 15: filter windows

### What the owner gets
- Video > &Filters... (object name `videoFilters`) and Audio > &Filters... (object name `audioFilters`) each open a window
  ("Video Filters - Yet Another Video Capture Utility", "Audio Filters - ..."), modeless, one per kind (opening again raises
  it). The preview window's menus do not get the entry: there is one filter chain, on the capture.
- The window: on the left the filter list, one row per filter with a tick (on/off) and its name; under it the buttons
  &Add (a menu of the filter types for that kind, sorted by display name), &Remove, Move &Up, Move Do&wn. On the right the
  selected filter's settings, drawn by OBS's properties panel, with a &Defaults button under it. Close at the bottom.
  - Space toggles the current row's tick; F2 renames it (names are unique in the list; a clash is refused with a message);
    Delete removes it after a Yes/No box ("Remove the filter <name>?", No is the default); Ctrl+Up and Ctrl+Down move it.
  - A new filter is named after its type's display name, with " 2", " 3" added when that name is taken; it is selected.
  - Changes apply at once and are visible in the main window and the preview.
  - Escape closes the window. The window's geometry is kept per kind in `yavcu.ini` (`[filters] video_window_geometry`,
    `audio_window_geometry`, base64 like the preview's).
  - Keyboard fixes in the panel: every control gets an accessible name from its property's description (the label OBS shows
    beside it); the tab order is the list, the buttons, then the panel top to bottom, then Defaults and Close; the mouse wheel
    never changes a value (the panel's ignore-wheel widgets are used for every slider and spin box).
- The filter types listed: those `obs_enum_filter_types` returns whose output flags include `OBS_SOURCE_VIDEO` (video window)
  or `OBS_SOURCE_AUDIO` (audio window), without `OBS_SOURCE_CAP_DISABLED`, `OBS_SOURCE_DEPRECATED`, or the program's own ids
  (`yavcu_frame_tap`, `yavcu_sync_beep`). A type with both flags appears in both.
- A filter whose type is not loaded (its plugin turned off or missing) keeps its row, greyed, named "<name> (not available)",
  with no settings panel; its settings stay in the file and it works again once its plugin loads. It can be removed and moved.
- The filters are saved in `filters.json` in the settings folder, in OBS's own format: `{"filters": [ ... ]}` with each entry
  exactly what `obs_save_source` writes for a filter (id, versioned_id, name, enabled, settings, ...), in the list's order
  (OBS's scene collection format for a source's filters). The file is written about one second after a change and when the
  program closes, like `yavcu.ini`. An unreadable file is kept as `filters.bad.json`, the program starts with no filters,
  and a box says so once.
- No capture open: the windows still open and the list can be edited; the filters apply when a capture starts.
- The crash guard for saved filters (the owner, 2026-11-19: a saved filter that crashes when it is set up would otherwise
  crash the program at every start). The saved filters are set up one at a time: creating it from `filters.json`
  (`obs_load_source`, which runs the filter's create and update) and, when the first capture starts, attaching it to the
  capture (`obs_source_filter_add`, which runs its `filter_add`). Before each step the program writes the filter's kind
  (video or audio), name and type id to `filter_loading.txt` in the settings folder and flushes it; after the step returns
  the file is deleted. At start, an existing `filter_loading.txt` means that filter crashed the program while it was being
  set up:
  - the filter is held back: its entry stays in `filters.json` unchanged, it is not created, and its kind and name are added
    to `[filters] crashed` in `yavcu.ini` (comma-separated `video:<name>` / `audio:<name>`);
  - its row shows greyed, named "<name> (closed the program while starting)", with no settings panel; it can be moved and
    removed, and a Try &Again button (shown while such a row is selected) sets it up at once, under the same guard, and
    removes it from `crashed` when that succeeds;
  - a box tells the owner once for that crash: "The filter <name> closed the program while it was being set up, so it is
    not used. Its settings are kept. Video > Filters... can try it again." (Audio > Filters... for an audio filter; posted
    like the other notices; recorded instead of shown in a check's window).
  A filter held back this way does not hold back the others. Its plugin is not turned off (other filters of the same plugin
  may work).
  The marker also names its step ("set up", "add", "change"), and two more steps are guarded, because a crash in them must
  not leave a file that crashes at every start:
  - "add" (a filter added from the Add menu is created): the new filter is written to `filters.json` only after it has been
    created and attached, so after a crash it is not in the file; the box says once "The filter type <type> closed the program
    while it was added." and nothing is held back.
  - "change" (a setting changed in the panel, a rename, the tick, Defaults): `filters.json` is written only after the filter
    has taken the change, so after a crash the file holds the settings from before it, which were set up at the last start;
    the box says once "The filter <name> closed the program when its settings were changed. The settings from before the
    change are kept." and the filter is not held back.

### How it works
- `src/engine/filter_chain.{h,cpp}`: owns the user's filter sources (one reference each), separate from the capture source.
  Attaches them, in order, to each new capture source (`obs_source_filter_add`) and detaches them before the source is
  destroyed, so changing the capture device or format keeps them with their state. The program's own filters (the frame tap,
  the sync beep) are added first and stay outside the user's list: the list's moves are made relative to user filters only,
  so they never pass the program's filters. Load and save through `obs_load_source` / `obs_save_source`.
- The engine API: list the types per kind; add, remove, rename, enable, move; the list per kind; the settings of one
  (`obs_source_t*` for the panel, on the UI thread, as OBS does); save to and load from a path.
- Video filters run in libobs's render of the capture, before the frame tap copies the main texture, so frame generation,
  scaling, the limit and the preview see the filtered picture. A filter that changes the picture's size (Crop/Pad,
  Scaling/Aspect Ratio) changes the source's size; the canvas follows as it already does for a new capture size.
- Audio filters run on the capture's sound before it reaches the monitor; the sync beep stays first so the sync test
  measures through the user's filters.
- The panel: `obs-studio/shared/properties-view` and the helper widgets it needs from `obs-studio/shared/qt` (wrappers,
  plain-text-edit, vertical-scroll-area, slider-ignorewheel, icon-label, obs-spinbox) are compiled into `yavcu.exe` (GPL-2.0
  or later, like the program). Its update callback calls `obs_source_update`.
- `src/ui/filters_window.{h,cpp}`: the window; `MainWindow` owns the two (created on first open, destroyed at close).

### Checks
- Unit: the naming rule (unique names, " 2"), the move rule with hidden filters, the file's read and write (a round trip, an
  unreadable file, an entry of an unknown type kept), the filter marker's text with its three steps, the `[filters] crashed`
  key, and the decision at start (which filter is held back for each step).
- Engine check: a Color Correction filter (gamma) on the test pattern changes its pixels and turning it off restores them;
  the filters survive a source change; a save and load round trip gives the same list and settings; the frame tap and the
  beep stay hidden and first; an unknown type stays in the list as not available and is written back unchanged.
- A filter check (`yavcu.exe --check filters`, a ctest entry), like plan 14's plugin check: the test plugin `yavcu-test-ok`
  also registers `yavcu_test_crash_filter`, whose create calls `abort()` when its setting `crash` is true. With a temporary
  settings folder, `--plugin-folder build\test-plugins` and a `filters.json` holding a Color Correction, the crash filter
  (`crash` true) and a Sharpen: the first run dies; the marker names the crash filter and the step "set up"; the second run
  holds it back (`[filters] crashed`, its row greyed, the notice recorded once), sets up the other two, has no marker
  afterwards and leaves `filters.json` unchanged; Try Again with `crash` still true dies again under the guard and the third
  run holds it back again; with `crash` set false in the file Try Again sets it up and clears `crashed`. A "change" crash
  (setting `crash` true in a running child) leaves `filters.json` with `crash` false and the next run sets it up.
- Self-test: with three video filters on (Color Correction, Sharpen, Crop/Pad), frames flow with the existing judgements
  (presented + dropped + limited within 2 of handoffs, no tap skips) and the filters' graphics-card time per frame is
  reported.
- ui check: both windows by keyboard: open from the menus, Add (including `yavcu_test_filter` from the test plugin), the
  tick, rename (and a refused clash), Move Up/Down, Remove with its box, Defaults, the panel's controls have accessible names,
  tab order, Escape; `filters.json` written; the preview shows the filtered picture.
- Owner step: add Color Correction and an audio Noise Suppression on the console, a VST effect if one is installed, restart,
  and the filters are back.

## Left out
- Import of filters from an OBS scene collection (the owner, 2026-11-19).
- Filter presets (the original design: one remembered set in version 1).
- An unfiltered preview.
- Catching a plugin's crash after it has loaded, and a filter's crash after it has been set up (while it draws or processes
  sound): neither can be tied to one plugin or filter.
