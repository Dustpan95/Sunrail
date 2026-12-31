# Setup, updates and recovery

## First installation

Check the profile and flash size in [the build matrix](../README.md). Use USB for a first installation. Verify a private backup before replacing any working firmware. Disconnect all loads. Avoid the merged first-install image on any board whose settings you want to retain.

1. Open a 115200 baud serial monitor during first boot. Save the printed setup key and separate admin password. The SSID starts with `sunrail-`. If you miss the keys, send `RESET-LOGIN` followed by a newline. This rotates both keys and keeps the network and MQTT settings.
2. Join that Wi-Fi network and stay connected if the phone reports no internet. If the captive portal does not appear or cannot prompt for a login, open **http://192.168.4.1/** in a normal browser. Log in as **admin**.
3. In Settings, scan for a 2.4 GHz network or type the exact SSID. Enter its password. For the same destination, blank password fields preserve old values. When changing SSID or broker address or port, re-enter the corresponding password or explicitly clear it. Use the clear checkbox when switching to an open network. Change the setup or admin key if desired. Save and restart.
4. Return to your LAN. For DHCP, find the device through the router's leases, the serial monitor or the printed .local address. For Static IPv4, use the address you entered. The device retries an unsuccessful AP start every five seconds. The setup AP shuts off after connection. It reopens with the same key after 45 seconds offline. An ordinary fallback never unlocks updates.

## Wi-Fi addressing

**Automatic (DHCP)** is the default. The update reads older settings without rewriting them or changing passwords. A DHCP reservation on your DHCP server also works in automatic mode.

1. Open **Settings → Wi-Fi addressing** and select **Static IPv4**. Use the SSID of your LAN. When already online, the form suggests the current mask, gateway and DNS. It leaves the address for you to choose. Setup mode alone cannot discover your home network settings.
2. Choose an unused address outside the DHCP pool. For example, on a test LAN with router 10.20.6.1, mask 255.255.254.0 and DNS 10.20.6.16, a free address such as 10.20.7.42 could work. Use your actual network values. A local resolver such as Pi-hole can be primary DNS. Leave secondary DNS blank if all DNS requests should go through the primary.
3. Save and restart. From rc6, all supported network and control settings can be saved on the LAN. Rejoin your normal Wi-Fi and open the new address. Check **Diagnostics** for the active address, gateway and DNS. Verify MQTT and clock synchronization.
4. To switch back, select **Automatic (DHCP)** and save. The restart drops the manual address and uses DHCP again.

Both the browser and device reject malformed addresses, masks outside /8 through /30, network and broadcast addresses, a gateway outside the station subnet, and the setup AP address as the station IP. Validation cannot detect an address in use by another host or an unreachable router. Wi-Fi association alone does not prove LAN connectivity.

If the Wi-Fi stack rejects the configuration, the setup AP starts. If a valid but incorrect address makes the dashboard unreachable, hold BOOT for three seconds after startup and release it. Join the device's setup Wi-Fi, browse to **http://192.168.4.1/** and correct the settings or return to DHCP. The setup address stays fixed. Avoid holding BOOT during reset.

For authenticated clients using the existing configuration API, GET /api/config returns `ipMode` as `dhcp` or `static`. Include the rest of the normal settings in a POST. Static mode requires `lanIp`, `lanMask`, `lanGateway` and `lanDns` as strings, with an optional `lanDns2`. Send `ipMode` set to `dhcp` without the static fields to clear them. Omitting all six fields leaves the saved mode unchanged. Blank password fields preserve credentials for unchanged destinations.

### Preserving settings

The device initializes credentials when settings are absent. If an existing record cannot be read or validated, startup stops before enabling UART polling or the web interface. Check the USB message at 115200 baud. First try restarting with a stable supply. Preserve a private flash backup before repair. Reinstall a known compatible application with the same partition map if needed. A full erase or merged image would destroy settings. A trial boot leaves the configuration unchanged and requests rollback if it cannot load it. Credential rotation is blocked while a trial boot is pending.

Full WROOM retains the original `sunrail/config` record. Classic WROOM Victron-only uses `sunrail/veonly` and can read eligible WROOM settings on first use without overwriting the full record. It removes BMS and automation assignments. C6 Victron-only uses `sunrail/c6ve` and never imports classic WROOM pin assignments. Wired Heltec uses `sunrail/v3wired`. Switching profiles is a deliberate USB operation. Confirm the profile and recheck all outputs before reconnecting devices. If GPIO13 was previously assigned to a UART or relay with heating enabled, reassign it before moving to the new full WROOM environment.

A change of Wi-Fi network or broker endpoint (including port) requires re-entering the corresponding password or explicitly clearing it if one was saved. This avoids sending an old password to a new destination.

## Local administration from rc6

RC7 adds [Victron settings](Victron.md). A gateway configuration save restarts Sunrail, whereas a charger settings save targets only the connected controller. The C6 and WROOM Victron-only builds store the local ceiling separately so that RC6 still reads its original zero limit field.

Sign in as **admin** at the normal device IP from its trusted subnet. Use Settings to change the admin password or setup AP key, broker trust and destinations, command permissions, supported outputs and automation. A configuration save or CA replacement restarts Sunrail. Changing the admin password takes effect after reboot. Blank password fields retain saved credentials for unchanged destinations. USB credential recovery is still available if you lose the login.

