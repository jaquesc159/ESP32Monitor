#pragma once
#include <WiFi.h>
#include <esp_wifi.h>

namespace radio {
enum Mode { Off, Joining, Online, Scanning, Picker, Keyboard };
Mode mode = Off;
constexpr int disconnectX = 350, disconnectY = 44, disconnectW = 118, disconnectH = 44;
const char *message = "Off";
uint32_t started;
int count, first;
String ssid;
bool upper, symbols, openNetwork;
char password[65];
size_t length;

void clearPassword() {
    explicit_bzero(password, sizeof password);
    length = 0;
}

void stop(const char *reason = "Off") {
    clearPassword();
    WiFi.scanDelete();
    WiFi.mode(WIFI_OFF);
    mode = Off;
    message = reason;
}

void start(bool scan) {
    if (!WiFi.STA.begin(false)) return stop("Radio unavailable");
    started = millis();
    if (scan) {
        mode = Scanning;
        message = "Searching 2.4 GHz...";
        first = count = 0;
        if (WiFi.scanNetworks(true) == WIFI_SCAN_FAILED) stop("Search failed");
        return;
    }
    wifi_config_t config{};
    bool read = esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK;
    bool saved = config.sta.ssid[0] != 0;
    explicit_bzero(&config, sizeof config);
    if (!read) return stop("Cannot read saved profile");
    if (!saved) return stop("No saved Wi-Fi. Tap Set up");
    if (!WiFi.STA.connect()) return stop("Cannot start. Tap Set up");
    mode = Joining;
    message = "Joining saved network...";
}

void update() {
    if (mode == Scanning) {
        int n = WiFi.scanComplete();
        if (n == WIFI_SCAN_RUNNING && millis() - started < 15000) return;
        if (n <= 0) return stop(n ? "Search failed" : "No 2.4 GHz networks found");
        count = min(n, 255);
        mode = Picker;
        message = "Choose network";
        return;
    }
    if (mode != Joining && mode != Online) return;
    if (WiFi.isConnected() && uint32_t(WiFi.localIP()) != 0) {
        mode = Online;
        message = "Connected";
        started = millis();
        return;
    }
    mode = Joining;
    bool linked = WiFi.STA.connected();
    message = linked ? "Waiting for IP address..." : "Connecting...";
    if (millis() - started < 20000) return;
    if (linked) return stop("No IP address from router");
    if (WiFi.status() == WL_NO_SSID_AVAIL) return stop("Network not found. Tap Set up");
    stop("Join failed. Check network and key");
}

const char *keys() {
    if (symbols) return "12345678!@#$%^&*()-_=+[]{};:'\",.<>/?\\|`~";
    return upper ? "1234567890QWERTYUIOPASDFGHJKL-ZXCVBNM_./"
                 : "1234567890qwertyuiopasdfghjkl-zxcvbnm_./";
}

void tap(int x, int y) {
    if (mode == Online) {
        if (x >= disconnectX && x < disconnectX + disconnectW &&
            y >= disconnectY && y < disconnectY + disconnectH) stop();
        return;
    }
    if (mode == Keyboard) {
        if (y < 62) return;
        if (y < 222) {
            int index = (y - 62) / 40 * 10 + x / 48;
            if (!openNetwork && length < 64 && index < int(strlen(keys())))
                password[length++] = keys()[index];
        } else {
            switch (x / 80) {
                case 0: clearPassword(); mode = Picker; message = "Choose network"; break;
                case 1: upper = !upper; symbols = false; break;
                case 2: symbols = !symbols; break;
                case 3: if (!openNetwork && length < 64) password[length++] = ' '; break;
                case 4: if (length) password[--length] = 0; break;
                case 5:
                    if (!openNetwork && length < 8) { message = "Minimum 8 characters"; break; }
                    WiFi.scanDelete();
                    if (!WiFi.STA.connect(ssid.c_str(), openNetwork ? nullptr : password))
                        return stop("Could not join. Tap Set up");
                    clearPassword();
                    started = millis();
                    mode = Joining;
                    message = "Connecting...";
                    break;
            }
        }
        return;
    }
    if (mode == Picker) {
        if (y >= 214) {
            if (x < 160) stop();
            else if (x < 320) first = max(0, first - 4);
            else if (first + 4 < count) first += 4;
        } else if (y >= 54) {
            int index = first + (y - 54) / 40;
            if (index >= count) return;
            ssid = WiFi.SSID(index);
            if (!ssid.length()) return;
            openNetwork = WiFi.encryptionType(index) == WIFI_AUTH_OPEN;
            clearPassword();
            upper = symbols = false;
            mode = Keyboard;
            message = openNetwork ? "Open network" : "Password";
        }
        return;
    }
    if (y < 214 || y > 261) return;
    if (mode != Off) stop();
    else start(x >= 240);
}
}
