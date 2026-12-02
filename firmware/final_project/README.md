# Final project firmware

Open [FinalProject/FinalProject.ino](FinalProject/FinalProject.ino). This is the
integrated game; the existing standalone tests remain useful for calibration.
The book is the game controller. The wand reports squeeze/cast events over
ESP-NOW. Each board runs the same sketch with a different role selected in
[config.h](FinalProject/config.h), with one `setup()` and one cooperative `loop()`.
The book's main code is in [book.cpp](FinalProject/book.cpp); the wand's is in
[wand.cpp](FinalProject/wand.cpp). Each component has a `.cpp` implementation
and a `.h` header, using ordinary functions and short comments.

## Rules

| Hall sensor 1 detects | Hall sensor 2 detects | Page |
| --- | --- | --- |
| Yes | Yes | 1 |
| Yes | No | 2 |
| No | No | 3 |
| No | Yes | No valid page reading |

Hall detection uses each analog sensor's deviation from its no-magnet baseline,
hysteresis, and a stable-pair debounce. Either magnet pole can trigger detection.
An invalid combination never counts as a page. An invalid page lasting 1,000 ms
during a game ends it with a sensor message; brief transitions are tolerated.

Each round randomly chooses one of these three actions. Consecutive repeats are
allowed. The speaker announces the action.

| Action | Voice file | Correct response |
| --- | --- | --- |
| Charge It | `/mp3/0001.mp3` | A fresh squeeze of the wand FSR |
| Learn It | `/mp3/0002.mp3` | Change from the page at the prompt to **any different valid page**, in either direction |
| Cast It | `/mp3/0003.mp3` | A deliberate wand rotation/swing above the configured gyro threshold |

At startup, the book plays “Charge it to start!” (`/mp3/0004.mp3`) when ready and repeats it every 15 seconds. One second after a loss, the book plays “Game over” (`/mp3/0005.mp3`) once. The first restart reminder follows the supplied clip by 15 seconds, then repeats every 15 seconds. A start or restart squeeze immediately switches playback to the first command.

Learn accepts 1→2, 2→1, 2→3, 3→2, 1→3 and 3→1. Holding the same page does
not score. A cast currently uses one gesture regardless of page; page-specific
spells are not part of this basic version. A page change during Charge or Cast
is a wrong action.

Every correct action adds **one point**. The initial response window is
**5 seconds**, decreases by **100 ms per point**, and reaches **1 second**
at 40 points. At 10 points the next round allows 4 seconds, and at 30 it
allows 2 seconds. These are named settings in `config.h`. There is a 250 ms success
feedback interval before the next prompt. There is one life: a wrong action,
multiple simultaneous actions, or an expired deadline ends the game. There is
no automatic 99-point victory; scoring continues until the player loses.
During play the OLED shows just the score and current page in large type.
The page number stays blank until the first confirmed reading, then stays on
the last confirmed page until the sensors identify another one.
Game over shows the final score, the reason play ended, and the restart cue.

The response window begins **when the book queues the DFPlayer play command**;
speech playback is part of the window. UART/player startup and radio propagation
consume a small part of it. There is no wired audio BUSY signal, so the program
cannot measure the exact audible start/end. Wand inputs use the book's radio
receipt timestamp; page inputs use the stable local sample time. An input at or
after its deadline loses. Tune the minimum window after
listening to the supplied clips on the actual player.

## State machine and files

`IDLE → PROMPT → WAIT_ACTION → SUCCESS → PROMPT ...`

`WAIT_ACTION → GAME_OVER` on a wrong action or timeout. Hardware failures end an
active game with an explanatory message. Starting again from `GAME_OVER` resets
the score and response window. Serial/button start requests during an active
game are ignored; a fresh squeeze during play is a Charge It action.

Once the book shows a valid page and `Wand:OK Audio:OK`, release the wand's
squeeze sensor and squeeze to start. After game over, release and squeeze again
to restart at score zero with a five-second response window. The starting
squeeze does not score the first prompt: release before responding to Charge It.
A squeeze held through power-on, a round change, or game over cannot start or
score repeatedly. Movement alone cannot start the game. Serial `s` and the
optional start button still work. Audio volume is set to the maximum, **30/30**.

