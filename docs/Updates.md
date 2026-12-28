# Setup, updates and recovery

## First installation

Use a classic ESP32-WROOM-32 board with 4 MB flash and the project partition layout. Follow [Build](Build.md) first. The initial install, including migration from 0.1.0, needs USB. Existing BMS firmware will be replaced. Preserve a private backup and verify pin assignments before attaching equipment.

1. Open a 115200 baud serial monitor during first boot. Save the printed setup key and separate admin password. The SSID starts with `sunrail-`. If you miss the keys, send `RESET-LOGIN` followed by a newline. This rotates both keys and keeps the network and MQTT settings.
2. Join that Wi-Fi network and stay connected if the phone reports no internet. If the captive portal does not appear or cannot prompt for a login, open **http://192.168.4.1/** in a normal browser. Log in as **admin**.
3. In Settings, scan for a 2.4 GHz network or type the exact SSID. Enter its password. Blank password fields preserve old values. Use the clear checkbox when switching to an open network. Change the setup or admin key if desired. Save and restart.
4. Return to your LAN. Find the device through the router's DHCP leases, the serial monitor or the printed .local address. The setup AP shuts off after connection. It reopens with the same key after 45 seconds offline. An ordinary fallback never unlocks updates.

## Install an update

Use a trusted build. Run `pio run` and `python tools/package.py` or download the firmware artifact from a successful build on the project main branch. Choose `Sunrail-WROOM.sru` under `.pio/build/esp32dev/` or in the unzipped artifact. Never rename a raw .bin. The SHA-256 digest detects accidental corruption. Packages have no publisher signature.

1. Ensure stable power. After startup, hold the board's **BOOT** button (GPIO0) for three seconds and release. Holding BOOT during reset can enter serial download mode. Maintenance disconnects normal Wi-Fi and MQTT. Expect telemetry gaps.
2. Join the setup AP, log in at **http://192.168.4.1/** and open **Settings → Firmware & updates**. Select the .sru file and choose **Verify and install**. The maintenance window lasts ten minutes. A regular LAN client cannot install firmware.
3. Keep power connected. The receiver checks the target header, size, SHA-256 and ESP image before selecting the alternate slot. An unsuccessful transfer leaves the current slot selected. After a lost response, check the active version before retrying.
4. After restart, rejoin the LAN. Check the version and changed slot, Wi-Fi, saved settings, live readings and MQTT. The application update preserves NVS. Keep a USB recovery path available.

## Bench acceptance

Both application slots are 1,310,720 bytes. The 48-byte package header is stripped before writing. The dashboard travels with the application. The package excludes bootloader and partition table changes.

Automatic rollback depends on bootloader support. For a pending image the application requests confirmation after 20 seconds once its service loop runs, Wi-Fi or setup AP is available, free heap exceeds 30,000 bytes and MQTT task allocation has no reported failure. It requests rollback if still pending after 120 seconds. This check does not verify sensor accuracy or broker connectivity.

On a spare board, verify first boot, wrong-password fallback, reconnection, settings after power loss, blocked LAN updates, a cancelled transfer and two successful updates alternating slots. Check minimum free heap under sustained browser and MQTT traffic. If the application cannot boot, restore the backup or reflash by USB. A merged full-flash image overwrites settings. Host tests exercise simulated peripherals and cannot establish physical flash recovery or radio reliability.
