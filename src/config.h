// ============================================================================
//  User settings - everything you are likely to want to change lives here.
// ============================================================================
#pragma once

// ---- Bambino Plus button output --------------------------------------------
// GPIO that "presses" the Bambino button (through an optocoupler / relay -
// never wire the ESP32 pin straight onto the Bambino's control board).
// Input with pull-down when released (keeps the optocoupler's LED off while
// idle and asleep); output HIGH when pressed.
// Check the GPIO connection against the schematic for your board revision.
#define BREW_PIN               4

// ---- Shot sequence ---------------------------------------------------------
#define START_HOLD_MS         10000   // hold the button this long to start the shot
#define STOP_PRESS_MS         250     // press length that stops the shot
#define ABORT_GAP_MS          300     // pause between release and stop-press if STOP is hit during the hold
#define MAX_SHOT_MS           90000   // safety: stop the shot no matter what after this long
#define STOP_OFFSET_G         0.0f    // extra fixed grams to stop early, on top of the learned lag. Usually 0
#define START_MAX_WEIGHT_G    5.0f    // refuse to start if the scale reads more than this (i.e. it was not tared)
#define SLEEP_IDLE_MS         300000  // sleep after 5 minutes without user activity

// ---- Early stop (flow x learned lag) ----------------------------------------
// Coffee keeps landing for a moment after the stop (BLE delay, button, valve,
// drips). The shot stops when weight + flow x lag reaches the target, and the
// lag is re-learned after every shot that reached its target (saved in flash).
// Hold the knob 3 s while idle to reset both learned lags (single and double).
#define PREDICTIVE_STOP       1       // 0 = stop when the weight reaches the target (still measures)
#define LAG_DEFAULT_S         0.5f    // starting guess, seconds
#define LAG_MAX_S             2.0f    // learned lag is kept within 0..this
#define LAG_LEARN_RATE        0.3f    // 0..1: how much each shot moves the estimate
// Singles and doubles each learn their own lag. A target below this is a
// single, anything else a double (the idle screen says which).
#define SINGLE_MAX_TARGET_G   25.0f

// ---- Screen ----------------------------------------------------------------
// Turns the picture (and touch with it) to suit how the display is mounted:
// 0, 90, 180 or 270 degrees. (270 suits a display mounted on the right side of the machine.)
#define SCREEN_ROTATION       270

// ---- Sleep -----------------------------------------------------------------
// 1 = deep sleep: lowest power; only touching the screen wakes it (the knob's
//     pins, GPIO41/42/45, cannot wake an ESP32-S3 from deep sleep). Waking
//     restarts the firmware, which takes about a second.
// 0 = light sleep: more power, but pressing the knob also wakes it.
#define USE_DEEP_SLEEP        1
// 1 = the OFF button also powers off the Bookoo scale over Bluetooth
//     (Themis Ultra firmware V4.0.0+; the scale ignores it while charging).
//     The 5-minute idle sleep never turns the scale off.
#define SCALE_OFF_WITH_DISPLAY 1
// Testing aid: also wake from deep sleep after this many seconds (0 = off).
// The serial log then says whether a touch or the timer woke it.
#define SLEEP_TEST_TIMER_S    0

// ---- Scale -----------------------------------------------------------------
// 0 = user tares the scale by hand (default). 1 = display sends "tare + start timer".
#define TARE_ON_START         0
// The Ultra ignores timer commands in plain Weight mode. 1 = switch the scale
// to Flow mode on connect (uses a command observed from the Bookoo app, not in
// Bookoo's public protocol doc). 0 = user selects Flow mode on the scale.
#define FORCE_FLOW_MODE       0
// Only connect to a scale whose Bluetooth name contains this text, e.g. "246641".
// "" = first Bookoo scale found.
#define SCALE_NAME_FILTER     ""
#define SCALE_STALE_MS        1500    // no weight packets for this long = scale lost

// ---- Target weight / knob --------------------------------------------------
#define TARGET_DEFAULT_G      36.0f
#define TARGET_MIN_G          5.0f
#define TARGET_MAX_G          120.0f
#define TARGET_STEP_G         0.5f    // per knob click
#define ENC_EDGES_PER_CLICK   2       // half-cycle encoder on CrowPanel: 2 edges per physical detent
#define ENC_REVERSE           0       // 1 = swap knob direction

// ---- Board pins (CrowPanel 1.46" rotary, from Elecrow's wiki) ---------------
#define PIN_LCD_SCLK   10
#define PIN_LCD_MOSI   11
#define PIN_LCD_CS      9
#define PIN_LCD_DC      3
#define PIN_LCD_RST    14
#define PIN_LCD_BL     46
#define PIN_TOUCH_SDA   6
#define PIN_TOUCH_SCL   7
// CST816T touch: INT = GPIO5, RST = GPIO13 per Elecrow's README pin table and
// Common_1_46.h. (These were swapped before, so touch could never wake deep sleep.)
#define PIN_TOUCH_INT   5
#define PIN_TOUCH_RST  13
#define PIN_ENC_A      45
#define PIN_ENC_B      42
#define PIN_ENC_SW     41   // knob press button (active-low)
#define PIN_PWR_LED    40   // board power indicator (active-low)
#define PIN_PWR_1       1   // factory firmware drives these two high at boot
#define PIN_PWR_2       2
