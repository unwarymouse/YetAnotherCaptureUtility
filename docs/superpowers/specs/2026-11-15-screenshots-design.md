# Screenshots and a Settings dialog for their keys: design

Date: 2026-11-15. Asked for by the owner during plan 7: "Take screenshot (raw) and Take screenshot (processed). F11 for raw, f12 for process. Make a screenshots directory in the same place as the .exe and screenshots go there (date.jpg). Make a File->Settings popup for that one so the user can change key bindings"; then: "put the screenshot actions under View. Also third screenshot key F10, take raw and processed at the same time". Built on the plan 7 branch, because the processed screenshot is the scaled picture.

## What the owner gets
- **View** gets, after a separator at its end, three entries:
  1. `Take Screenshot (Raw)`, default key F11
  2. `Take Screenshot (Processed)`, default key F12
  3. `Take Screenshot (Both)`, default key F10
  Each has an access key that is unique in View (chosen from the letters View does not use yet).
- **Raw**: the captured frame as the capture source delivered it, at the capture's full size, before the crop, the scaling and frame generation.
- **Processed**: the picture as it is drawn in the window's picture area: after the crop and the scaling filter, at the size shown, with the black around it if there is any. Always a real frame, never an in-between frame.
- **Both**: one raw and one processed file of the same source frame.
- **Where**: a folder `screenshots` beside `yavcu.exe`, made the first time a screenshot is taken.
- **File names**: the local date and time and the kind, `2026-11-15_14-30-05_raw.jpg` and `2026-11-15_14-30-05_processed.jpg`. If the name exists already (two in one second), `_2`, `_3`, ... is added before `.jpg`. JPEG, quality 95. The kind is always in the name, so the two files of "Both" and single shots sort together and never collide.
- **Feedback**: the status bar says "Screenshot saved: <file name>" (for Both: "Screenshots saved: <raw name> and <processed name>"). With no picture yet: "There is no picture to take a screenshot of." If a file cannot be written, a message box says which file and why, every time it happens (in fullscreen the status bar is hidden, so a failure must not be silent).
- The keys work in fullscreen.
- **File > Settings...** (`Se&ttings...`, before the last separator and Exit): a dialog "Settings" with a group "Screenshot keys": one row for each of the three actions with its name, the key it has now (a read-only field, accessible name "Key for <action>"), and a `Change...` button; below, `Reset to Defaults`, OK and Cancel.
  - `Change...` opens a small box: "Press the new key for <action>. Esc cancels." The next key press, with its Ctrl, Shift and Alt, becomes the key. Esc, Tab, Enter and Space alone are not accepted as keys (they keep working the dialog). Alt+F4 closes the box without a change, as Esc does. The keys Windows uses for windows are never accepted, in the box or from `yavcu.ini`: Alt+F4, Alt+Space, Alt+Tab, Alt+Esc, Ctrl+Esc, Ctrl+Shift+Esc (Windows takes the last two first), and any key with the Windows key held (added after the review of the first build: Alt+F4 pressed to close the box had become the screenshot's key). The keys that move through the window or open its context menu are never accepted either (added after the final review of plan 7: with the menu bar in its keyboard mode they would fire the screenshot instead of moving across the menus): without Ctrl or Alt (Shift alone does not count), no letter (of any alphabet), digit, arrow key, Home, End, Page Up, Page Down, Insert, Delete or Backspace; never the Applications (context menu) key; never Shift+F10; never Shift+Tab (it moves the focus backwards). Function keys alone stay allowed (F10, F11 and F12 are the defaults). A value from `yavcu.ini` that breaks the rule reads as the key's default, as an unusable key does. A key that another entry of the window's menus already uses, or another row of the dialog, is refused: "<key> is already used by <entry>."
  - Tab moves through the dialog in visual order; nothing in it takes the keyboard away except the box opened by `Change...`.
  - OK saves at once; Cancel changes nothing.
- **Fullscreen's key**: F11 goes to the raw screenshot, as asked. View > Fullscreen keeps Alt+Enter and the double-click, and loses F11.

## Settings (`yavcu.ini`)
`[keys] screenshot_raw` (default `F11`), `screenshot_processed` (default `F12`), `screenshot_both` (default `F10`), in Qt's portable key text; an empty value means no key; an unreadable value reads as the default with a log warning.

## How
- Raw: the output's copy of the newest captured frame (the texture the presenter keeps, before any pass) is read back. Processed: the back buffer of the next present of a real frame (the existing capture used by the checks). Both: the two are taken at the same present, so they show the same source frame.
- Encoding to JPEG with Qt if the built program has Qt's JPEG writer (`QImageWriter::supportedImageFormats()` contains `jpg`), otherwise with the Windows Imaging Component; the plan checks which and uses one.
- The folder is next to the program (`QCoreApplication::applicationDirPath()` + `/screenshots`). This is the one exception to the rule that a run of the program writes nothing into its own folder. In a check's window the folder is a temporary one given by the check; a check never writes beside the program.
- F10: Windows also uses F10 to activate the menu bar. The program used F10 for an action before plan 5, but what Windows does besides was never verified. The UI check must show that pressing the key triggers the action once and leaves no menu active; if the menu bar is activated as well, the window swallows that (the menu's activation by F10 only, not by Alt).
- The existing check "no action of the window has F10 as a shortcut" (it guarded the removal of Announce Status) becomes "F10 belongs to Take Screenshot (Both) and to no other action"; "View has no action announceStatus" stays.

## Not in this piece
Rebinding other keys; PNG or other formats; a chooser for the folder; a screenshot of an in-between frame; a sound or a spoken message on success.

## Checks
- Unit: the file name from a date and time and a kind; the `_2`, `_3` rule; the key texts (round trip, empty, unreadable); the rule for keys that are not accepted; the conflict rule.
- UI check: the three View entries, their keys and unique access keys; File > Settings... and the dialog's controls, names, tab order; a key changed through the dialog is the action's key, is saved and restored; a conflicting key is refused with the entry's name; Reset to Defaults; each kind of screenshot into a temporary folder: the files exist, are JPEG, the raw one has the capture's size and the processed one the picture area's size; Both gives two files with the same date and time; a folder that cannot be written records the failure text; F10 triggers its action once and leaves no menu active; Fullscreen answers Alt+Enter and no longer F11; no announcement is sent.
- HANDOFF: the feature, the keys, the exception for the folder, owner steps (take each kind, find the files, change a key).
