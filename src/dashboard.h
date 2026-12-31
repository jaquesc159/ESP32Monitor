#pragma once

#include <Wire.h>
#include "radio.h"
#include <esp_ipc.h>
#include <esp_system.h>
#include <freertos/idf_additions.h>

namespace {
constexpr uint16_t panel = 0x1127;
enum Page { Overview, Memory, CPU, Network };
const char *const tabs[] = {"Overview", "Memory", "CPU", "Network"};
Page page = Overview;
bool touch, dirty = true;

constexpr int navTop = 270;
constexpr int samples = 60;
float temperatures[samples], heapUsed[samples], load[2] = {NAN, NAN};
float signalDbm[samples];
int nextPoint, points;
unsigned tasks;

const char *resetReason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "Power on";
        case ESP_RST_SW: return "Software";
        case ESP_RST_EXT: return "External";
        case ESP_RST_PANIC: return "Panic";
        case ESP_RST_INT_WDT: return "Interrupt watchdog";
        case ESP_RST_TASK_WDT: return "Task watchdog";
        case ESP_RST_WDT: return "Watchdog";
        case ESP_RST_DEEPSLEEP: return "Deep sleep";
        case ESP_RST_BROWNOUT: return "Brownout";
        case ESP_RST_USB: return "USB";
        case ESP_RST_JTAG: return "JTAG";
        default: return "Other";
    }
}

void sample() {
    static uint32_t previousTime, previousIdle[2];
    // A brief context switch commits idle time even on an otherwise quiet core.
    esp_ipc_call_blocking(1 - xPortGetCoreID(), [](void *) {}, nullptr);
    const uint32_t now = micros(), elapsed = now - previousTime;
    for (int core = 0; core < 2; ++core) {
        TaskStatus_t info{};
        vTaskGetInfo(xTaskGetIdleTaskHandleForCore(core), &info, pdFALSE, eInvalid);
        const uint32_t idle = info.ulRunTimeCounter;
        const uint32_t delta = idle - previousIdle[core];
        if (points && elapsed) load[core] = 100.f * (elapsed - min(delta, elapsed)) / elapsed;
        previousIdle[core] = idle;
    }
    previousTime = now;
    tasks = uxTaskGetNumberOfTasks();
    temperatures[nextPoint] = temperatureRead();
    heapUsed[nextPoint] = (ESP.getHeapSize() - ESP.getFreeHeap()) / 1024.f;
    radio::update();
    signalDbm[nextPoint] = radio::mode == radio::Online ? float(WiFi.RSSI()) : NAN;
    nextPoint = (nextPoint + 1) % samples;
    if (points < samples) ++points;
}

void tap(int x, int y) {
    if (x < 0 || x >= 480 || y < 0 || y >= 320) return;
    if (y >= navTop) {
        if (x / 120 != Network && radio::mode >= radio::Scanning) radio::stop();
        page = Page(x / 120);
    } else if (page == Network) {
        if (radio::mode == radio::Off) {
            for (float &value : signalDbm) value = NAN;
        }
        radio::tap(x, y);
    }
    dirty = true;
}

void pollTouch() {
    static bool down;
    static uint32_t released;
    if (!touch) return;
    Wire.beginTransmission(0x38);
    Wire.write(2);
    if (Wire.endTransmission(false) || Wire.requestFrom(uint8_t(0x38), size_t(5)) != 5) return;
    int count = Wire.read() & 15;
    int high = Wire.read() & 15;
    int y = 319 - ((high << 8) | Wire.read());
    high = Wire.read() & 15;
    int x = (high << 8) | Wire.read();
    if (!count && down) released = millis();
    if (!down && count == 1 && millis() - released > 65) tap(x, y);
    down = count != 0;
}

template <typename Display>
void plot(Display &screen, const float *values, const String &title, uint16_t color) {
    float lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < points; ++i) {
        if (!isfinite(values[i])) continue;
        lo = min(lo, values[i]);
        hi = max(hi, values[i]);
    }
    screen.fillRoundRect(12, 166, 456, 96, 8, panel);
    screen.setTextDatum(ML_DATUM);
    screen.setTextColor(color);
    screen.drawString(title, 20, 181, 2);
    if (!isfinite(lo)) return;
    screen.setTextDatum(MR_DATUM);
    screen.drawString(String(lo, 1) + " - " + String(hi, 1), 460, 181, 2);
    if (hi - lo < 2) {
        lo = (hi + lo) / 2 - 1;
        hi = lo + 2;
    }
    for (int y : {198, 225, 252}) screen.drawFastHLine(20, y, 440, 0x294B);
    int px = -1, py = 0;
    for (int i = 0; i < points; ++i) {
        float value = values[(nextPoint + samples - points + i) % samples];
        if (!isfinite(value)) { px = -1; continue; }
        int x = 459 - (points - 1 - i) * 439 / (samples - 1);
        int y = 252 - roundf((value - lo) * 54 / (hi - lo));
        if (px >= 0) screen.drawLine(px, py, x, y, color);
        if (i == points - 1) screen.fillCircle(x, y, 3, color);
        px = x;
        py = y;
    }
}
} // namespace

