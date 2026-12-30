# Sunrail on Windows

All four profiles build in VS Code. The optional backup utility targets the **classic ESP32** and **ESP32-C6**. Keep the Heltec V3 disconnected while using that utility.

## Save the existing ESP32 first

A full SPI flash image includes the bootloader, partition table, OTA slots, nonvolatile settings and any on-flash filesystem. It can contain passwords, tokens and keys. Protect the whole backup directory like a password vault. It does not recover the editable sketch or include eFuses, factory identity, RAM or external storage. Plan on recovery to that same board. A different ESP32 may have a different identity, flash geometry or hardware configuration.

1. Install Python 3.12 for Windows with pip and the Python launcher. Extract this ZIP to a local folder. You can run the backup without installing VS Code. The first run installs esptool 5.7.0 into an isolated environment under %LOCALAPPDATA%/Sunrail. An internet connection is needed for setup.
2. Allow downtime. Resetting the ESP32 interrupts its firmware and can change its outputs. Put the equipment in a safe state. Power down and isolate field wiring including BMS, Victron, outputs and external supplies. Use a data-capable USB cable with the board powered by USB alone. Close serial terminals.
3. Run **Backup-ESP32.cmd**. Check the COM port in Device Manager, enter it explicitly, then type **BACKUP**. The utility loads a temporary RAM stub, detects capacity and reads the full SPI flash twice during one session. It has no flash erase, write, restore or eFuse programming step. It requests a reset back to normal operation at the end.
4. Wait for **BACKUP VERIFIED**. Check the expected board and size. For a 4 MiB WROOM, each pass is 4,194,304 bytes starting at zero. For a C6-WROOM-1-N8, each pass is 8,388,608 bytes starting at zero. The result is one verified full-flash.bin, backup.json and SHA256SUMS in a new timestamped folder under **%USERPROFILE%/Sunrail-Backups**. Check the device resumed operation. Keep a second private copy on encrypted storage. Never commit it to Git or send it with a bug report.
5. Stop on a warning about capacity or layout. A match proves repeatable data and a verified file, not a bootable recovery. Keep the original hardware intact if you lack a tested restore procedure.

If connection fails, close serial monitors, confirm the port and cable, then run **Backup-ESP32.cmd slow** from Command Prompt for 115200 baud. For boards without automatic boot entry, hold BOOT while tapping EN at the connection prompt and release BOOT once connected. If needed, press EN afterward. The utility refuses other chip families, unknown capacities, secure download mode, flash encryption and Secure Boot. Do not change security settings to get a backup.

To check a saved backup later, open PowerShell in the Sunrail directory. Substitute your actual folder name.

```powershell
py -3 .\backup\esp32backup.py --verify "$HOME\Sunrail-Backups\ESP32-REPLACE-ME"
```

The offline check runs without a connected board. To test the utility itself with simulated devices after setup, run the following command.

```powershell
& "$env:LOCALAPPDATA\Sunrail\readback-5.7.0\Scripts\python.exe" .\backup\test_backup.py
```

## Open a Git working copy

In a fresh PowerShell directory with Git for Windows installed, run

```powershell
git clone --branch feature/unified-platformio https://github.com/Dustpan95/Sunrail.git
cd Sunrail
code .
```

Alternatively, extract the ZIP and open the **Sunrail** folder with **File → Open Folder**. Only the Git clone has history and can pull changes. For subsequent updates save your edits, check `git status` and use `git pull --ff-only` on the feature branch. If the branches diverge, review them before integrating.

Install the [PlatformIO IDE extension](https://marketplace.visualstudio.com/items?itemName=platformio.platformio-ide). Open the folder with platformio.ini and wait for PlatformIO Core. **Ctrl+Shift+B** opens the profile picker. The custom task uses the Python launcher (`py -3`). With just PlatformIO, use **Project Tasks → environment → General → Build**. You do not need to connect a board. For the displayless C6-WROOM-1-N8, choose **esp32-c6-victron** or run `pio run -e esp32-c6-victron` in the PlatformIO terminal. See the [C6 quick start](README.md#esp32-c6-wroom-1-n8-quick-start). The default upload target is still the original ESP32. The build picker does not set an upload target. Use **Project Tasks → esp32-c6-victron → General → Upload** for that board.

**Terminal → Run Task** has both Windows backup speeds. Upload writes flash immediately and never calls the backup task automatically. Check the selected environment and port first.

For assisted edits install [Codex by OpenAI](https://marketplace.visualstudio.com/items?itemName=openai.chatgpt) and sign in with ChatGPT. Open its panel inside the cloned folder. GitHub authentication is separate. A useful first instruction is

> Read README.md and VERIFICATION.md. Check my Git branch and working tree. Build all four Sunrail environments and report image size and OTA space. Do not upload, flash, commit, push or access serial ports.
