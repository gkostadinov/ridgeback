# app_rb_pad

A Bluetooth LE game controller. NimBLE runs as a central (its memory in PSRAM,
bonds kept in NVS by NimBLE's own internal-stack task); a task (`rb_pad`,
priority 3, core 0) looks for HID gamepads and joysticks every ~12 s while
none is connected (a 5 s scan: the HID service, a gamepad or joystick
appearance, or a name that says so) and opens the nearest through ESP-IDF's
HID host, which pairs it ("just works") and delivers its reports.

The reports are decoded with the controller's own report map: a small HID
descriptor parser finds the fields for the sticks (X/Y, and Z/Rz or Rx/Ry),
the triggers (Accelerator/Brake, or Rx/Ry beside a Z/Rz stick), the hat and
the buttons, so most standard controllers work without a table of models.

- **Contract:** `rb_pad_start()` once after `nvs_flash_init()`;
  `rb_pad_read()` from any task (a copy). `rb_pad_keep_bonds(false)` holds
  the bonds (the app's test mode, when nothing is written): NimBLE's store
  then neither writes nor removes one (the log says so once), so a controller
  paired meanwhile works while it stays connected and pairs again after;
  `true` as at start.
- **The game's use (app_rb_play):** the left stick steers; the triggers drive
  and brake (or the left stick's up and down); the right stick turns the view;
  the first four face buttons are the game's four buttons; Start pauses;
  Select opens the map; in a menu the d-pad picks a row, the first button takes
  it, the second closes it.
- **Status:** built, not yet tried with a controller.
- **Dependencies:** bt (NimBLE, with the HID service ESP-IDF's HID host needs),
  esp_hid.
