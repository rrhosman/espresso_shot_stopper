// Brew-by-weight controller
//   CrowPanel 1.46" rotary display (ESP32-S3)  +  Bookoo Themis Ultra  +  Bambino Plus
//
// Knob = target weight. Screen buttons start, power down, and tare the scale.
// Settings are in config.h.

#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <Wire.h>
#include <atomic>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_bt.h>
#include <esp_sleep.h>
#include <lvgl.h>

#include "bookoo.h"
#include "config.h"
#include "flow.h"
#include "idle_timer.h"
#include "learner.h"
#include "lag_profiles.h"
#include "shot.h"

// ============================================================================
//  Display (JD9855 panel used on CrowPanel 1.46" - Elecrow's custom init list)
// ============================================================================
struct Panel_JD9855 : public lgfx::Panel_LCD {
    Panel_JD9855() {
        _cfg.panel_width   = _cfg.memory_width  = 360;
        _cfg.panel_height  = _cfg.memory_height = 390;
        _cfg.dummy_read_pixel = 8;
    }

protected:
    const uint8_t* getInitCommands(uint8_t listno) const override {
        static constexpr uint8_t list0[] = {
            0xDE, 1, 0x00,
            0xDF, 2, 0x98, 0x55,
            0xB2, 1, 0x1F,
            0xB7, 4, 0x00, 0x1D, 0x00, 0x45,
            0xBB, 6, 0x1B, 0x64, 0xC4, 0x1E, 0x3E, 0xF5,
            0xBC, 4, 0x03, 0x20, 0xF3, 0xC0,
            0xC0, 2, 0x22, 0xA1,
            0xC3, 11, 0x00, 0x02, 0x2A, 0x0B, 0x08, 0x48, 0x08, 0x04, 0x62, 0x30, 0x30,
            0xC4, 11, 0x40, 0x00, 0xAD, 0x68, 0x43, 0x07, 0x04, 0x16, 0x43, 0x07, 0x04,
            0xC8, 32,
                0x3F, 0x36, 0x30, 0x2D, 0x2F, 0x31, 0x2B, 0x2A,
                0x27, 0x25, 0x1F, 0x14, 0x10, 0x09, 0x04, 0x00,
                0x3F, 0x36, 0x30, 0x2D, 0x2F, 0x31, 0x2B, 0x2A,
                0x27, 0x25, 0x1F, 0x14, 0x10, 0x09, 0x04, 0x00,
            0xD3, 2, 0x28, 0x13,
            0xD9, 6, 0x00, 0x00, 0xFF, 0x00, 0xF0, 0x00,
            0xDE, 1, 0x01,
            0xB7, 8, 0x13, 0xE7, 0x64, 0x39, 0x06, 0x36, 0x19, 0x1C,
            0xBE, 1, 0x00,
            0xC1, 3, 0x00, 0x4A, 0x80,
            0xC2, 4, 0x00, 0x16, 0xDA, 0xE7,
            0xC7, 8, 0x00, 0x00, 0x00, 0x38, 0x08, 0x08, 0x00, 0x01,
            0xC8, 6, 0x00, 0x00, 0x00, 0x00, 0x15, 0x3B,
            0xC9, 5, 0x00, 0x16, 0x06, 0x04, 0x0A,
            0xCA, 5, 0x08, 0x35, 0x16, 0x1F, 0x1F,
            0xCB, 5, 0x01, 0x16, 0x07, 0x05, 0x0B,
            0xCC, 5, 0x09, 0x35, 0x16, 0x1F, 0x1F,
            0xCD, 5, 0x01, 0x16, 0x09, 0x0B, 0x05,
            0xCE, 5, 0x07, 0x15, 0x1F, 0x16, 0x1F,
            0xCF, 5, 0x00, 0x16, 0x08, 0x0A, 0x04,
            0xD0, 5, 0x06, 0x15, 0x1F, 0x16, 0x1F,
            0xD1, 2, 0x02, 0x30,
            0xD2, 5, 0x02, 0x03, 0x52, 0xDF, 0xDD,
            0xD3, 3, 0x3B, 0x04, 0x48,
            0xD5, 7, 0x10, 0x10, 0x07, 0x07, 0x0F, 0x94, 0x26,
            0xD6, 3, 0x00, 0x00, 0x40,
            0xD7, 3, 0x00, 0x00, 0x20,
            0xDE, 1, 0x02,
            0xB6, 1, 0x1C,
            0xDE, 1, 0x00,
            0x4D, 1, 0x00,
            0x4E, 1, 0x00,
            0x4F, 1, 0x00,
            0x4C, 1 + CMD_INIT_DELAY, 0x01, 10,
            0x4C, 1, 0x00,
            0x35, 0,
            0x3A, 1, 0x05,
            0x2A, 4, 0x00, 0x00, 0x01, 0x67,
            0x2B, 4, 0x00, 0x00, 0x01, 0x67,
            CMD_SLPOUT, CMD_INIT_DELAY, 120,
            CMD_DISPON, 0,
            0xFF, 0xFF,
        };
        return (listno == 0) ? list0 : nullptr;
    }

    void setColorDepth_impl(lgfx::color_depth_t depth) override {
        _write_depth = ((int)depth & lgfx::color_depth_t::bit_mask) > 16
                           ? lgfx::rgb888_3Byte
                           : lgfx::rgb565_2Byte;
        _read_depth = _write_depth;
    }
};

class LGFX : public lgfx::LGFX_Device {
    Panel_JD9855  _panel;
    lgfx::Bus_SPI _bus;

public:
    LGFX() {
        {
            auto cfg        = _bus.config();
            cfg.spi_host    = SPI2_HOST;
            cfg.spi_mode    = 0;
            cfg.freq_write  = 80000000;
            cfg.freq_read   = 20000000;
            cfg.spi_3wire   = true;
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk    = PIN_LCD_SCLK;
            cfg.pin_mosi    = PIN_LCD_MOSI;
            cfg.pin_miso    = -1;
            cfg.pin_dc      = PIN_LCD_DC;
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }
        {
            auto cfg         = _panel.config();
            cfg.pin_cs       = PIN_LCD_CS;
            cfg.pin_rst      = PIN_LCD_RST;
            cfg.pin_busy     = -1;
            cfg.memory_width = cfg.panel_width  = 360;
            cfg.memory_height = cfg.panel_height = 360;
            cfg.offset_x = cfg.offset_y = 0;
            cfg.offset_rotation  = 0;
            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits  = 1;
            cfg.readable   = false;
            cfg.invert     = false;
            cfg.rgb_order  = true;
            cfg.dlen_16bit = false;
            cfg.bus_shared = false;
            _panel.config(cfg);
        }
        setPanel(&_panel);
    }
};

