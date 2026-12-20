#include "idf/launcher_platform.h"
#include "powerSave.h"
#include <Preferences.h>
#include <Wire.h>
#include <interface.h>

#if __has_include("hal/bright/bright.h")
#include "hal/bright/bright.h"
#define USE_HAL_BRIGHT 1
#else
#define USE_HAL_BRIGHT 0
#endif

#ifndef HR2046_CS
#define HR2046_CS 21
#endif
#ifndef HR2046_CLK
#define HR2046_CLK 47
#endif
#ifndef HR2046_DIN
#define HR2046_DIN 48
#endif
#ifndef HR2046_DO
#define HR2046_DO 38
#endif
#ifndef HR2046_Z_MIN
#define HR2046_Z_MIN 35
#endif
#ifndef HR2046_Z_MAX
#define HR2046_Z_MAX 2000
#endif

struct Hr2046Cal {
    bool swap = true;
    int32_t x0 = 1936;
    int32_t x1 = 60;
    int32_t y0 = 1926;
    int32_t y1 = -3;
};

static Hr2046Cal g_cal;

static uint16_t hr2046Transfer(uint8_t cmd) {
    digitalWrite(HR2046_CS, LOW);
    for (int i = 7; i >= 0; i--) {
        digitalWrite(HR2046_DIN, (cmd >> i) & 1);
        digitalWrite(HR2046_CLK, LOW);
        delayMicroseconds(1);
        digitalWrite(HR2046_CLK, HIGH);
        delayMicroseconds(1);
    }
    uint16_t val = 0;
    for (int i = 11; i >= 0; i--) {
        digitalWrite(HR2046_CLK, LOW);
        delayMicroseconds(1);
        val = (val << 1) | (digitalRead(HR2046_DO) ? 1 : 0);
        digitalWrite(HR2046_CLK, HIGH);
        delayMicroseconds(1);
    }
    digitalWrite(HR2046_CS, HIGH);
    return val & 0x0FFF;
}

static bool hr2046ReadRaw(int32_t &rx, int32_t &ry) {
    uint16_t z1 = hr2046Transfer(0xB1);
    uint16_t z2 = hr2046Transfer(0xC1);
    int32_t z = (int32_t)z1 + 2048 - (int32_t)z2;
    if (z < HR2046_Z_MIN || z > HR2046_Z_MAX) return false;

    (void)hr2046Transfer(0xD0);
    (void)hr2046Transfer(0x90);
    (void)hr2046Transfer(0xD0);
    (void)hr2046Transfer(0x90);

    int32_t sumX = 0, sumY = 0;
    const int samples = 6;
    for (int i = 0; i < samples; i++) {
        sumX += hr2046Transfer(0xD0);
        sumY += hr2046Transfer(0x90);
    }
    rx = sumX / samples;
    ry = sumY / samples;

    z1 = hr2046Transfer(0xB0);
    if (z1 < HR2046_Z_MIN) return false;
    return true;
}

static void hr2046LoadCal() {
    Preferences prefs;
    if (prefs.begin("HR2046", true)) {
        if (prefs.getUChar("ok", 0)) {
            g_cal.swap = prefs.getUChar("swap", g_cal.swap ? 1 : 0) != 0;
            g_cal.x0 = prefs.getInt("x0", g_cal.x0);
            g_cal.x1 = prefs.getInt("x1", g_cal.x1);
            g_cal.y0 = prefs.getInt("y0", g_cal.y0);
            g_cal.y1 = prefs.getInt("y1", g_cal.y1);
        }
        prefs.end();
    }
}

/***************************************************************************************
** Function name: _setup_gpio()
** Location: main.cpp
** Description:   initial setup for the device
***************************************************************************************/
void _setup_gpio() {
    pinMode(HR2046_CS, OUTPUT);
    digitalWrite(HR2046_CS, HIGH);
    pinMode(HR2046_CLK, OUTPUT);
    digitalWrite(HR2046_CLK, HIGH);
    pinMode(HR2046_DIN, OUTPUT);
    digitalWrite(HR2046_DIN, LOW);
    pinMode(HR2046_DO, INPUT);
}

/***************************************************************************************
** Function name: _post_setup_gpio()
** Location: main.cpp
** Description:   second stage gpio setup to make a few functions work
***************************************************************************************/
void _post_setup_gpio() {
#if USE_HAL_BRIGHT
    hal_bright_attach(TFT_BL);
    hal_bright_set(TFT_BL, bright);
#else
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, bright > 0 ? HIGH : LOW);
#endif
    hr2046LoadCal();
    launcherConsolePrintf("%s\n", String("HR2046 Touch Ready").c_str());
}

/***************************************************************************************
** Function name: _late_setup_gpio()
** Location: main.cpp
** Description:   third stage gpio, run before bootscreen animation
***************************************************************************************/
void _late_setup_gpio() {}

/***************************************************************************************
** Function name: getBattery()
** Location: display.cpp
** Description:   Delivers the battery value from 1-100
***************************************************************************************/
int getBattery() { return 0; }

/*********************************************************************
** Function: setBrightness
** location: settings.cpp
** set brightness value
**********************************************************************/
void _setBrightness(uint8_t brightval) {
#if USE_HAL_BRIGHT
    hal_bright_set(TFT_BL, brightval);
#else
    uint32_t duty = (uint32_t)brightval * 255 / 100;
    if (duty > 255) duty = 255;
    analogWrite(TFT_BL, duty);
#endif
}

/*********************************************************************
** Function: InputHandler
** Handles the variables PrevPress, NextPress, SelPress, AnyKeyPress and EscPress
**********************************************************************/
void InputHandler(void) {
    checkPowerSaveTime();
    PrevPress = false;
    NextPress = false;
    SelPress = false;
    AnyKeyPress = false;
    EscPress = false;

    static long tm = launcherMillis();
    if (launcherMillis() - tm > 180 || LongPress) {
        int32_t rx = 0, ry = 0;
        if (hr2046ReadRaw(rx, ry)) {
            tm = launcherMillis();

            int32_t sx = g_cal.swap ? ry : rx;
            int32_t sy = g_cal.swap ? rx : ry;

            int32_t dx = g_cal.x1 - g_cal.x0;
            int32_t dy = g_cal.y1 - g_cal.y0;
            if (dx == 0) dx = 1;
            if (dy == 0) dy = 1;

            int32_t tx = (int32_t)((int64_t)(sx - g_cal.x0) * tftWidth / dx);
            int32_t ty = (int32_t)((int64_t)(sy - g_cal.y0) * tftHeight / dy);

            if (tx < 0) tx = 0;
            if (tx >= tftWidth) tx = tftWidth - 1;
            if (ty < 0) ty = 0;
            if (ty >= tftHeight) ty = tftHeight - 1;

            if (!wakeUpScreen()) AnyKeyPress = true;
            else return;

            touchPoint.x = tx;
            touchPoint.y = ty;
            touchPoint.pressed = true;
            touchHeatMap(touchPoint);
        }
    }
}

/*********************************************************************
** Function: powerOff
** location: mykeyboard.cpp
** Turns off the device (or try to)
**********************************************************************/
void powerOff() { esp_deep_sleep_start(); }

/*********************************************************************
** Function: reboot
** Handles reboot process for devices
**********************************************************************/
void reboot() { ESP.restart(); }