[Web commands](Control.md#operate-a-commissioned-gateway) keep the existing checks and do not enable MQTT writes. The automatic setup AP remains limited. An authenticated, physically opened recovery AP is an alternative when the LAN is unavailable.

## Install an update

Build the exact environment in PlatformIO. Select its `Sunrail-<profile>.sru` from `.pio/build/<profile>/` or the corresponding release folder. Every profile has a distinct identifier. Older generic WROOM firmware expects a different identifier and the older wired V3 did not expose OTA. Plan a backed-up USB migration to this version for those devices. Never rename a .bin or edit an OTA header. Release all relay requests and inhibit automation before entering maintenance. The SHA-256 digest detects accidental corruption. It cannot authenticate the publisher.

### Selecting an image from a ZIP

Older dashboards (including rc8) require the individual matching `.sru`. **Once rc9 is running**, select the original GitHub all-profiles firmware ZIP under Settings → Updates & backup, choose an available image for this profile, and review the selection before installing. The browser extracts one file locally. The ESP32 receives the same OTA package as an individual upload. If browser decompression is unavailable, extract the file manually. A GitHub source-code ZIP cannot be used. Verify the published checksum independently.

A single download can contain mutually exclusive builds. The installed A/B partition table gives each slot a fixed capacity. Loading a smaller application first leaves the next slot unchanged. A larger layout with a dedicated recovery application would require a separate flash migration and power-loss recovery testing. This release keeps both existing application slots and the rollback path.

### Normal Wi-Fi on all four profiles from rc5

The two WROOM builds, wired Heltec V3 and C6 support updates on the trusted LAN. Turn off active relays, heater and auxiliary outputs and wait for any commands to finish. Open the device's IPv4 address or its `sunrail-….local` hostname from the same subnet, log in and choose **Settings → Firmware & updates → Verify and install** with the matching board and profile package selected. Keep power connected. The page checks for the new active slot and reloads after boot confirmation. Verify the version and live readings. Check the device IP directly before retrying if the browser loses contact.

The dashboard requests a single-use authorization tied to the client address, file length and package digest. Start the transfer within 30 seconds of authorization. The receiver still checks the profile and image integrity. HTTP is unencrypted. Keep the dashboard off the public internet and use the recovery AP on untrusted networks. This path grants no equipment-control permissions.

### Maintenance AP on all boards

Use this path to install rc9 on compatible pre-rc5 firmware or recover local access. Boards without a compatible OTA receiver still require initial USB installation.

1. Ensure stable power. After startup, hold the board's **BOOT** button (GPIO9 on the C6, GPIO0 on the other boards) for three seconds and release. Holding BOOT during reset can enter serial download mode. Maintenance disconnects normal Wi-Fi and MQTT. Expect telemetry gaps.
2. Join the setup AP, log in at **http://192.168.4.1/** and open **Settings → Firmware & updates**. Select the .sru file and choose **Verify and install**. The maintenance window lasts ten minutes. Normal LAN uploads are disabled during maintenance.
3. Keep power connected. The receiver checks the upload length, target header and both slot addresses and sizes before opening flash. It checks the full SHA-256 digest and ESP image before selecting the alternate slot. A 30-second gap between upload callbacks invalidates the transfer. The HTTP reader may terminate an idle connection earlier. An unsuccessful transfer leaves the current slot selected. After a lost response, check the active version before retrying.
4. After restart, rejoin the LAN. Check the version and changed slot, Wi-Fi, saved settings, live readings and MQTT. The application update preserves NVS. Keep a USB recovery path available.

## Dashboard behavior

Temperature units change immediately and are stored per browser origin when storage is available. Changing units alone does not restart the board. A connection loss hides current readings and update controls. An open settings form retains your edits in the tab. Confirm the destination and settings after reconnecting before saving. Refreshing the page discards unsaved edits. Text limits apply to UTF-8 bytes.

## Bench acceptance

Each classic WROOM slot is 1,310,720 bytes at 0x10000 or 0x150000 on 4 MiB flash. Heltec V3 and C6 Victron slots are 3,342,336 bytes each at 0x10000 and 0x340000 on 8 MiB flash. The packaging tool checks both application slots, NVS, the OTA selector, the ESP chip ID, profile, flash boundary and embedded image digest. The receiver strips the 48-byte envelope. OTA changes only the application, including the dashboard.

Automatic rollback depends on bootloader support. For a pending image the application requests confirmation after 20 seconds once its service loop runs, Wi-Fi or setup AP is available, free heap exceeds 30,000 bytes and MQTT task allocation has no reported failure. It requests rollback if still pending after 120 seconds. This check does not verify sensor accuracy or broker connectivity.

On a spare board, verify first boot, wrong-password fallback, reconnection, settings after power loss, rejection of unauthorized LAN uploads, a cancelled transfer and two successful updates alternating slots. Check minimum free heap under sustained browser and MQTT traffic. If the application cannot boot, restore the backup or reflash by USB. A merged full-flash image overwrites settings. Host tests exercise simulated peripherals and cannot establish physical flash recovery or radio reliability.
