# ESP32Monitor

This PlatformIO project targets the Freenove FNK0104S with a 480 × 320 ST7796 display, 16 MiB flash and 8 MiB octal PSRAM. It uses the board-specific TFT_eSPI library included in `lib`.

Open this folder in PlatformIO and select **Build**, or run `pio run -e fnk0104s`. The application binary is `.pio/build/fnk0104s/firmware.bin`. Building leaves the connected board unchanged.

## Reading the display

Tap the bottom tabs or send a digit from 1 to 4 over USB serial at 115200 baud. Readings update once per second. Switching pages keeps the graphs running.

| Key | Page | What to look for |
| --- | --- | --- |
| 1 | Overview | Hardware, memory, firmware versions, MAC, temperature and uptime |
| 2 | Memory | Usage bars and the last 60 samples of internal heap usage |
| 3 | CPU | Per-core load, task count, reset reason and the last 60 temperature samples |
| 4 | Network | Wi-Fi controls, network name, local IP, gateway, signal strength and channel |

Wi-Fi starts off. On Network, tap **Try saved network** to use the profile stored on the ESP32. For a new profile, tap **Set up Wi-Fi**, choose a visible 2.4 GHz network, enter the password and tap **Save**. Save replaces the station profile and attempts to join immediately. Use ABC for capitals and #+= for punctuation. The password is masked. The IP address and gateway appear after the router assigns an address. A failed attempt turns the radio off after 20 seconds. The signal graph shows the last 60 seconds in dBm. Higher values indicate stronger reception. Tap Disconnect in the upper right to turn Wi-Fi off and keep the profile.

CPU load estimates the fraction of the last interval each core spent outside its FreeRTOS idle task, including dashboard activity. The first reading appears after one sampling interval. The graphs show the minimum and maximum for the current window and put the newest reading at the right.

## Interpreting the numbers

- The header shows the processor model, silicon revision, core count and current CPU frequency.
- The bars show the percentage used. Each row lists used, free and total space in KiB for the internal heap, PSRAM and active firmware slot. Firmware free space is room for a larger program in this slot. The physical flash total also includes the second OTA slot, filesystem and system partitions. If PSRAM is unavailable, the dashboard draws directly to the display.
- Min free tracks the lowest available internal heap since boot. Largest block shows how much internal heap can be allocated in one block. The middle rows identify ESP-IDF, the FreeRTOS kernel and the factory base MAC address.
- Chip temperature is the on-chip sensor reading in Celsius. Uptime counts days, hours, minutes and seconds since boot.
