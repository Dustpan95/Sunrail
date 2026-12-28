# Setup, updates and recovery

## First installation

Use a classic ESP32-WROOM-32 board with 4 MB flash and the project partition layout. Follow [Build](Build.md) first. The initial install, including migration from 0.1.0, needs USB. Existing BMS firmware will be replaced. Preserve a private backup and verify pin assignments before attaching equipment.

1. Open a 115200 baud serial monitor during first boot. Save the printed setup key and separate admin password. The SSID starts with `sunrail-`. If you miss the keys, send `RESET-LOGIN` followed by a newline. This rotates both keys and keeps the network and MQTT settings.
2. Join that Wi-Fi network and stay connected if the phone reports no internet. If the captive portal does not appear or cannot prompt for a login, open **http://192.168.4.1/** in a normal browser. Log in as **admin**.
3. In Settings, scan for a 2.4 GHz network or type the exact SSID. Enter its password. For the same destination, blank password fields preserve old values. When changing SSID or broker address or port, re-enter the corresponding password or explicitly clear it. Use the clear checkbox when switching to an open network. Change the setup or admin key if desired. Save and restart.
4. Return to your LAN. Find the device through the router's DHCP leases, the serial monitor or the printed .local address. The device retries an unsuccessful AP start every five seconds. The setup AP shuts off after connection. It reopens with the same key after 45 seconds offline. An ordinary fallback never unlocks updates.

### Preserving settings

The device initializes credentials when settings are absent. If an existing record cannot be read or validated, startup stops before enabling UART polling or the web interface. Check the USB message at 115200 baud. First try restarting with a stable supply. Preserve a private flash backup before repair. Reinstall a known compatible application with the same partition map if needed. A full erase or merged image would destroy settings. A trial boot leaves the configuration unchanged and requests rollback if it cannot load it. Credential rotation is blocked while a trial boot is pending.

A change of Wi-Fi network or broker endpoint (including port) requires re-entering the corresponding password or explicitly clearing it if one was saved. This avoids sending an old password to a new destination.

## Install an update

Use a trusted build. Run `pio run` and `python tools/package.py` or download the firmware artifact from a successful build on the project main branch. Choose `Sunrail-WROOM.sru` under `.pio/build/esp32dev/` or in the unzipped artifact. Never rename a raw .bin. The SHA-256 digest detects accidental corruption. Packages have no publisher signature.

1. Ensure stable power. After startup, hold the board's **BOOT** button (GPIO0) for three seconds and release. Holding BOOT during reset can enter serial download mode. Maintenance disconnects normal Wi-Fi and MQTT. Expect telemetry gaps.
2. Join the setup AP, log in at **http://192.168.4.1/** and open **Settings → Firmware & updates**. Select the .sru file and choose **Verify and install**. The maintenance window lasts ten minutes. A regular LAN client cannot install firmware.
3. Keep power connected. The receiver checks the upload length, target header and both slot addresses and sizes before opening flash. It checks the full SHA-256 digest and ESP image before selecting the alternate slot. A 30-second gap between upload callbacks invalidates the transfer. The HTTP reader may terminate an idle connection earlier. An unsuccessful transfer leaves the current slot selected. After a lost response, check the active version before retrying.
4. After restart, rejoin the LAN. Check the version and changed slot, Wi-Fi, saved settings, live readings and MQTT. The application update preserves NVS. Keep a USB recovery path available.

## Dashboard behavior

Temperature units change immediately and are stored per browser origin when storage is available. Changing units alone does not restart the board. A connection loss hides current readings and update controls. An open settings form retains your edits in the tab. Confirm the destination and settings after reconnecting before saving. Refreshing the page discards unsaved edits. Text limits apply to UTF-8 bytes.

## Bench acceptance

Both application slots are 1,310,720 bytes, starting at 0x10000 and 0x150000. The packaging tool reads the generated partitions.bin alongside firmware.bin and checks the partition table, NVS area, OTA selector and 4 MiB flash boundary. The 48-byte package header is stripped before writing. The dashboard travels with the application. The package excludes bootloader and partition table changes.

Automatic rollback depends on bootloader support. For a pending image the application requests confirmation after 20 seconds once its service loop runs, Wi-Fi or setup AP is available, free heap exceeds 30,000 bytes and MQTT task allocation has no reported failure. It requests rollback if still pending after 120 seconds. This check does not verify sensor accuracy or broker connectivity.

On a spare board, verify first boot, wrong-password fallback, reconnection, settings after power loss, blocked LAN updates, a cancelled transfer and two successful updates alternating slots. Check minimum free heap under sustained browser and MQTT traffic. If the application cannot boot, restore the backup or reflash by USB. A merged full-flash image overwrites settings. Host tests exercise simulated peripherals and cannot establish physical flash recovery or radio reliability.
