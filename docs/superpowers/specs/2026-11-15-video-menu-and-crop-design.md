# Video menu, crop and VSync: design

Date: 2026-11-15. Asked for by the owner: "put in a video menu with related video settings"; the end goal is the video versatility of Lossless Scaling's options (reference: `<owner's notes>\Lossless_Scaling_3.2.2_Options_Reference.docx`). This is the first piece: the menu itself, and the two options that need no new picture pipeline.

## What the owner gets
- A new top-level menu **Video** between View and Audio, access key Alt+D (`Vi&deo`; Alt+V stays View). The menu bar reads File, View, Video, Audio, Help.
- Video holds, in this order:
  1. **Frame Generation** submenu (Off, Auto, Always x2), moved from View unchanged.
  2. **Keep Aspect Ratio**, moved from View unchanged.
  3. **VSync** (new, ticked by default). Unticked, the picture is presented at once and may tear; the delay to the screen is shorter. While frame generation is active VSync is always used (the two frames of a pair must be one refresh apart); the menu item keeps its state. The first time frame generation is turned on (or VSync is turned off while it is on) a message box says once that frame generation always uses VSync (`[framegen] vsync_notice_shown` remembers it); the status tip of the item says so too.
  4. **Crop...** (new): a dialog with four number fields, Top, Bottom, Left, Right, in pixels of the captured picture, and Reset, OK and Cancel. It trims the edges before the picture is fitted into the window, for black bars or a border in the console's picture.
- View keeps the window's own things: Fullscreen, Always on Top, the three Zoom entries, Show Status Bar, Dark Mode, Preferred Display, Announce Status.
- Every new entry has an access key that is unique in its menu, is announced when changed ("VSync on", "VSync off", "Crop top 0, bottom 140, left 0, right 0", "Crop off"), and is saved in `yavcu.ini`.

## Mapping to Lossless Scaling
| Lossless Scaling | Here, after this piece |
|---|---|
| Frame Generation: type, mode | Video > Frame Generation (Off, Auto, Always x2) |
| Scaling > Aspect ratio | Video > Keep Aspect Ratio |
| Rendering > Sync mode: Off (allow tearing), VSync | Video > VSync |
| Crop input: top, bottom, left, right | Video > Crop... |
| Output display | View > Preferred Display (exists) |
| Scaling types, HDR, preferred GPU, adaptive target, multiplier, flow scale, max frame latency, 1/n VSync | later pieces |
| Capture API, cursor options, multi-display mode | not applicable (the source is a capture card) |

## Crop
- Settings: `[video] crop_top`, `crop_bottom`, `crop_left`, `crop_right`, whole numbers 0 to 8192, default 0.
- The values are kept as entered. When applied to a picture of a given size they are clamped so that at least 16 x 16 pixels remain: each value at most (size - 16), and when two opposite values together leave less than 16, the second one (bottom, right) is reduced. A crop that asks for more than the picture has therefore never gives an empty picture, and the saved values survive a change of resolution.
- Where: at presentation. The presenter draws the sub-rectangle of the frame (and of the in-between frame) given by the clamped crop; the fit into the window (Keep Aspect Ratio) uses the cropped size. The frame generator sees the whole picture.
- View > Zoom 50/100/200 % size the window for the cropped picture.
- The dialog follows the existing dialogs: labels with mnemonics, accessible names, tab order in visual order, the first field focused, Enter accepts, Esc cancels, both themes. Field range 0 to 8192, step 2.

## VSync
- Setting: `[video] vsync`, true or false (yes and no are read too), default true.
- Off: `Present(0)` with `DXGI_PRESENT_ALLOW_TEARING` when the system supports tearing (the swap chain already has the flag). The wait on the frame-latency object before each present stays (it returns at once when the previous frame was taken), because skipping it unbalances the frame-latency object: every present that skips the wait leaves a signal behind and every later wait then returns at once. On, or frame generation active: as today.

## Not in this piece
Scaling filters, HDR, preferred GPU, adaptive frame generation, multipliers above 2, max frame latency, VSync divisors. The delay of frame generation (HANDOFF, next plans 0) is its own plan and needs the console on.

## Checks
- Unit: the crop arithmetic; the settings keys (round trip, defaults, bad values).
- Self-test: with a crop of the lower half of the test pattern, the presented picture has no white bar; with VSync off frames keep flowing and none is dropped.
- UI check: the menu bar order; Video's entries and unique access keys; Frame Generation and Keep Aspect Ratio work from the Video menu; the Crop dialog's controls, names, tab order, Reset; a crop set through the window changes the presented picture's size at Zoom 100 %; VSync toggles and is saved.
