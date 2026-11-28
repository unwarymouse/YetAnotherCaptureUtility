# Profiles: design

Date: 2026-11-27. Plan 25. The owner's other pick after plan 24 (ReShade effects): named sets of the program's settings and
filters, for example one per console. Design approved by the owner on 2026-11-27.

## Decisions (owner, 2026-11-27)
1. A profile holds everything: yavcu.ini and filters.json, the capture device, the keys and the preferred GPU included. The
   only exceptions are the PC's own settings below.
2. Explicit saving: changes still apply at once and the working state is kept for the next start as today, but a profile changes
   only when the owner chooses Save.
3. In the File menu, as a submenu, with no shortcut keys.
4. Loading a profile restarts the program, the way Preferred GPU does.
5. Unsaved changes: when switching profiles, closing the program, or choosing Save As, the owner is asked Save, Don't Save or
   Cancel.
6. Plan 24 follow-up: a new ReShade filter starts at `<program folder>\shaders` when that folder exists and no folder was used
   before.

## What the owner gets
- **File > `&Profile`** (object name `profileMenu`), after `Se&ttings...` and before the separator above `E&xit`:
  - One entry per profile, sorted by name ignoring capital letters, with exclusive ticks on the profile in use: `&1 <name>`
    to `&9 <name>`, then `<name>` with no access key. Object names `profile1`, `profile2` and so on. An unsaved profile's
    entry ends with ` *`.
  - With no profiles, one disabled entry: `No profiles`.
  - A separator.
  - `&Save` (object name `profileSave`): saves to the profile in use. With no profile in use, it works as Save As.
  - `Save &As...` (object name `profileSaveAs`).
  - `&Rename...` (object name `profileRename`) and `&Delete...` (object name `profileDelete`): both disabled with no
    profile in use.
  - The submenu's status tip: `Named sets of all the settings and filters. Loading a profile starts the program again.`
- **The window title:** `Yet Another Video Capture Utility - <name>`, with ` *` after the name when the profile has unsaved
  changes. Without a profile, the title is as today.
- **Save As:** a dialog titled `Save Profile As` with one line edit, labelled `Profile &name:`, and OK and Cancel. Its
  text starts as the name in use, or as empty. A bad name keeps the dialog open and shows the reason under the field, as a label
  that is the field's accessible description (read by the screen reader):
  - `Enter a name.`
  - `A name cannot contain \ / : * ? " < > |.`
  - `<name> is a name Windows keeps for itself.` (CON, PRN, AUX, NUL, COM1 to COM9, LPT1 to LPT9, with or without an
    extension)
  - `A name cannot end with a dot or a space.`
  - `A profile named <name> already exists.` (capital letters do not count)

  If the profile in use has unsaved changes, Save As first asks the unsaved-changes question. Save writes to the profile in use
  first, and the new profile then gets the same state. On OK, the profile is written, becomes the profile in use, and has
  no unsaved changes.
- **Rename:** the same dialog, titled `Rename Profile`, starting with the name. It renames the folder and keeps the profile in
  use.
- **Delete:** a question box titled `Delete Profile`, `Delete the profile <name>? Its saved settings and filters are
  removed.`, with Yes and No (No is the default). Only the profile in use can be deleted, because the menu acts on it. After
  deleting, no profile is in use and the working state stays as it is.