| Files | Responsibility |
| --- | --- |
| `FinalProject.ino`, `app.h` | Setup and one main loop |
| `book.cpp`, `wand.cpp` | Coordinate the components for the selected controller |
| `game.cpp/.h` | State machine, scoring, deadlines, random action selection |
| `hall.cpp/.h` | Hall input setup, readings, filtering and page decoding |
| `force.cpp/.h`, `imu.cpp/.h`, `button.cpp/.h` | Sensor hardware and input detection |
| `audio.cpp/.h`, `oled.cpp/.h` | DFPlayer voice prompts and OLED score/status display |
| `led.cpp/.h`, `haptic.cpp/.h` | LED and vibration hardware/feedback timing |
| `radio.h`, `radio.cpp` | ESP-NOW packet validation, queue, heartbeat and transport |
| `config.h` | Pins, role, timing and calibration |

Everything compiles as C++. Each component directly calls the Arduino libraries
it needs; there is no HAL or separate hardware bridge. The game state machine
does not depend on Arduino. Timing uses unsigned elapsed time, including across
`millis()` rollover. Setup has bounded hardware waits;
the gameplay path has no response-window delays. The main loop yields for 1 ms
and polls sensors every 10 ms. The OLED refreshes at up to 20 Hz, with immediate
refresh on state/score changes.

The wand requires a released FSR and a quiet gyro before arming a new round.
Holding a squeeze or continuing a swing cannot repeatedly score. Events are
latched and resent until the book changes state. The book checks session and
round IDs, so duplicate or old actions cannot score a later round. Link loss or
an unhealthy IMU prevents starting and ends an active game. Haptic feedback is
optional; a missing motor driver does not prevent play.

## Build and upload

Use Arduino-ESP32 **3.3.12** (the installed/tested version). Install these Arduino
libraries through Library Manager, including dependencies:

- Adafruit GFX Library and Adafruit SSD1306 for the default book OLED.
- Adafruit SH110X instead of SSD1306 if the controller is confirmed as SH1106.
- Adafruit DRV2605 Library and Adafruit BusIO for wand vibration.

The final firmware has a small checked LSM6DSOX register driver and a DFPlayer
UART driver; it does not require an additional IMU or DFPlayer library. The
earlier standalone tests have their own library requirements.

1. For the **book**, set `BOPIT_ROLE_WAND` to `0` in `config.h`, choose
   **ESP32S3 Dev Module**, and use the CP210x USB-to-UART connector.
2. For the **wand**, set it to `1`, choose **XIAO_ESP32S3**, and enable
   **USB CDC On Boot**. Use the XIAO's USB-C connector.
3. Keep `RADIO_GAME_ID` and `RADIO_CHANNEL` identical on both builds. Restore the
   role to `0` afterward if you want the repository's default book build.
4. Copy the existing [supplied audio folder](../book/MP3_Player/sd_card/mp3) to
   the SD card root. Use the existing [audio wiring/setup](../book/MP3_Player/README.md).
5. Power both boards. Book setup takes several seconds while the DFPlayer reads
   its card. When OLED says `Wand:OK Audio:OK` and shows a valid page, release
   then squeeze the wand to start. After game over, release and squeeze again
   with a valid page selected to restart. You can also send `s` through the
   book Serial Monitor at **115200 baud**. Upload this version to both boards
   to enable squeeze-to-start.
6. Send `d` to print raw Hall readings on the book or FSR readings on the wand.

CLI builds can select the role without editing files. From the repository root:

```powershell
arduino-cli compile --fqbn esp32:esp32:esp32s3 --build-property 'compiler.cpp.extra_flags=-DBOPIT_ROLE_WAND=0' --build-path tmp/final-book-build firmware/final_project/FinalProject
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3 --build-property 'compiler.cpp.extra_flags=-DBOPIT_ROLE_WAND=1' --build-path tmp/final-wand-build firmware/final_project/FinalProject
```

Use `--build-property 'compiler.cpp.extra_flags=-DBOPIT_USE_SH1106=1'` for an
SH1106 book build. On this Windows machine, `arduino-cli.exe` is bundled under
`%LOCALAPPDATA%/Programs/Arduino IDE/resources/app/lib/backend/resources/`.
If running through an isolated shell, set `ARDUINO_DIRECTORIES_DATA` to the
installed Arduino15 directory and `ARDUINO_DIRECTORIES_USER` to the Arduino
sketchbook containing the libraries.

