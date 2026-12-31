#include <Arduino.h>
#include <TFT_eSPI.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "dashboard.h"

namespace {
TFT_eSPI lcd;
TFT_eSprite frame(&lcd);
constexpr uint16_t bg = 0x0863, muted = 0xADDA;
constexpr uint16_t mint = 0x5F79, amber = 0xFE88, blue = 0x6DFF;
constexpr unsigned MiB = 1024 * 1024;
char mac[18] = "Unavailable";
char revision[20];
bool buffered;
unsigned appSize, appCapacity;

template <typename Display>
void clearDashboard(Display &screen) {
    // TFT_eSprite inherits fillScreen(), which uses the panel's portrait width.
    // Use the actual drawing surface so the rightmost 160 columns clear too.
    screen.fillRect(0, 0, screen.width(), screen.height(), bg);
}

bool checkFrameClear() {
    // Test the old clipping boundary and the right edge before displaying anything.
    const int columns[] = {319, 320, 464, 479};
    for (int x : columns) frame.drawPixel(x, 121, TFT_WHITE);
    clearDashboard(frame);
    for (int x : columns) {
        if (frame.readPixel(x, 121) != bg) return false;
    }
    return true;
}

template <typename Display>
void drawDashboard(Display &screen) {
    const unsigned seconds = esp_timer_get_time() / 1000000ULL;
    char uptime[24];
    snprintf(uptime, sizeof uptime, "%ud %02u:%02u:%02u", seconds / 86400,
             seconds / 3600 % 24, seconds / 60 % 60, seconds % 60);
    const float temp = temperatures[(nextPoint + samples - 1) % samples];
    const String chipTemp = isfinite(temp) ? String(temp, 1) + " C" : "N/A";
    const String cpu = String(ESP.getCpuFreqMHz()) + " MHz";
    const String cores = String(ESP.getChipCores()) + " cores";
    const unsigned ramTotal = ESP.getHeapSize(), ramFree = ESP.getFreeHeap();
    const unsigned low = ESP.getMinFreeHeap() / 1024;
    const unsigned largest = ESP.getMaxAllocHeap() / 1024;
    const String flash = String(ESP.getFlashChipSize() / MiB) + " MiB";
    const unsigned psramSize = ESP.getPsramSize();
    const unsigned psramFree = ESP.getFreePsram();

    clearDashboard(screen);
    auto label = [&](const String &s, int x, int y, int font, uint16_t color, int datum) {
        screen.setTextDatum(datum);
        screen.setTextColor(color);
        screen.drawString(s, x, y, font);
    };
    label(ESP.getChipModel(), 14, 23, 4, TFT_WHITE, ML_DATUM);
    label(revision, 260, 23, 2, muted, MR_DATUM);
    label(cores, 352, 23, 2, TFT_WHITE, MR_DATUM);
    label(cpu, 466, 23, 2, mint, MR_DATUM);

    if (page == Overview || page == Memory) {
        screen.fillRoundRect(12, 43, 456, 119, 8, panel);
        label("Memory (KiB)", 20, 55, 2, muted, ML_DATUM);
        label("Used", 211, 55, 2, muted, MR_DATUM);
        label("Free", 300, 55, 2, muted, MR_DATUM);
        label("Total", 389, 55, 2, muted, MR_DATUM);
        label("Used %", 460, 55, 2, muted, MR_DATUM);

        auto usage = [&](int y, const char *name, unsigned total, unsigned freeBytes, uint16_t color) {
            label(name, 20, y, 2, TFT_WHITE, ML_DATUM);
            if (!total || freeBytes > total) {
                label("N/A", 460, y, 2, muted, MR_DATUM);
                if (Serial) Serial.printf("%s N/A | ", name);
                return;
            }
            const unsigned used = total - freeBytes;
            const float fraction = float(used) / total;
            // Round free down and used up so the columns add up to the total.
            const unsigned capacity = total / 1024, available = freeBytes / 1024;
            label(String(capacity - available), 211, y, 2, color, MR_DATUM);
            label(String(available), 300, y, 2, TFT_WHITE, MR_DATUM);
            label(String(capacity), 389, y, 2, muted, MR_DATUM);
            label(String(100 * fraction, 1) + "%", 460, y, 2, color, MR_DATUM);
            screen.fillRect(20, y + 11, 440, 4, 0x294B);
            const int width = roundf(440 * fraction);
            if (width) screen.fillRect(20, y + 11, width, 4, color);
            if (Serial) Serial.printf("%s %u used %u free %u total KiB (%.1f%%) | ",
                                     name, capacity - available, available, capacity, 100 * fraction);
        };
        usage(78, "RAM heap", ramTotal, ramFree, mint);
        usage(110, "PSRAM", psramSize, psramFree, blue);
        usage(142, "Firmware", appCapacity, appCapacity - appSize, amber);

        if (page == Memory) {
            plot(screen, heapUsed, "RAM used (KiB)  /  60 s", mint);
        } else {
            label("Min free: " + String(low) + " KiB", 16, 177, 2, mint, ML_DATUM);
            label("Largest block: " + String(largest) + " KiB", 464, 177, 2, mint, MR_DATUM);
            label("ESP-IDF " + String(ESP.getSdkVersion()), 16, 199, 2, TFT_WHITE, ML_DATUM);
            label("FreeRTOS " + String(tskKERNEL_VERSION_NUMBER), 464, 199, 2, TFT_WHITE, MR_DATUM);
            label("Base MAC " + String(mac), 16, 221, 2, muted, ML_DATUM);
            label("Flash " + flash, 464, 221, 2, muted, MR_DATUM);
            label("Chip " + chipTemp, 16, 248, 4, amber, ML_DATUM);
            label("Up " + String(uptime), 464, 248, 2, mint, MR_DATUM);
        }
    } else if (page == CPU) {
        for (int i = 0; i < 2; ++i) {
            int x = 12 + i * 232;
            uint16_t color = i ? blue : mint;
            screen.fillRoundRect(x, 43, 224, 62, 8, panel);
            label("Core " + String(i), x + 12, 68, 2, muted, ML_DATUM);
            label(isfinite(load[i]) ? String(load[i], 1) + "%" : "...", x + 212, 68, 4, color, MR_DATUM);
            screen.fillRect(x + 12, 91, 200, 5, 0x294B);
            if (load[i] > 0.25f) screen.fillRect(x + 12, 91, roundf(load[i] * 2), 5, color);
        }
        label(String(tasks) + " FreeRTOS tasks", 16, 121, 2, TFT_WHITE, ML_DATUM);
        label("Chip " + chipTemp, 464, 121, 2, amber, MR_DATUM);
        label("Reset: " + String(resetReason()), 16, 147, 2, muted, ML_DATUM);
        label(uptime, 464, 147, 2, muted, MR_DATUM);
        plot(screen, temperatures, "Chip temperature (C)  /  60 s", amber);
    } else {
        using namespace radio;
        auto button = [&](int x, int y, int w, int h, String text, uint16_t fill) {
            screen.fillRoundRect(x+2, y+2, w-4, h-4, 6, fill);
            label(text, x+w/2, y+h/2, 2, (fill == panel || fill == 0x294B) ? TFT_WHITE : bg, MC_DATUM);
        };
        auto fit = [&](String s, int width) {
            while (s.length() && screen.textWidth(s, 2) > width) s.remove(s.length()-1);
            return s;
        };
        if (mode == Picker || mode == Keyboard) {
            screen.fillRect(0, 0, 480, navTop, bg);
            if (mode == Picker) {
                label("Choose 2.4 GHz Wi-Fi", 12, 26, 4, TFT_WHITE, ML_DATUM);
                label(String(first/4+1) + " / " + String((count+3)/4), 464, 26, 2, mint, MR_DATUM);
                for (int i = first; i < min(first+4, count); ++i) {
                    int y = 54 + (i-first)*40;
                    screen.fillRoundRect(6, y+1, 468, 37, 6, panel);
                    label(fit(WiFi.SSID(i), 320), 14, y+20, 2, TFT_WHITE, ML_DATUM);
                    label(String(WiFi.RSSI(i)) + " dBm", 462, y+20, 2, mint, MR_DATUM);
                }
                button(0,214,160,54,"Cancel",blue);
                button(160,214,160,54,"Previous",panel);
                button(320,214,160,54,"Next",panel);
            } else {
                label(fit(ssid, 440), 12, 14, 2, mint, ML_DATUM);
                label(message, 12, 43, 2, TFT_WHITE, ML_DATUM);
                if (!openNetwork) {
                    String mask;
                    for (size_t i=0; i<length && i<20; ++i) mask += '*';
                    label(mask + " (" + String(length) + ")", 466, 43, 2, muted, MR_DATUM);
                    for (int i=0; keys()[i]; ++i)
                        button(i%10*48,62+i/10*40,48,40,String(keys()[i]),panel);
                } else {
                    label("This network has no password.",240,136,2,amber,MC_DATUM);
                }
                const char *actions[] = {"Back", upper ? "abc" : "ABC", symbols ? "Letters" : "#+=", "Space", "Delete", "Save"};
                for (int i=0; i<6; ++i)
                    if (!openNetwork || i==0 || i==5)
                        button(i*80,222,80,46,actions[i],i==5 ? mint : blue);
            }
        } else if (mode == Online) {
            screen.fillRoundRect(12, 43, 456, 117, 8, panel);
            label("Connected", 20, 56, 2, mint, ML_DATUM);
            label(fit(WiFi.SSID(), 320), 20, 77, 2, TFT_WHITE, ML_DATUM);
            button(disconnectX, disconnectY, disconnectW, disconnectH, "Disconnect", 0x294B);
            label("IP address", 20, 101, 2, muted, ML_DATUM);
            label("Gateway", 248, 101, 2, muted, ML_DATUM);
            label(WiFi.localIP().toString(), 20, 121, 2, TFT_WHITE, ML_DATUM);
            label(WiFi.gatewayIP().toString(), 248, 121, 2, TFT_WHITE, ML_DATUM);
            label("MAC " + String(mac), 20, 145, 2, muted, ML_DATUM);
            label("Channel " + String(WiFi.channel()), 460, 145, 2, muted, MR_DATUM);
            plot(screen, signalDbm, "Signal  " + String(WiFi.RSSI()) + " dBm  /  60 s", mint);
        } else {
            auto field = [&](int y, const char *name, String value) {
                label(name, 20, y, 2, muted, ML_DATUM);
                label(fit(value, 325), 460, y, 2, TFT_WHITE, MR_DATUM);
            };
            screen.fillRoundRect(12, 43, 456, 162, 8, panel);
            field(58, "Status", message);
            field(84, "Wi-Fi", "-");
            field(110, "IP address", "-");
            field(136, "Gateway", "-");
            field(162, "Signal", "-");
            field(188, "Base MAC", mac);
            if (mode == Off) {
                button(10,214,230,47,"Try saved network",panel);
                button(240,214,230,47,"Set up Wi-Fi",mint);
            } else button(10,214,460,47,"Cancel",blue);
        }
    }
    for (int i = 0; i < 4; ++i) {
        screen.fillRoundRect(i * 120 + 3, navTop, 114, 46, 7, i == page ? mint : panel);
        label(tabs[i], i * 120 + 60, 293, 2, i == page ? bg : TFT_WHITE, MC_DATUM);
    }
    if (Serial) {
        Serial.printf("Page=%s Touch=%d Buffer=%d CPU=%.1f/%.1f Tasks=%u Reset=%s WiFi=%s | ",
                      tabs[page], touch, buffered, load[0], load[1], tasks, resetReason(),
                      radio::message);
        if (radio::mode == radio::Online)
            Serial.printf("IP=%s Gateway=%s RSSI=%d | ", WiFi.localIP().toString().c_str(),
                          WiFi.gatewayIP().toString().c_str(), WiFi.RSSI());
        Serial.printf("%s %s | %s | %s | RAM low %u KiB | Largest block %u KiB | Flash %s | "
                      "ESP-IDF %s | FreeRTOS %s | Base MAC %s | Chip %s | Up %s\n",
                      ESP.getChipModel(), revision, cores.c_str(), cpu.c_str(), low,
                      largest, flash.c_str(), ESP.getSdkVersion(), tskKERNEL_VERSION_NUMBER,
                      mac, chipTemp.c_str(), uptime);
    }
}
} // namespace