- **Loading** (choosing an entry that is not ticked):
  1. If the profile in use has unsaved changes, the question box `Profile`, `Save the changes to profile <name>?`, with Save
     (the default), Don't Save and Cancel. Cancel stops.

     With no profile in use (also after Delete), the working state is stored nowhere, so the load asks first (the owner's
     decision on the final review, 2026-11-27): the question box `Profile`, `Replace the current settings and filters with
     profile <name>?`, with `Save &As...`, `&Replace` and `&Cancel` (Cancel is the default and Escape). Save As... opens the
     Save As dialog, so the current state is kept as a new profile first; if the dialog is cancelled the load stops, and on OK
     the load goes on to the chosen profile. Replace loads. Cancel stops.
  2. The program writes the chosen profile's settings into yavcu.ini, keeping the PC's own settings, and its filters.json over
     the program's filters.json. It marks that profile in use and saves the settings.
  3. It starts itself again with the same command line and quits, as Preferred GPU's restart does (`src/app/main.cpp`, the
     restart path).

  A profile whose files cannot be read gives a notice in the program's notice style, `The profile <name> could not be
  loaded: <reason>.`, and nothing changes.
- **Closing the program** with unsaved changes asks the same question. Save saves and closes. Don't Save closes, and the working
  state is still kept for the next start as today, with the profile left unchanged. Cancel keeps the program open. A close
  from Windows ending the session does not ask; it saves the working state as today.
- **The PC's own settings** stay the same in every profile. They are never written to a profile and never replaced by loading
  one:
  - the window positions: `[view] window_geometry`, `[preview] window_geometry`, `[filters] video_window_geometry`, and
    `[filters] audio_window_geometry`;
  - every `*_notice_shown` key, and `[preview] initialized`;
  - the crash records: `[plugins] crashed` and `[filters] crashed`;
  - which plugins are switched off: `[plugins] off`;
  - `[reshade] last_folder`;
  - the new `[profiles]` section.

  Every other key is the profile's, and so is every key added later, unless it is put on this list. A profile's yavcu.ini holds
  only the profile's keys.
- **Settings:** `[profiles] current=<name>`. Empty or missing means no profile is in use. If the profile named there no
  longer exists, no profile is in use.
- **Where profiles are kept:** `<settings folder>\profiles\<name>\yavcu.ini` and `filters.json`, where the settings
  folder is the folder of yavcu.ini (the program's folder). Folders without a yavcu.ini are not listed.
- **Unsaved changes:** the profile's keys in the working state differ from the profile's yavcu.ini, or the working filters
  differ from its filters.json. Values are compared as text after the settings' own writing (so the same state always gives the
  same text), and filters.json is compared as JSON values (key order does not count). The check runs after each settings save
  and each filters save, and on opening the File menu.
- **Plan 24 follow-up:** when `[reshade] last_folder` is empty and `<program folder>\shaders` exists, a new ReShade filter's
  Shaders folder starts there.

## How it works
- `core/profiles.{h,cpp}` (pure, unit-tested):
  - the list of the PC's own keys, with `IsPcKey(section, key)`;
  - `ProfileText(settings_text)`, the settings text without the PC's keys;
  - `MergeProfile(working_text, profile_text)`, the working settings with the profile's keys replaced and the PC's keys kept;
  - `CheckProfileName(name, existing)`, which returns the reason text or empty;
  - `SameFilters(a_json, b_json)`;
  - the menu texts.
- `ui/profiles_menu.{h,cpp}` (or a part of `main_window_menus.cpp`): the submenu, the dialogs and the questions. It uses the
  window's existing settings and filters saving.
- The restart reuses plan 23's restart path. Before a load, the settings are saved, and the filters are saved from the
  profile's file, never from the running state.
- Checks never restart the program: a check-only switch stops the restart, and the check reads the written files instead.
- The settings' header comment gains a line for `[profiles] current`.

## Checks
- **Unit tests:**
  - every PC key is left out of `ProfileText` and kept by `MergeProfile`;
  - an unknown or new key counts as the profile's;
  - every name rule with its reason;
  - case-insensitive clashes;
  - `SameFilters` with keys in another order;
  - the `[profiles] current` round trip;
  - the menu texts with ` *`, `&1`, and the tenth entry without an access key.
- **ui check (temporary settings folder only):**
  - the submenu's place, texts, object names, unique access keys, status tip, and which entries are enabled;
  - Save As with each bad name (the reason is the field's accessible description, and the dialog stays open), then a good
    name: the files are written, the tick is set, and the title shows the name;
  - a change gives ` *` in the menu and the title; Save clears it;
  - Rename renames the folder; Delete, answered Yes by the check, removes it;
  - loading with unsaved changes, answered Cancel, changes nothing; answered Don't Save, the files are written, the restart
    is stopped by the check switch, and the window positions and other PC keys are kept;
  - loading with no profile in use asks the replace question: Cancel changes nothing; Replace loads, with the restart counted;
    Save As with the dialog cancelled stops the load; Save As with a name makes that profile, then loads;
  - the closing question;
  - the shaders default: with `<program folder>\shaders` present in the check's folder and no last folder, a new ReShade filter
    starts there.

  The check stays silent and in the background, and the guard line holds.
- **Owner step 65:**
  1. Make two profiles, for example two consoles with different devices and filters.
  2. Switch between them: the question, the restart, and each profile coming back right.
  3. Check that the window position stays.
  4. Check the screen reader's reading of the dialogs.

## Known limits
- Loading a profile always restarts the program, which takes a few seconds.
- A profile's capture device that is missing at the start behaves as a missing device does today.
- Profiles are kept next to the program, like yavcu.ini. Copying the program's folder copies the profiles.

## Not in this plan
- Shortcut keys for profiles, and a profile chosen on the command line.
- Import and export, and sharing parts of profiles.
- Applying a profile without a restart.