static LGFX gfx;

// ============================================================================
//  Shared state (written by the BLE task, read by loop())
// ============================================================================
static volatile bool     gConnected   = false;
static volatile float    gWeight      = 0;
static volatile uint32_t gScaleTimer  = 0;
static volatile uint8_t  gBattery     = 0;
static volatile uint32_t gLastFrameMs = 0;

static QueueHandle_t gCmdQueue;   // bookoo::Frame, loop() -> BLE task
static std::atomic<bool> gSleepRequested(false);
static std::atomic<bool> gBleStopped(false);
static IdleTimer gIdleTimer;
static bool gIgnoreWakeTouch = false;
static bool gIgnoreWakeKnobUntilRelease = false;
static uint32_t gWakeGuardStart = 0;

static const gpio_num_t kSleepHeldPins[] = {
    (gpio_num_t)BREW_PIN, (gpio_num_t)PIN_PWR_1, (gpio_num_t)PIN_PWR_2,
    (gpio_num_t)PIN_TOUCH_RST, (gpio_num_t)PIN_LCD_BL
};

// HWCDC::flush() (USB serial) loops until the PC has read every byte, with no
// timeout: with no serial monitor reading, it froze the device for good. This
// was the "stuck asleep" bug. Give the bytes a moment to go out instead.
static void serialDrain() { delay(50); }

static void queueScaleCmd(uint8_t cmd, uint8_t v1 = 0, uint8_t v2 = 0) {
    bookoo::Frame f = bookoo::makeCmd(cmd, v1, v2);
    xQueueSend(gCmdQueue, &f, 0);
}

// ============================================================================
//  Bluetooth (own task, so connecting never freezes the screen)
// ============================================================================
static NimBLEAddress gScaleAddr;
static volatile bool gScaleFound = false;

static void onScaleData(NimBLERemoteCharacteristic*, uint8_t* data, size_t len, bool) {
    bookoo::Reading r;
    if (!bookoo::parseWeight(data, len, r)) return;
    gWeight      = r.grams;
    gScaleTimer  = r.timerMs;
    gBattery     = r.battery;
    gLastFrameMs = millis();
}

class ScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
    void onResult(NimBLEAdvertisedDevice* dev) override {
        if (!dev->haveName()) return;
        String name = dev->getName().c_str();
        String upper = name;
        upper.toUpperCase();
        // "OOKOO" rather than "BOOKOO": one firmware drops the leading B.
        if (upper.indexOf("OOKOO_SC") < 0) return;
        if (strlen(SCALE_NAME_FILTER) && name.indexOf(SCALE_NAME_FILTER) < 0) return;
        Serial.printf("Found scale: %s\r\n", name.c_str());
        gScaleAddr  = dev->getAddress();
        gScaleFound = true;
        NimBLEDevice::getScan()->stop();
    }
};

class ClientCallbacks : public NimBLEClientCallbacks {
    void onDisconnect(NimBLEClient*) override {
        gConnected = false;
        Serial.println("Scale disconnected");
    }
};