void setup() {
    Serial.begin(115200);
    // FNK0104S shared display and touch reset.
    pinMode(18, OUTPUT);
    digitalWrite(18, LOW);
    delay(15);
    digitalWrite(18, HIGH);
    delay(200);
    Wire.begin(16, 15);
    Wire.beginTransmission(0x38);
    touch = Wire.endTransmission() == 0;
    lcd.init();
    lcd.setRotation(1);
    buffered = frame.createSprite(480, 320) != nullptr;
    if (buffered && !checkFrameClear()) {
        frame.deleteSprite();
        buffered = false;
    }

    // The running image occupies only one of the two OTA slots.
    const esp_partition_t *slot = esp_ota_get_running_partition();
    const unsigned image = ESP.getSketchSize();
    if (slot && image && image <= slot->size) {
        appCapacity = slot->size;
        appSize = image;
    }

    uint8_t address[6];
    if (esp_efuse_mac_get_default(address) == ESP_OK) {
        snprintf(mac, sizeof mac, "%02X:%02X:%02X:%02X:%02X:%02X",
                 address[0], address[1], address[2], address[3], address[4], address[5]);
    }
    const unsigned rev = ESP.getChipRevision();
    snprintf(revision, sizeof revision, "Rev %u.%u", rev / 100, rev % 100);
}

void loop() {
    static uint32_t last;
    pollTouch();
    while (Serial.available()) {
        const int key = Serial.read();
        if (key >= '1' && key <= '4') tap((key - '1') * 120 + 60, 293);
        if (page == Page::Network && radio::mode == radio::Off && key == 'c') tap(120, 237);
        if (page == Page::Network && radio::mode == radio::Off && key == 's') tap(360, 237);
    }
    if (!points || millis() - last >= 1000) {
        last = millis();
        sample();
        dirty = true;
    }
    if (dirty) {
        dirty = false;
        if (buffered) {
            drawDashboard(frame);
            frame.pushSprite(0, 0);
        } else {
            drawDashboard(lcd);
        }
    }
    delay(16);
}