## Values to confirm before hardware play

- **Hall calibration:** use the Hall test or `d` with no magnet and with the
  actual magnets on every page. Set each `HALL*_BASELINE_ADC` and the detect/
  release deltas. The provisional baselines are **3005 / 3230**, from the latest
  single supplied reading, assumed to have no magnets nearby. Recheck both with
  magnets away and the final sensor supply voltage.
  Detection now needs a change of **150 ADC counts** in either direction;
  it releases within **75 counts** of the baseline. These more sensitive thresholds
  are starting settings, not yet validated on every physical page. Keep a page
  steady for 60 ms; unclear page transitions have a 1,000 ms grace period, while
  the normal action deadline still applies. Recheck baselines if wiring/power
  changes. Inputs must stay within 3.3 V.
- **Squeeze calibration:** measure released/light-grip/intentional-squeeze ADC
  levels and tune `FORCE_PRESS_ADC` and `FORCE_RELEASE_ADC`.
- **Casting gesture:** currently angular speed over 4 rad/s after 120 ms below
  1 rad/s. Confirm that normal page turns/squeezes do not trigger it. Use the
  IMU standalone test to choose thresholds; no orientation/axis is assumed.
- **OLED controller:** default SSD1306; set `BOPIT_USE_SH1106=1` only if needed.
  SPI initialization cannot confirm a physical display, so visually check it.
- **Start control:** a fresh wand squeeze starts/restarts the game while idle or
  after game over. Serial `s` is also available. An optional active-low button
  wired to GND can use `BOOK_START_PIN`; it remains `-1` until that pin is known.
- The wand drives one GRB NeoPixel on D1 (GPIO2) by default. It glows dim white
  while idle or disconnected and blue during a prompt. Each point plays a
  green–gold–green sparkle during the 250 ms success interval. On game over it
  flashes red, alternating 250 ms on and 250 ms off until restart or disconnect.
  The optional book NeoPixel on GPIO4 can be enabled with `BOPIT_LED_ENABLED=1`.
- **Speed:** the supplied prompt files run 1.38 to 1.49 seconds. Playtest
  Learn It at the 1-second minimum to check whether a player can hear the cue and turn
  a page in time for the Hall sensors to register it.

ESP-NOW uses a local unencrypted broadcast prototype link and locks the first
matching opposite-role MAC until reset. No router or hardcoded MAC is required.
Choose a different `RADIO_GAME_ID` for another nearby game; power/reset both
boards when replacing a paired board. This ID filters games, not authentication.
The protocol follows [Espressif's ESP-NOW API](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/network/esp_now.html).

DFPlayer setup requires an actual SD file-count response with at least three
tracks. It checks continued communication while playing; errors/card removal
latch the audio as unavailable until reset. An adequate file count does not
prove filenames or audible sound: run the existing MP3 test to verify the five
numbered files and speaker volume. There is no firmware simulation masquerading
as hardware input.

## Verification

Run the C++ regression suite with `g++` installed:

```powershell
powershell -ExecutionPolicy Bypass -File firmware/final_project/tests/run-tests.ps1
```

This checks page mapping/transitions, score increments, response-time floor,
one-life failure/restart, input rearming, and timer rollover without a board.
The suite checks game/sensor logic and book/wand coordination, including enough
rounds to reach the configured speed floor. Small test stubs supply Arduino inputs and component responses;
the production firmware uses the real components directly. Both the default
SSD1306 book build and the XIAO wand build compile with Arduino-ESP32 3.3.12.
Board compilation checks the Arduino/library interfaces. Audio, screen output and motor operation
still require a bench test, along with sensor calibration and radio range.

## Later: recognizing different wand patterns

ML is deferred. The current cast detector uses a gyro threshold. A proposed
first model is a small decision tree trained on labeled IMU recordings, with
its learned rules exported to a separate C++ module. We will need chosen patterns,
examples of ordinary handling, and held-out tests before enabling it. The model's
input window and processing must fit within the game deadline. No trained model
or page-specific casting is included in this version.

References for later: [decision tree basics](https://scikit-learn.org/stable/modules/tree.html)
and [a complete embedded motion-recognition example](https://docs.edgeimpulse.com/tutorials/end-to-end/motion-recognition).
