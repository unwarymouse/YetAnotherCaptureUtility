# No announcements, and an advanced status bar: design

Date: 2026-11-15. Two requests of the owner, in their words: "the app doesn't need tts support" (asked whether that means the existing screen reader announcements too: yes, remove them altogether), and "status bar is great, maybe even include an advanced status bar toggle in the view menu. Put even more information on it".

## Part A: no announcements

### What changes for the owner
- The program no longer sends anything to a screen reader to be spoken. Nothing is said when a picture appears, a setting changes, the capture device changes, the signal is lost, the zoom changes, or Windows high contrast changes.
- View > Announce Status and its F10 shortcut are gone. F10 has no meaning of its own in the program any more.
- What told the owner about a change by voice now tells it on the status bar, as text, for 3 seconds: every message that was announced and was not already visible somewhere becomes a status bar message. Messages that are already on the screen as the capture message page ("Starting the capture...", "No picture ...") are simply no longer spoken. "Capture signal lost" is not one of them: when the signal is lost the last picture stays and only the capture field of the status bar reads "no signal", so "Capture signal lost" is a status bar message now (as built).
- In fullscreen the status bar is hidden, so these messages are not visible there (before, they were spoken). This is a known limit; an on-picture display is a later piece.
- Unchanged: keyboard access, access keys, the names and descriptions on controls, the one-time message box about frame generation and VSync, the dialog texts.

### In the code
- `MainWindow::announce`, `announceAlways`, `last_announcement_`, `statusAnnouncement()` and the Announce Status action are removed. No `QAccessibleAnnouncementEvent` is left in `src/` (the Capture Device dialog's one for "no capture device" goes too; its label stays visible).
- `MainWindow::feedback(text)` is the one way to tell the user something: `statusBar()->showMessage(text, 3000)`. Every former `announce`/`announceAlways` call either becomes `feedback(...)` or, where the same text is shown by `showMessage(...)` on the capture message page, is deleted.
- For the checks the window keeps what it showed: `QStringList messagesForCheck() const` and `void clearMessagesForCheck()`, filled by `feedback` only when the window runs inside a check (`checks_only_`).
- The check harness loses its announcement recorder (`QAccessible::installUpdateHandler`, `check::Announcements()`); the checks read `window.messagesForCheck()` instead. A check that verified an announced text verifies the status bar message with the same text; a check on a text that is no longer shown anywhere ("Picture shown" as an announcement of the first picture) is replaced by a check on what is visible (the picture page is the current page). Check sentences say "shows the message", not "announces".
- A new check: no announcement is sent at all during the UI check. The harness installs an update handler that only counts `QAccessible::Announcement` events, and the check requires 0 at the end.

## Part B: View > Advanced Status Bar

### What the owner gets
- View > Advanced Status Bar (`&Advanced Status Bar`, a tick entry, off by default, saved as `[view] advanced_status_bar`). Turning it on shows a second bar directly above the status bar with more figures; turning it off hides it. Both bars are hidden in fullscreen, as the status bar is today.
- The fields, left to right, each a short text:

| Field | Example | Meaning |
|---|---|---|
| To screen | `To screen 67 ms` | mean time from picking a frame up to showing it on the monitor, real frames, last 2 seconds; `To screen --` before the first figure |
| On-screen jitter | `Jitter 0.3 ms` | spread of the time between frames on the monitor, last 2 seconds; `Jitter --` before the first figure |
| Capture rate | `In 30.00 fps` | the source's own rate, from the capture timestamps; `In --` before two frames |
| Monitor | `Monitor 60 Hz` | refresh rate of the screen the window is on |
| Scale | `Scale 60 %` | shown picture width against the (cropped) captured width; `Scale --` without a picture |
| Generator | `Gen 1.5 ms` | time the frame generator takes per frame; `Gen off` when it is not running |
| Audio delay | `Audio +42 ms` | the delay applied to the sound now (automatic part plus Sync Offset), with its sign |
| VSync | `VSync on` / `VSync off` | the setting; `VSync on (frame gen)` when frame generation forces it while the setting is off |
| Crop | `Crop off` / `Crop T0 B0 L256 R256` | the crop setting |
| Late | `Late 35` | frames whose copy arrived late since the capture started |
| Missed | `Unseen 2` | presents whose time on the screen could not be measured, counted over the last 2 seconds; `Unseen --` before the first figure |

- The existing six status fields do not change.

### In the code
- Pure text building in `core/status_text.h/.cpp`: one function per field taking plain numbers, unit tested (rounding, the `--` cases, the sign of the audio delay, the crop text).
- The bar is a `QFrame` (no context menu) below the picture area in the central widget, with one `QLabel` per field in a wrapping `FlowLayout` (the bar takes more rows in a narrow window), object name `advancedStatusBar`, accessible name "Advanced status bar"; each label has an accessible description as the status fields have, and a fixed minimum width from its widest text, so a changing figure moves nothing. A screen reader's "read status bar" command is expected to read the status bar object's name and its children (not tested with a screen reader; the owner's step 32 in HANDOFF asks for the result), so the window's `QStatusBar` gets its own accessible interface (a `QAccessible` factory, role StatusBar) whose name is the current message followed, while the advanced bar is on and shown, by the eleven texts separated by ", "; the six fields stay its children, and no event announces a change of the name.
- While the bar is on, the window turns the output stage's display timing on (`OutputStage::setDisplayTiming(true)`) and, every 2 seconds, reads the display figures and turns it on again, which starts them afresh: the figures are those of the last 2 seconds. While it is off, display timing is off and nothing is polled (as today). In fullscreen, where the bar is hidden, the cycle is paused too (the setting stays on) and starts again when fullscreen ends. The checks' own use of display timing (`setDisplayTimingForCheck`) must not be disturbed: the 2-second cycle runs only while the bar is on, and the UI check turns the bar on only inside its own section.
- `QStringList MainWindow::advancedStatusTexts() const` for the checks.

## Not in this piece
An on-picture display for fullscreen, graphs, per-field choice, the delay of frame generation (HANDOFF, next plans).

## Checks
- Unit: the field texts.
- UI check: no announcement event during the whole check; messages appear on the status bar with the expected texts; View has no Announce Status and F10 is not a shortcut of any action; the Advanced Status Bar entry toggles the bar, the setting and a status message ("Advanced status bar on" / "Advanced status bar off"); with it on, after 3 seconds on the test pattern the eleven fields have texts of the expected forms (To screen and Jitter with numbers, In 30.00 fps within 0.5, Monitor with the screen's rate, Gen off, VSync on, Crop off); the bar is hidden again after the toggle and at the end of the section.