static void bleTask(void*) {
    static ScanCallbacks   scanCb;
    static ClientCallbacks clientCb;

    NimBLEDevice::init("brew-knob");
    NimBLEScan* scan = NimBLEDevice::getScan();
    scan->setAdvertisedDeviceCallbacks(&scanCb, false);
    scan->setActiveScan(true);
    scan->setInterval(100);
    scan->setWindow(80);

    NimBLEClient* client = NimBLEDevice::createClient();
    client->setClientCallbacks(&clientCb, false);
    client->setConnectTimeout(5);

    NimBLERemoteCharacteristic* cmdChr = nullptr;

    for (;;) {
        if (gSleepRequested.load()) {
            Serial.println("BLE task stopping for sleep");
            // Deinit right after a scan crashed (InstrFetchProhibited): the
            // scan-complete event was still being handled. Stop, then let it settle.
            scan->stop();
            while (scan->isScanning()) vTaskDelay(pdMS_TO_TICKS(10));
            scan->clearResults();
            vTaskDelay(pdMS_TO_TICKS(200));
            NimBLEDevice::deinit(true);
            gBleStopped.store(true);
            vTaskDelete(nullptr);
            return;
        }
        if (!client->isConnected()) {
            gConnected = false;
            cmdChr     = nullptr;

            if (!gScaleFound) {
                scan->start(1, false);   // Short scan slices let sleep requests stop BLE promptly.
                scan->clearResults();
                continue;
            }
            gScaleFound = false;         // rescan next time if this attempt fails
            if (!client->connect(gScaleAddr)) continue;

            NimBLERemoteService* svc = client->getService(NimBLEUUID(bookoo::UUID_SERVICE));
            NimBLERemoteCharacteristic* dataChr =
                svc ? svc->getCharacteristic(NimBLEUUID(bookoo::UUID_DATA)) : nullptr;
            cmdChr = svc ? svc->getCharacteristic(NimBLEUUID(bookoo::UUID_COMMAND)) : nullptr;

            if (!dataChr || !cmdChr || !dataChr->subscribe(true, onScaleData)) {
                Serial.println("Scale is missing the expected service - disconnecting");
                client->disconnect();
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
            xQueueReset(gCmdQueue);
            gLastFrameMs = millis();
            gConnected   = true;
            Serial.println("Scale connected");
#if FORCE_FLOW_MODE
            queueScaleCmd(bookoo::CMD_SET_MODE, 1, 1);
#endif
        }

        bookoo::Frame f;
        if (xQueueReceive(gCmdQueue, &f, pdMS_TO_TICKS(100)) == pdTRUE && cmdChr && gConnected) {
            bool ok = cmdChr->writeValue(f.b, sizeof(f.b), cmdChr->canWrite());
            Serial.printf("Scale cmd %02X %s\r\n", f.b[2], ok ? "ok" : "FAILED");
        }
    }
}

// ============================================================================
//  Bambino button + shot sequencer
// ============================================================================
static void setBrewButton(bool pressed) {
    if (pressed) {
        digitalWrite(BREW_PIN, HIGH);
        pinMode(BREW_PIN, OUTPUT);
    } else {
        pinMode(BREW_PIN, INPUT_PULLDOWN);
    }
    Serial.printf("[%lu] Bambino button output %s\r\n",
                  millis(), pressed ? "DOWN" : "up");
}

static void shotScaleCmd(ShotController::ScaleCmd c) {
    switch (c) {
    case ShotController::SC_RESET_TIMER:    queueScaleCmd(bookoo::CMD_TIMER_RESET);    break;
    case ShotController::SC_START_TIMER:    queueScaleCmd(bookoo::CMD_TIMER_START);    break;
    case ShotController::SC_TARE_AND_START: queueScaleCmd(bookoo::CMD_TARE_AND_START); break;
    case ShotController::SC_STOP_TIMER:     queueScaleCmd(bookoo::CMD_TIMER_STOP);     break;
    }
}

static const ShotConfig kShotCfg = {
    START_HOLD_MS, STOP_PRESS_MS, ABORT_GAP_MS, MAX_SHOT_MS, STOP_OFFSET_G, (bool)TARE_ON_START,
};
static ShotController shot(kShotCfg, setBrewButton, shotScaleCmd);

static bool scaleOk() {
    // Signed difference: the BLE task may stamp a frame after we read millis().
    return gConnected && (int32_t)(millis() - gLastFrameMs) < SCALE_STALE_MS;
}

// ============================================================================
//  Target weight (knob) - stored in tenths of a gram
// ============================================================================
static Preferences prefs;
static int32_t  targetDg      = (int32_t)(TARGET_DEFAULT_G * 10);
static bool     targetDirty   = false;
static uint32_t targetEditMs  = 0;
static inline float targetG() { return targetDg / 10.0f; }

static volatile int32_t encCount = 0;
static volatile uint8_t encPrev  = 0;
static const DRAM_ATTR int8_t kQuad[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

static void IRAM_ATTR encoderISR() {
    uint8_t s = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
    encCount += kQuad[(encPrev << 2) | s];
    encPrev = s;
}

static void handleKnob() {
    static int32_t  consumed    = 0;
    static uint32_t lastClickMs = 0;

    int32_t clicks = (encCount - consumed) / ENC_EDGES_PER_CLICK;
    if (!clicks) return;
    consumed += clicks * ENC_EDGES_PER_CLICK;
    if (shot.active()) return;   // target is locked while a shot is running
#if ENC_REVERSE
    clicks = -clicks;
#endif
    uint32_t now = millis();
    uint32_t dt  = now - lastClickMs;
    lastClickMs  = now;

    // Velocity acceleration: slow = 0.5g/click, medium = 1.0g/click, fast spin = 2.0g/click
    int32_t stepDg = (int32_t)(TARGET_STEP_G * 10);
    if (dt < 45) {
        stepDg *= 4;   // 2.0 g per detent when spinning quickly
    } else if (dt < 100) {
        stepDg *= 2;   // 1.0 g per detent at medium speed
    }

    targetDg = constrain(targetDg + clicks * stepDg,
                         (int32_t)(TARGET_MIN_G * 10), (int32_t)(TARGET_MAX_G * 10));
    targetDirty  = true;
    targetEditMs = now;
    Serial.printf("Target weight set to %ld.%ld g\r\n",
                  (long)(targetDg / 10), (long)(targetDg % 10));
}

static void saveTargetIfIdle() {
    if (targetDirty && millis() - targetEditMs > 3000) {
        prefs.putInt("target", targetDg);
        targetDirty = false;
    }
}

// ============================================================================
//  Early stop: flow estimate + learned stop lag (see flow.h / learner.h)
// ============================================================================
static FlowEstimator gFlow;
static const LearnerConfig kLearnCfg = {
    0.0f, LAG_MAX_S,   // lag range, seconds
    LAG_LEARN_RATE,
    0.5f,              // min flow at the stop to learn from (g/s)
    0.15f,             // settle band (g)
    2000,              // settled after 2 s without change
    8000,              // give up waiting after 8 s
    3.0f,              // weight this far below the stop weight = cup lifted
};
static OvershootLearner learner(kLearnCfg, LAG_DEFAULT_S);
static LagProfiles gLags(LAG_DEFAULT_S, SINGLE_MAX_TARGET_G);
static LagProfiles::Size gShotSize = LagProfiles::DOUBLE;   // size of the current/last shot

static const char* lagKey(LagProfiles::Size s)  { return s == LagProfiles::SINGLE ? "lag1" : "lag2"; }
static const char* sizeName(LagProfiles::Size s) { return s == LagProfiles::SINGLE ? "single" : "double"; }

// Pick the lag for a shot of this size and hand it to the learner and the shot.
static void useLagFor(LagProfiles::Size s) {
    gShotSize = s;
    learner.setLag(gLags.lagFor(s));
    shot.setLagSeconds(PREDICTIVE_STOP ? learner.lag() : 0.0f);
}

static void loadLags() {
    // Firmware before single/double profiles kept one value under "lag".
    if (prefs.isKey("lag") && !prefs.isKey("lag1") && !prefs.isKey("lag2")) {
        prefs.putFloat("lag2", prefs.getFloat("lag", LAG_DEFAULT_S));
        prefs.remove("lag");
    }
    for (LagProfiles::Size s : {LagProfiles::SINGLE, LagProfiles::DOUBLE}) {
        if (prefs.isKey(lagKey(s))) {
            learner.setLag(prefs.getFloat(lagKey(s), LAG_DEFAULT_S));   // clamps
            gLags.set(s, learner.lag());
        }
    }
}

static void resetLags() {
    gLags.forgetAll();
    prefs.remove("lag1");
    prefs.remove("lag2");
}

// Feed each new weight frame from the scale into the flow estimator.
static void trackFlow() {
    static uint32_t lastFrame = 0;
    uint32_t frame = gLastFrameMs;
    if (frame != lastFrame) {
        lastFrame = frame;
        gFlow.add(frame, gWeight);
    }
}

// After a shot that reached its target, wait for the cup to settle and learn
// how much landed after the stop.
static void updateLearning(uint32_t now) {
    static bool wasActive = false;
    bool active = shot.active();
    if (active && !wasActive) learner.cancel();
    if (!active && wasActive && shot.lastReason() == ShotController::TARGET_REACHED) {
        learner.begin(now, shot.stopWeight(), shot.stopFlow(), shot.targetAtStop());
    }
    wasActive = active;

    if (learner.status() != OvershootLearner::SETTLING) return;
    if (!scaleOk()) { learner.cancel(); return; }
    if (!learner.update(now, gWeight)) return;

    if (!learner.hasFinal()) {
        Serial.println("Shot result: cup lifted before it settled - not learned");
        return;
    }
    Serial.printf("Shot result (%s): target %.1f g, stop decided at %.1f g @ %.2f g/s, "
                  "final %.1f g (%+.1f g)\r\n",
                  sizeName(gShotSize), shot.targetAtStop(), learner.stopWeight(),
                  learner.stopFlow(), learner.finalWeight(), learner.error());
    if (learner.outcome() == OvershootLearner::LEARNED) {
        gLags.set(gShotSize, learner.lag());
        prefs.putFloat(lagKey(gShotSize), learner.lag());
        Serial.printf("  this shot's lag %.2f s -> learned %s lag %.2f s\r\n",
                      learner.shotLag(), sizeName(gShotSize), learner.lag());
    } else {
        Serial.println("  flow too low or result inconsistent - not learned");
    }
}

static void showMessage(const char* m);

static void startShot(uint32_t now) {
    if (shot.active()) return;
    float w = gWeight;
    if (!scaleOk()) {
        showMessage("No scale connected");
        Serial.println("START refused: scale is not connected");
    } else if (!TARE_ON_START && fabsf(w) > START_MAX_WEIGHT_G) {
        // Too heavy = not tared. Too negative = tared with the cup on, then the
        // cup was lifted off; the target would never be reached.
        showMessage(w > 0 ? "Tare the scale first" : "Cup missing? Re-tare");
        Serial.printf("START refused: weight %.1f g is outside +/-%.1f g\r\n",
                      w, (float)START_MAX_WEIGHT_G);
    } else {
        LagProfiles::Size size = gLags.sizeFor(targetG());
        useLagFor(size);
        Serial.printf("START: %s shot, stop lag %.2f s%s\r\n", sizeName(size), learner.lag(),
                      gLags.learned(size) ? "" : " (not learned yet for this size)");
        shot.start(now);
    }
}

static void handleKnobSwitch() {
    static bool     lastPressed = false;
    static uint32_t pressStart  = 0;
    static bool     longHandled = false;

    bool pressed = (digitalRead(PIN_ENC_SW) == LOW);
    uint32_t now = millis();
    if (gIgnoreWakeKnobUntilRelease) {
        if (!pressed) gIgnoreWakeKnobUntilRelease = false;
        lastPressed = pressed;
        return;
    }
    if (pressed) gIdleTimer.activity(now);
    if (pressed != lastPressed) {
        Serial.println(pressed ? "Knob switch DOWN" : "Knob switch UP");
    }

    if (pressed && !lastPressed) {
        pressStart  = now;
        longHandled = false;
    } else if (pressed && !longHandled && !shot.active() && (now - pressStart >= 3000)) {
        // Hold 3 s while idle: forget the learned stop lags (single and double).
        longHandled = true;
        resetLags();
        showMessage("Stop lag reset");
        Serial.printf("Learned stop lags reset to %.2f s\r\n", (float)LAG_DEFAULT_S);
    } else if (!pressed && lastPressed && !longHandled && (now - pressStart >= 30)) {
        // Short click on knob switch triggers START / STOP.
        if (shot.active()) {
            shot.stop(now);
        } else {
            startShot(now);
        }
    }
    lastPressed = pressed;
}

// ============================================================================
//  LVGL glue: display flush + CST816 touch
// ============================================================================
static lv_disp_draw_buf_t drawBuf;
static lv_color_t         drawPixels[360 * 40];

static void flushCb(lv_disp_drv_t* drv, const lv_area_t* a, lv_color_t* px) {
    uint32_t w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
    gfx.startWrite();
    gfx.setAddrWindow(a->x1, a->y1, w, h);
    gfx.writePixels((lgfx::rgb565_t*)&px->full, w * h);
    gfx.endWrite();
    lv_disp_flush_ready(drv);
}

static bool readTouchPacket(uint8_t* b) {
    Wire.beginTransmission(0x15);
    Wire.write(0x02);
    bool ok = Wire.endTransmission(false) == 0 && Wire.requestFrom(0x15, 5) == 5;
    if (ok) for (int i = 0; i < 5; i++) b[i] = Wire.read();
    return ok;
}

static void touchCb(lv_indev_drv_t*, lv_indev_data_t* data) {
    // CST816: reg 0x02 = finger count, 0x03..0x06 = X hi/lo, Y hi/lo.
    // The chip sleeps (and NACKs) when nothing touches it - that just means "released".
    static bool wasTouched = false;
    uint8_t b[5] = {0};
    bool ok = readTouchPacket(b);

    bool touched = ok && b[0] > 0;
    if (touched && !wasTouched) {
        uint16_t x = ((b[1] & 0x0F) << 8) | b[2];
        uint16_t y = ((b[3] & 0x0F) << 8) | b[4];
        Serial.printf("Touch DOWN x=%u y=%u\r\n", x, y);
    } else if (!touched && wasTouched) {
        Serial.println("Touch UP");
    }
    wasTouched = touched;
    if (touched) gIdleTimer.activity(millis());
    if (gIgnoreWakeTouch) {
        if (!touched && millis() - gWakeGuardStart >= 500) gIgnoreWakeTouch = false;
        data->state = LV_INDEV_STATE_REL;
    } else if (touched) {
        data->state   = LV_INDEV_STATE_PR;
        data->point.x = ((b[1] & 0x0F) << 8) | b[2];
        data->point.y = ((b[3] & 0x0F) << 8) | b[4];
    } else {
        data->state = LV_INDEV_STATE_REL;
    }
}

// ============================================================================
//  Screen
// ============================================================================
static lv_obj_t *uiProgressArc, *uiOffSector, *uiTareSector, *uiStartSector;
static lv_obj_t *uiStatus, *uiWeight, *uiTimer;
static lv_obj_t *uiOffLabel, *uiTareLabel, *uiStartLabel;
static char     uiMsg[32]  = "";
static uint32_t uiMsgUntil = 0;
static bool     uiSleepRequested = false;

static void enterLowPowerSleep();

enum UiControlZone { UI_ZONE_OFF, UI_ZONE_TARE, UI_ZONE_START };
static const int kScreenWidth = 360;
static const int kButtonHeight = 120;
static const int kTopButtonWidth = 175;
static const int kTopButtonGap = 10;
static const int kBottomButtonY = 240;

static void showMessage(const char* m) {
    strlcpy(uiMsg, m, sizeof(uiMsg));
    uiMsgUntil = millis() + 3000;
}

static void onStartButton(lv_event_t*) {
    Serial.printf("Screen button %s pressed\r\n", shot.active() ? "STOP" : "START");
    uint32_t now = millis();
    if (shot.active()) shot.stop(now);
    else startShot(now);
}

static void onOffButton(lv_event_t*) {
    Serial.printf("Screen button OFF pressed (scale=%s)\r\n",
                  scaleOk() ? "connected" : "disconnected");
    if (shot.active()) {
        Serial.println("OFF ignored while a shot is active");
        return;
    }
    uiSleepRequested = true;
    Serial.println("OFF requested low-power sleep");
}

static void onTareButton(lv_event_t*) {
    Serial.printf("Screen button TARE pressed (scale=%s)\r\n",
                  scaleOk() ? "connected" : "disconnected");
    if (shot.active()) {
        showMessage("Stop shot before tare");
    } else if (!scaleOk()) {
        showMessage("No scale connected");
    } else {
        queueScaleCmd(bookoo::CMD_TARE);
        showMessage("Taring scale...");
    }
}

static lv_obj_t* makeLabel(const lv_font_t* font, lv_color_t color,
                           int width, int x, int y) {
    lv_obj_t* l = lv_label_create(lv_scr_act());
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(l, LV_ALIGN_CENTER, x, y);
    return l;
}

static void setButtonPalette(lv_obj_t* btn, uint32_t top, uint32_t bottom, uint32_t edge) {
    lv_obj_set_style_bg_color(btn, lv_color_hex(top), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_color(btn, lv_color_hex(bottom), LV_PART_MAIN);
    lv_obj_set_style_bg_grad_dir(btn, LV_GRAD_DIR_VER, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(edge), LV_PART_MAIN);
}

static lv_obj_t* makeButton(UiControlZone zone, lv_event_cb_t callback) {
    lv_obj_t* btn = lv_obj_create(lv_scr_act());
    lv_obj_remove_style_all(btn);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    if (zone == UI_ZONE_OFF) {
        lv_obj_set_pos(btn, 0, 0);
        lv_obj_set_size(btn, kTopButtonWidth, kButtonHeight);
    } else if (zone == UI_ZONE_TARE) {
        lv_obj_set_pos(btn, kTopButtonWidth + kTopButtonGap, 0);
        lv_obj_set_size(btn, kTopButtonWidth, kButtonHeight);
    } else {
        lv_obj_set_pos(btn, 0, kBottomButtonY);
        lv_obj_set_size(btn, kScreenWidth, kButtonHeight);
    }
    lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_80, LV_STATE_PRESSED);
    lv_obj_set_style_radius(btn, 0, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_border_opa(btn, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(btn, callback, LV_EVENT_CLICKED, NULL);
    return btn;
}

static void buildUi() {
    lv_obj_t* scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x111619), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    uiOffSector   = makeButton(UI_ZONE_OFF, onOffButton);
    uiTareSector  = makeButton(UI_ZONE_TARE, onTareButton);
    uiStartSector = makeButton(UI_ZONE_START, onStartButton);

    uiProgressArc = lv_arc_create(scr);
    lv_obj_set_size(uiProgressArc, 352, 352);
    lv_obj_center(uiProgressArc);
    lv_arc_set_rotation(uiProgressArc, 270);
    lv_arc_set_bg_angles(uiProgressArc, 0, 360);
    lv_arc_set_range(uiProgressArc, 0, 1000);
    lv_arc_set_value(uiProgressArc, 0);
    lv_obj_remove_style(uiProgressArc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(uiProgressArc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(uiProgressArc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(uiProgressArc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_width(uiProgressArc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(uiProgressArc, lv_color_hex(0x45413B), LV_PART_MAIN);
    lv_obj_set_style_arc_color(uiProgressArc, lv_color_hex(0xD6A45F), LV_PART_INDICATOR);

    uiStatus = makeLabel(&lv_font_montserrat_14, lv_color_hex(0xB7B9B3), 320, 0, -32);
    uiWeight = makeLabel(&lv_font_montserrat_48, lv_color_hex(0xF5F0E7), 340, 0, 10);
    lv_label_set_recolor(uiWeight, true);
    uiOffLabel = makeLabel(&lv_font_montserrat_20, lv_color_hex(0xF5F0E7), 120, -68, -112);
    uiTareLabel = makeLabel(&lv_font_montserrat_20, lv_color_hex(0xF5F0E7), 120, 68, -112);
    uiStartLabel = makeLabel(&lv_font_montserrat_20, lv_color_hex(0xF5F0E7), 160, 0, 86);
    uiTimer = makeLabel(&lv_font_montserrat_36, lv_color_hex(0xF5F0E7), 160, 0, 125);
    lv_label_set_text(uiOffLabel, "OFF");
    lv_label_set_text(uiTareLabel, "TARE");
    lv_label_set_text(uiStartLabel, "START");
    lv_label_set_text(uiTimer, "--.-s");
}

// LVGL redraws a widget whenever its text or style is set, even to the same
// value, and redrawing the screen over SPI delays the shot checks in loop().
// So the helpers below only touch LVGL when something actually changed.
static void setTextIfChanged(lv_obj_t* label, const char* text) {
    if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

// One look per button: normal, greyed out, or (START only) red STOP.
enum ButtonLook { LOOK_UNSET, LOOK_NORMAL, LOOK_DISABLED, LOOK_STOP };

static void applyButtonLook(lv_obj_t* btn, lv_obj_t* label, ButtonLook look,
                            ButtonLook& current, uint32_t top, uint32_t bottom, uint32_t edge) {
    if (look == current) return;
    current = look;
    if (look == LOOK_DISABLED) {
        setButtonPalette(btn, 0x484844, 0x333532, 0x5D605C);
        lv_obj_add_state(btn, LV_STATE_DISABLED);
    } else if (look == LOOK_STOP) {
        setButtonPalette(btn, 0xA94F40, 0x793A31, 0xD17E6D);
        lv_obj_clear_state(btn, LV_STATE_DISABLED);
    } else {
        setButtonPalette(btn, top, bottom, edge);
        lv_obj_clear_state(btn, LV_STATE_DISABLED);
    }
    lv_obj_set_style_text_color(label, lv_color_hex(look == LOOK_DISABLED ? 0x777A74 : 0xF5F0E7), 0);
}

static void updateUi() {
    bool ok     = scaleOk();
    bool active = shot.active();
    float w     = gWeight;
    char buf[48];

    // Status line
    const char* status = buf;
    if ((int32_t)(uiMsgUntil - millis()) > 0) {
        status = uiMsg;
    } else if (!ok) {
        status = "Searching for scale...";
    } else {
        switch (shot.state()) {
        case ShotController::HOLDING:    status = "Starting (holding button)"; break;
        case ShotController::BREWING:    status = "Brewing"; break;
        case ShotController::ABORT_GAP:
        case ShotController::STOP_PRESS: status = "Stopping"; break;
        default:
            switch (shot.lastReason()) {
            case ShotController::TARGET_REACHED:
                if (learner.status() == OvershootLearner::SETTLING) {
                    status = "Done - settling...";
                } else if (learner.status() == OvershootLearner::DONE && learner.hasFinal()) {
                    snprintf(buf, sizeof(buf), "Done  %+.1f g", learner.error());
                } else {
                    status = "Done";
                }
                break;
            case ShotController::USER_STOP:      status = "Stopped"; break;
            case ShotController::TIMEOUT:        status = "Stopped: time limit"; break;
            case ShotController::SCALE_LOST:     status = "Stopped: scale lost"; break;
            default:
                snprintf(buf, sizeof(buf), "%s ready  %d%%",
                         gLags.sizeFor(targetG()) == LagProfiles::SINGLE ? "Single" : "Double",
                         gBattery);
                break;
            }
        }
    }
    setTextIfChanged(uiStatus, status);

    setTextIfChanged(uiStartLabel, active ? "STOP" : "START");

    // Timer and progress arc (lv_arc_set_value already ignores unchanged values)
    if (ok) {
        uint32_t t = gScaleTimer;
        snprintf(buf, sizeof(buf), "%lu.%lus",
                 (unsigned long)(t / 1000), (unsigned long)((t % 1000) / 100));
        setTextIfChanged(uiTimer, buf);
        lv_arc_set_value(uiProgressArc, constrain((int)(w / targetG() * 1000), 0, 1000));
    } else {
        setTextIfChanged(uiTimer, "--.-s");
        lv_arc_set_value(uiProgressArc, 0);
    }

    // Weight / target
    if (ok) {
        int dg = (int)lroundf(w * 10);
        snprintf(buf, sizeof(buf), "%s%d.%d/#D6A45F %d.%dg#",
                 dg < 0 ? "-" : "", abs(dg) / 10, abs(dg) % 10,
                 (int)(targetDg / 10), (int)(targetDg % 10));
    } else {
        snprintf(buf, sizeof(buf), "--.-/#D6A45F %d.%dg#",
                 (int)(targetDg / 10), (int)(targetDg % 10));
    }
    setTextIfChanged(uiWeight, buf);

    // Buttons
    static ButtonLook offLook = LOOK_UNSET, tareLook = LOOK_UNSET, startLook = LOOK_UNSET;
    applyButtonLook(uiOffSector, uiOffLabel, active ? LOOK_DISABLED : LOOK_NORMAL,
                    offLook, 0x965A4B, 0x704035, 0xC08A75);
    applyButtonLook(uiTareSector, uiTareLabel, (active || !ok) ? LOOK_DISABLED : LOOK_NORMAL,
                    tareLook, 0x526E70, 0x354F51, 0x819B96);
    applyButtonLook(uiStartSector, uiStartLabel,
                    active ? LOOK_STOP : (!ok ? LOOK_DISABLED : LOOK_NORMAL),
                    startLook, 0x4C805C, 0x2D5E40, 0x89A58A);
}

static void enterLowPowerSleep() {
    if (digitalRead(PIN_TOUCH_INT) == LOW || digitalRead(PIN_ENC_SW) == LOW) {
        Serial.println("Sleep deferred: a wake input is active");
        gIdleTimer.activity(millis());
        return;
    }

    gpio_num_t touchPin = (gpio_num_t)PIN_TOUCH_INT;
    gpio_num_t knobPin = (gpio_num_t)PIN_ENC_SW;
    esp_err_t err = gpio_sleep_sel_en(touchPin);
    if (err == ESP_OK) err = gpio_sleep_set_direction(touchPin, GPIO_MODE_INPUT);
    if (err == ESP_OK) err = gpio_sleep_set_pull_mode(touchPin, GPIO_PULLUP_ONLY);
    if (err == ESP_OK) err = gpio_sleep_sel_en(knobPin);
    if (err == ESP_OK) err = gpio_sleep_set_direction(knobPin, GPIO_MODE_INPUT);
    if (err == ESP_OK) err = gpio_sleep_set_pull_mode(knobPin, GPIO_PULLUP_ONLY);
    if (err == ESP_OK) err = gpio_wakeup_enable(touchPin, GPIO_INTR_LOW_LEVEL);
    if (err == ESP_OK) err = gpio_wakeup_enable(knobPin, GPIO_INTR_LOW_LEVEL);
    if (err == ESP_OK) err = esp_sleep_enable_gpio_wakeup();
    if (err != ESP_OK) {
        Serial.printf("Cannot configure low-power wake: %s\r\n", esp_err_to_name(err));
        gpio_wakeup_disable(touchPin);
        gpio_wakeup_disable(knobPin);
        gpio_sleep_sel_dis(touchPin);
        gpio_sleep_sel_dis(knobPin);
        gIdleTimer.activity(millis());
        return;
    }
    Serial.printf("Light sleep wake armed: touch GPIO %d=%d, knob GPIO %d=%d (active LOW)\r\n",
                  PIN_TOUCH_INT, digitalRead(PIN_TOUCH_INT),
                  PIN_ENC_SW, digitalRead(PIN_ENC_SW));

    showMessage("Going to sleep...");
    updateUi();
    lv_timer_handler();
    gSleepRequested.store(true);
    uint32_t start = millis();
    while (!gBleStopped.load()) {
        if (millis() - start >= 30000) {
            Serial.println("BLE shutdown timed out; restarting");
            ESP.restart();
        }
        delay(10);
    }
    if (esp_bt_controller_get_status() != ESP_BT_CONTROLLER_STATUS_IDLE) {
        Serial.println("BLE controller did not stop; restarting");
        ESP.restart();
    }

    pinMode(BREW_PIN, INPUT_PULLDOWN);
    digitalWrite(PIN_LCD_BL, LOW);
    Serial.println("Entering light sleep; touch or press the knob to wake");
    serialDrain();

    bool knobPressed = false;
    bool touched = false;
    esp_sleep_wakeup_cause_t wakeCause = ESP_SLEEP_WAKEUP_UNDEFINED;
    for (;;) {
        err = esp_sleep_enable_timer_wakeup(50000);
        if (err == ESP_OK) err = esp_light_sleep_start();
        if (err != ESP_OK) {
            Serial.printf("Light sleep failed: %s; restarting\r\n", esp_err_to_name(err));
            serialDrain();
            ESP.restart();
        }

        wakeCause = esp_sleep_get_wakeup_cause();
        knobPressed = digitalRead(knobPin) == LOW;
        uint8_t touchData[5] = {0};
        touched = readTouchPacket(touchData) && touchData[0] > 0;
        if (wakeCause == ESP_SLEEP_WAKEUP_GPIO || knobPressed || touched) break;
    }

    Serial.printf("Wake detected: cause=%d, touch=%d, knob=%d\r\n",
                  (int)wakeCause, touched, knobPressed);
    gpio_wakeup_disable(touchPin);
    gpio_wakeup_disable(knobPin);
    gpio_sleep_sel_dis(touchPin);
    gpio_sleep_sel_dis(knobPin);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);

    digitalWrite(PIN_LCD_BL, HIGH);
    gIgnoreWakeTouch = true;
    gWakeGuardStart = millis();
    gIgnoreWakeKnobUntilRelease = knobPressed;
    gConnected = false;
    gScaleFound = false;
    gLastFrameMs = 0;
    gSleepRequested.store(false);
    gBleStopped.store(false);
    xQueueReset(gCmdQueue);
    if (xTaskCreatePinnedToCore(bleTask, "ble", 8192, NULL, 2, NULL, 0) != pdPASS) {
        Serial.println("Cannot restart BLE task after wake; restarting");
        ESP.restart();
    }
    gIdleTimer.activity(millis());
    showMessage("Awake");
    updateUi();
    lv_timer_handler();
}

// Ask the scale to power off, and give the BLE task time to send it.
static void sendScaleShutdown() {
    if (!gConnected) return;
    Serial.println("Sending scale shutdown");
    queueScaleCmd(bookoo::CMD_SHUTDOWN);
    uint32_t start = millis();
    while (uxQueueMessagesWaiting(gCmdQueue) > 0 && millis() - start < 1000) delay(10);
    delay(300);   // the BLE task has dequeued it; let the write itself finish
}

// Deep sleep: only the touch controller's INT line (an RTC-capable GPIO) can
// wake the chip. Waking runs setup() again from the start.
static void enterDeepSleep(bool turnScaleOff) {
    gpio_num_t wakePin = (gpio_num_t)PIN_TOUCH_INT;
    if (digitalRead(PIN_TOUCH_INT) == LOW) {
        Serial.println("Sleep deferred: touch interrupt is active");
        gIdleTimer.activity(millis());
        return;
    }
    if (targetDirty) {   // RAM is lost in deep sleep
        prefs.putInt("target", targetDg);
        targetDirty = false;
    }

    showMessage(turnScaleOff && gConnected ? "Turning off scale..." : "Going to sleep...");
    updateUi();
    lv_timer_handler();

    if (turnScaleOff) sendScaleShutdown();

    // Stop BLE so the scale sees a clean disconnect. Deep sleep cuts the radio
    // anyway, so a timeout here is not fatal.
    gSleepRequested.store(true);
    uint32_t start = millis();
    while (!gBleStopped.load() && millis() - start < 7000) delay(10);
    if (!gBleStopped.load()) Serial.println("BLE did not stop in time; sleeping anyway");

    // Display off. The power rails stay on (held below) so the touch
    // controller keeps scanning and can pull INT low to wake us.
    gfx.sleep();
    pinMode(BREW_PIN, INPUT_PULLDOWN);
    digitalWrite(PIN_LCD_BL, LOW);
    digitalWrite(PIN_PWR_1, HIGH);
    digitalWrite(PIN_PWR_2, HIGH);
    digitalWrite(PIN_TOUCH_RST, HIGH);
    for (gpio_num_t pin : kSleepHeldPins) {
        esp_err_t err = gpio_hold_en(pin);
        if (err != ESP_OK) {
            Serial.printf("Cannot hold GPIO %d for sleep: %s\r\n", (int)pin, esp_err_to_name(err));
        }
    }
    gpio_deep_sleep_hold_en();

    // Wake when INT goes low. Keep the RTC peripherals powered so the pull-up holds.
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_err_t err = esp_sleep_enable_ext0_wakeup(wakePin, 0);
    if (err == ESP_OK) err = rtc_gpio_pullup_en(wakePin);
    if (err == ESP_OK) err = rtc_gpio_pulldown_dis(wakePin);
    if (err != ESP_OK) {
        Serial.printf("Cannot configure touch wake: %s; restarting\r\n", esp_err_to_name(err));
        serialDrain();
        ESP.restart();
    }
#if SLEEP_TEST_TIMER_S
    esp_sleep_enable_timer_wakeup((uint64_t)SLEEP_TEST_TIMER_S * 1000000ULL);
    Serial.printf("Test timer wake armed: %d s\r\n", SLEEP_TEST_TIMER_S);
#endif

    Serial.printf("Entering deep sleep; touch the screen to wake (GPIO %d)\r\n", PIN_TOUCH_INT);
    serialDrain();
    esp_deep_sleep_start();
}

// OFF button (fromOffButton = true) and idle timeout both end up here.
static void enterSleep(bool fromOffButton) {
    bool turnScaleOff = fromOffButton && SCALE_OFF_WITH_DISPLAY;
#if USE_DEEP_SLEEP
    enterDeepSleep(turnScaleOff);
#else
    if (turnScaleOff) sendScaleShutdown();
    enterLowPowerSleep();
#endif
}

// ============================================================================
//  setup / loop
// ============================================================================
void setup() {
    // Release the button before initializing the rest of the application.
    pinMode(BREW_PIN, INPUT_PULLDOWN);
    pinMode(PIN_PWR_1, OUTPUT); digitalWrite(PIN_PWR_1, HIGH);
    pinMode(PIN_PWR_2, OUTPUT); digitalWrite(PIN_PWR_2, HIGH);
    pinMode(PIN_TOUCH_RST, OUTPUT); digitalWrite(PIN_TOUCH_RST, HIGH);
    pinMode(PIN_LCD_BL, OUTPUT); digitalWrite(PIN_LCD_BL, LOW);
    gpio_deep_sleep_hold_dis();
    for (gpio_num_t pin : kSleepHeldPins) {
        ESP_ERROR_CHECK(gpio_hold_dis(pin));
    }

    esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
    if (wakeCause == ESP_SLEEP_WAKEUP_EXT0) {
        gIgnoreWakeTouch = true;
        gWakeGuardStart = millis();
        gIgnoreWakeKnobUntilRelease = true;
        ESP_ERROR_CHECK(rtc_gpio_deinit((gpio_num_t)PIN_TOUCH_INT));
    }

    Serial.begin(115200);
    Serial.setTxTimeoutMs(10);   // without a PC reading, drop log output instead of stalling
    Serial.printf("Boot: reset reason %d (1=power-on, 3=software, 4=panic, 8=deep-sleep wake)\r\n",
                  (int)esp_reset_reason());
    if (wakeCause == ESP_SLEEP_WAKEUP_EXT0) {
        Serial.println("Wake cause: touch GPIO (EXT0)");
    } else if (wakeCause == ESP_SLEEP_WAKEUP_TIMER) {
        Serial.println("Wake cause: test timer (touch did NOT wake it)");
    } else if (wakeCause != ESP_SLEEP_WAKEUP_UNDEFINED) {
        Serial.printf("Wake cause: %d\r\n", (int)wakeCause);
    }

    pinMode(PIN_PWR_LED, OUTPUT); digitalWrite(PIN_PWR_LED, LOW);
    pinMode(PIN_PWR_1, OUTPUT);   digitalWrite(PIN_PWR_1, HIGH);
    pinMode(PIN_PWR_2, OUTPUT);   digitalWrite(PIN_PWR_2, HIGH);

    // Display reset, then init
    pinMode(PIN_LCD_RST, OUTPUT);
    digitalWrite(PIN_LCD_RST, HIGH); delay(10);
    digitalWrite(PIN_LCD_RST, LOW);  delay(10);
    digitalWrite(PIN_LCD_RST, HIGH); delay(120);
    gfx.init();
    gfx.fillScreen(TFT_BLACK);
    pinMode(PIN_LCD_BL, OUTPUT);
    digitalWrite(PIN_LCD_BL, HIGH);

    // Touch controller reset, then its interrupt line as an input
    pinMode(PIN_TOUCH_RST, OUTPUT);
    digitalWrite(PIN_TOUCH_RST, LOW);  delay(10);
    digitalWrite(PIN_TOUCH_RST, HIGH); delay(50);
    pinMode(PIN_TOUCH_INT, INPUT_PULLUP);
    Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL, 400000);

    // Knob
    pinMode(PIN_ENC_A, INPUT_PULLUP);
    pinMode(PIN_ENC_B, INPUT_PULLUP);
    pinMode(PIN_ENC_SW, INPUT_PULLUP);
    encPrev = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
    attachInterrupt(PIN_ENC_A, encoderISR, CHANGE);
    attachInterrupt(PIN_ENC_B, encoderISR, CHANGE);

    prefs.begin("brew", false);
    targetDg = constrain(prefs.getInt("target", targetDg),
                         (int32_t)(TARGET_MIN_G * 10), (int32_t)(TARGET_MAX_G * 10));
    loadLags();
    Serial.printf("Stop lag: single %.2f s%s, double %.2f s%s (predictive stop %s)\r\n",
                  gLags.lagFor(LagProfiles::SINGLE), gLags.learned(LagProfiles::SINGLE) ? "" : " (default)",
                  gLags.lagFor(LagProfiles::DOUBLE), gLags.learned(LagProfiles::DOUBLE) ? "" : " (default)",
                  PREDICTIVE_STOP ? "on" : "off");

    // LVGL
    lv_init();
    lv_disp_draw_buf_init(&drawBuf, drawPixels, NULL, sizeof(drawPixels) / sizeof(drawPixels[0]));
    static lv_disp_drv_t dispDrv;
    lv_disp_drv_init(&dispDrv);
    dispDrv.hor_res  = 360;
    dispDrv.ver_res  = 360;
    dispDrv.flush_cb = flushCb;
    dispDrv.draw_buf = &drawBuf;
    // LVGL rotates both the picture and the touch points, so the buttons stay
    // where they are drawn.
    static_assert(SCREEN_ROTATION == 0 || SCREEN_ROTATION == 90 ||
                  SCREEN_ROTATION == 180 || SCREEN_ROTATION == 270,
                  "SCREEN_ROTATION must be 0, 90, 180 or 270");
    if (SCREEN_ROTATION != 0) {
        dispDrv.sw_rotate = 1;
        dispDrv.rotated = SCREEN_ROTATION == 90  ? LV_DISP_ROT_90
                        : SCREEN_ROTATION == 180 ? LV_DISP_ROT_180 : LV_DISP_ROT_270;
    }
    lv_disp_drv_register(&dispDrv);

    static lv_indev_drv_t indevDrv;
    lv_indev_drv_init(&indevDrv);
    indevDrv.type    = LV_INDEV_TYPE_POINTER;
    indevDrv.read_cb = touchCb;
    lv_indev_drv_register(&indevDrv);

    buildUi();
    updateUi();

    gCmdQueue = xQueueCreate(8, sizeof(bookoo::Frame));
    xTaskCreatePinnedToCore(bleTask, "ble", 8192, NULL, 2, NULL, 0);
    gIdleTimer.activity(millis());
}

void loop() {
    static int lastTouchIntLevel = -1;
    static int lastKnobSwitchLevel = -1;
    int touchIntLevel = digitalRead(PIN_TOUCH_INT);
    int knobSwitchLevel = digitalRead(PIN_ENC_SW);
    if (touchIntLevel != lastTouchIntLevel || knobSwitchLevel != lastKnobSwitchLevel) {
        Serial.printf("Wake inputs: touch GPIO %d=%s, knob GPIO %d=%s\r\n",
                      PIN_TOUCH_INT, touchIntLevel == LOW ? "LOW" : "HIGH",
                      PIN_ENC_SW, knobSwitchLevel == LOW ? "LOW" : "HIGH");
        lastTouchIntLevel = touchIntLevel;
        lastKnobSwitchLevel = knobSwitchLevel;
    }

    // Shot timing first, so screen drawing can never delay a button edge by more than one frame.
    trackFlow();
    shot.tick(millis(), gWeight, scaleOk(), targetG(), gFlow.gramsPerSec(millis()));
    updateLearning(millis());

    static int32_t lastEncoderCount = 0;
    int32_t encoderCount = encCount;
    if (encoderCount != lastEncoderCount) {
        lastEncoderCount = encoderCount;
        gIdleTimer.activity(millis());
    }
    handleKnob();
    handleKnobSwitch();
    saveTargetIfIdle();

    static uint32_t lastUi = 0;
    if (millis() - lastUi >= 100) {
        lastUi = millis();
        updateUi();
    }
    lv_timer_handler();
    if (uiSleepRequested && !shot.active() && digitalRead(PIN_TOUCH_INT) != LOW) {
        uiSleepRequested = false;
        enterSleep(true);
    }
    if (gIdleTimer.expired(millis(), SLEEP_IDLE_MS, shot.active())) enterSleep(false);
    delay(2);
}
