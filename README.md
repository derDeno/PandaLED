<div align="center">
  <img width="150" alt="PandaLED" src="https://derdeno.github.io/PandaLED/img/logo.png" />
</div>

# PandaLED

PandaLED is an ESP32 lighting controller for Bambu Lab P1 and X1 printers.

[![Documentation](https://img.shields.io/badge/docs-PandaLED-blueviolet?style=for-the-badge)](https://derdeno.github.io/PandaLED/)
[![License](https://img.shields.io/badge/license-Noncommercial-blue?style=for-the-badge)](LICENSE)
[![GitHub issues](https://img.shields.io/github/issues/derDeno/PandaLED?style=for-the-badge)](https://github.com/derDeno/PandaLED/issues)

## V1.5 firmware and local WebUI

This ESP-IDF project targets the **ESP32-WROOM-32E-N8 on PandaLED V1.5**
with 8 MiB flash. It drives a WS2812B or SK6812 RGBW strip and either a signal tower or an
RGB+CCT strip. The German WebUI supports Wi-Fi provisioning, manual control,
profiles, hardware tests, signed OTA and automatic light rules based on
read-only local X1 Carbon status.
The [online guides](https://derdeno.github.io/PandaLED/) describe earlier firmware.

Check the physical revision before flashing. This build refuses detected
embedded PSRAM or a conflicting factory revision. With no revision record
it assumes V1.5. V1.6 and V1.7 use a different module and pinout.

The board reads the original 17-byte `serial|revision` record from eFuse
BLOCK3 on boot. **Info** displays the serial and prefills the manual check
when a record is present. With no record, the serial stays empty and the
hardware version comes from the V1.5 build. The MAC address belongs to the
Wi-Fi station interface. The serial check runs only when you select **Prüfen**.

| Connection | V1.5 GPIO | Default use |
| --- | --- | --- |
| SW3 | 5 | Active-low button |
| WLED (CN1) data | 18 | WS2812B RGB or SK6812 RGBW via SPI2 with DMA |
| CN2 R / G / B | 17 / 16 / 4 | Red / green / yellow tower segments |
| CN2 WW | 15 | Spare in the default tower profile |
| CN2 CW | 2 | Active tower buzzer, switched on/off only |
| CN2 VCC | — | Common positive supply |

On the bench-tested HY-3W-J-Z wiring, connect red to R, green to G,
yellow to B, gray to CW and black (COM) to VCC. Leave WW empty.
Confirm the common polarity for other units before using this mapping.

**Before powering up**, check the connector markings, supply, load and
[profile](src/profile.h). Use only one supply at a time. Disconnect DC for USB
flashing. CN2 needs DC power and switches compatible common-positive loads
to ground. The default profile drives R, B and G during the tower startup
sequence. Configure the load before connecting it. Change wiring with power off.

### Configure WLED (CN1)

Open **Einstellungen → Lichtprofil → WLED (CN1)**. Choose RGB for WS2812B
or RGBW for SK6812 RGBW. Match the color order to the strip. RGB and GRB
send three bytes per pixel. RGBW and GRBW put the white byte last.
The WebUI label WLED refers to the directly wired pixel output.

Use the color field to enter red, green and blue values from 0 to 255 or
six hexadecimal digits with an optional leading `#`. In RGBW mode the
independent white slider also ranges from 0 to 255. To use the white emitter
alone, set RGB to `#000000` and raise W. The same controls apply to the work
light and the startup animation. The brightness limit includes all four channels.
Under **Einstellungen → Test**, compare **RGB-Weiß** and **Weißkanal testen**.

The SPI encoder in [strip_wire.h](src/strip_wire.h) uses four clocks per
data bit. The high pulse for a one differs between
[WS2812B](https://cdn-shop.adafruit.com/datasheets/WS2812B.pdf) and
[SK6812 RGBW](https://cdn-shop.adafruit.com/product-files/2757/p2757_SK6812RGBW_REV01.pdf).
Check actual signal timing and channel order on the physical strip.

### Configure CN2

The same firmware supports both loads. Open **Einstellungen → Lichtprofil →
Analogausgang · CN2** and choose **Signalsäule** or **RGB+CCT-Streifen**.
Clear **Ausgang aktiv** to disable CN2. Select R, G, B, WW, CW or **Nicht
belegt** for each function. Assigning an occupied terminal swaps the two
assignments. Each mode retains its own map.

* **Signalsäule** assigns red, yellow, green and the optional buzzer. All
  signals are fully on or off. Only a timed beep can drive the buzzer.
* **RGB+CCT-Streifen** assigns red, green, blue, warm and cool white. The
  five scene levels (0–255) control the analog button scene. No tower
  animation or buzzer command is available in this mode.

Review the mapping and save. This clears both outputs, cancels running tests
and applies the profile without rebooting. The hardware cannot detect what
is attached. A buzzer left connected in strip mode could receive a steady
signal. Profile exports retain both maps. Version 3 adds the strip type
and white values. Earlier profiles default to RGB with their saved channel
order. Version 1 profiles with sound enabled use WW for the buzzer.
Version 4 adds nine event rules. Existing terminal assignments survive the
upgrade. Verify the buzzer terminal in the profile before enabling sound.

## Build and upload

Use PlatformIO Core 6.2 with the pinned Espressif platform and ESP-IDF 6.1.
The signed build targets ESP32 silicon revision 3.0 or newer. When moving
from the bench build, regenerate any old local `sdkconfig.pandaled-*` files
from `sdkconfig.defaults` to enable the matching OTA and bootloader settings.
Run these commands in the directory containing `platformio.ini`.

```sh
pio run -e pandaled-v1_5
```

To upload the firmware and open the serial monitor, run

```sh
pio run -e pandaled-v1_5 -t upload
pio device monitor -e pandaled-v1_5
```

Use the PlatformIO upload target for the first installation. It includes
the bootloader, partition table, OTA selection data and application.
If automatic download mode fails on V1.5, hold IO0 low during the reset
that starts the upload. Release IO0 before the final reset. SW3 uses GPIO5.

### Wi-Fi and administration

1. On first boot, read the device-specific `PandaLED-XXXXXX` SSID and WPA2
   key in the USB monitor at 115200 baud. Keep the key private.
2. Connect to this network. If the captive window stays closed, open
   [the setup page](http://192.168.4.1/). Choose **Neu einrichten** for a
   new connection or **Wiederherstellen** for a full backup. For a new
   connection, select or enter a 2.4 GHz network,
   test the connection and wait for an IP address. Set a separate admin
   password of at least four characters (up to 96 UTF-8 bytes) and save.
3. Join the target Wi-Fi network. Open the IP address or `pandaled.local`.
   If another device uses that name, PandaLED appends the last six hex
   digits of its Wi-Fi MAC, for example `pandaled-0537d4.local`. **Info →
   Netzwerk** shows the current Wi-Fi name, hostname, signal, IP and MAC.
   The setup network keeps its unique `PandaLED-XXXXXX` name. The controller
   serves HTTP on port 80. Use a trusted local network and keep the device
   off the public internet. Sign in once per browser and address. Use the same
   hostname each time. The IP address and `pandaled.local` have separate cookies.
   The browser keeps an HttpOnly cookie for one year, refreshed whenever the
   WebUI opens. Normal reboots and OTA updates preserve the pairing. PandaLED
   stores only the hashes of the eight most recent session tokens. **Abmelden**
   revokes the current browser session. Changing the password, completing setup,
   resetting Wi-Fi or restoring a backup revokes all sessions. The full backup
   export still requires the admin password.
4. To change networks, use **Einstellungen → WLAN** and note the setup key.
   Holding SW3 for ten seconds also opens setup, including for password
   recovery. The existing network and login remain in place until the new
   configuration is confirmed. After ten minutes or a restart the temporary
   portal closes. First-time setup stays open. Lost Wi-Fi triggers reconnects.
5. **Einstellungen** lists **Neustart** and **Abmelden** below the settings
   pages. Change the admin password under **Sicherheit**.
   **Einstellungen → Gerät** can clear the network and login, or reset all
   PandaLED settings. A factory reset generates a new setup key on USB.
   These actions affect the new firmware namespace. They do not wipe legacy
   storage or change eFuses.

### X1 Carbon status

Keep the X1C connected to Bambu Cloud. In **Einstellungen → Drucker** enter
its private IPv4 address, printer serial number and eight-character LAN access
code. Use a trusted network for setup because PandaLED serves its UI over HTTP.
Select **Speichern und verbinden**. Check **Statusabo**, the report count
and age, then open and close the door and check the reported position.
Compare preparation, printing, pause, progress and completion with the X1C
display. The phase is inferred from state, stage and layer. Unknown fields may
remain blank until the printer reports them. The firmware sends no status
request or printer commands.

The client uses MQTT 3.1.1 over TLS on port 8883, username `bblp` and
one subscription to `device/<serial>/report`. The printer must present
a certificate signed by a bundled BBL root with the serial as its TLS name.
The offline ESP-IDF configuration does not check certificate dates.
See the [TLS notes and root certificates](https://github.com/Doridian/OpenBambuAPI/blob/main/tls.md)
and [local protocol notes](https://github.com/Doridian/OpenBambuAPI/blob/main/mqtt.md).
Check IP and serial on certificate errors. Correct the LAN code after a login
failure and save again. Network failures retry with increasing delays.
The status becomes stale after 30 seconds without a relevant report.
Each connection starts fresh. Messages over 24 KiB invalidate the snapshot.
Disabling reception keeps the pairing. **Drucker entfernen** clears it.

### Event lighting

Open **Einstellungen → Ereignisse** and select an event. Configure WLED
and the analog load separately. Switch between events to edit multiple
rules, then choose **Alle Regeln speichern**. Rules are included in both
the light profile and full backup. On upgrade the defaults are enabled.

| Event | WLED | Tower |
| --- | --- | --- |
| Preparation | White 30% | Yellow |
| Printing | White 50% outside scan protection | Green |
| Pause | White | Yellow |
| Intervention | Blinking amber | Blinking yellow, one pulse |
| Error | Blinking red | Red, one pulse |
| Cancellation | Off for 5 s | Off for 5 s |
| Success | Green for 120 s | Blinking green for 30 s |
| Door open | White | Ignore |
| Door closed | Resume underlying rule | Ignore |

Error and intervention have priority over door lighting. Door lighting
overrides the ordinary job scene without extending its timer. Ignore lets
lower rules apply. Off suppresses them. Blink times apply to each half
cycle. A duration of zero follows the phase. Success, cancellation and
door closing use a finite duration. Old completion reports on reconnect
do not retrigger effects. The tower buzzer only pulses on new alerts.

The preparation rule runs from job start through bed and nozzle heating,
nozzle cleaning, homing and leveling. A running job at layer zero stays
in preparation even at stage zero. The first valid positive layer starts
the print rule. Later heating and tool changes keep the print rule active.

**First-layer protection** is independent of the light rules while printer
reception is enabled. PandaLED blanks the entire WLED frame throughout
layer one and during stage 10. Release
requires a later layer and a fresh report at least three seconds after
the last protected report, or the end of the job. The analog output
continues normally. Manual controls, tests and animations cannot bypass
the frame check. Missing or stale status blocks WLED until valid status
returns. At startup the strip animation can wait up to 15 seconds for an
idle printer with a closed door. The tower animation starts independently.
The first observed print had inspection disabled. Verify optical timing
with inspection enabled before relying on MQTT for scan protection.

### Full configuration backups

Open **Einstellungen → Datensicherung** and confirm your current admin
password to download a JSON file. It includes the saved light profile,
button and startup settings, Wi-Fi and printer credentials and the salted admin password
verifier. The setup AP key, hardware identity, signing keys, sessions, logs
and browser-specific theme stay local. To share lighting settings alone,
use the separate export in **Lichtprofil**.

File encryption is enabled by default. Use at least four characters and
keep the backup password separately.
Disabling encryption exposes the Wi-Fi password and LAN access code in the file. Use a
trusted network for both operations. The board serves HTTP and the browser
encrypts and decrypts files locally, so file encryption does not secure the
network connection.

To restore, select the JSON file, unlock it if prompted and review the
terminal mapping before confirming. Only restore trusted files. In settings
you may keep your current Wi-Fi. In setup you can enter another network
and the board must connect successfully before saving. If the captive
window blocks file selection, open [setup](http://192.168.4.1/) in the
system browser. After restart use the admin password from the saved setup.

The version 1 file wraps either a v1 configuration without a printer or a
v2 configuration with the printer IP, serial, code and enabled flag.
Restoring an older backup removes any current printer pairing.
Unsupported versions are rejected. The encrypted format uses AES-256-GCM,
a fresh 12-byte IV and PBKDF2-HMAC-SHA256 with a random 16-byte salt and
600,000 iterations. The checked-in [browser bundle](web/noble.js) includes
the MIT licenses for [noble-ciphers](https://github.com/paulmillr/noble-ciphers)
and [noble-hashes](https://github.com/paulmillr/noble-hashes). Only dependency
updates require running `python tools/bundle_crypto.py` with Node.js and npm.

### Signed OTA

`pack.py` embeds the compressed files from `web/` and signs the app using
Espressif's RSA signature format. By default the first local build creates
`PandaLED/keys/ota-v15.pem` under `%LOCALAPPDATA%` or `~/.local/share`.
Keep a secure copy of this private file outside the repository. Set
`PANDALED_SIGNING_KEY` to an existing private key path to build on another
machine. Use the same key for the initial USB installation and future builds.
An independent build with its own key cannot update that installation over Wi-Fi.
The firmware enables software verification on update and leaves hardware
secure boot and flash encryption unchanged.

Choose **Einstellungen → Firmware-Update**. Upload only
`.pio/build/pandaled-v1_5/firmware.bin` for either load. The board checks
the project and revision, stops the outputs, writes the inactive slot and verifies the
image before selecting it. Leave power connected. After reboot, local startup
and the network services must succeed before the new image is confirmed.
No printer, router response or internet connection is required to confirm it.
See [ESP-IDF OTA](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/system/ota.html)
and [signed app verification](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/security/secure-boot-v2.html#signed-app-verification-without-hardware-secure-boot).

## Bench checks

1. Start with the outputs disconnected. Confirm the V1.5 startup log and
   selected mode at 115200 baud. Check the actual pin levels during reset.
2. Set the actual pixel count and order in **Einstellungen → Lichtprofil**.
   With power off, connect a suitable strip.
   Defaults are 79 GRB pixels and a 500 mA **estimated strip** budget.
   The limiter assumes 1 mA per idle pixel plus 20 mA per full color channel.
   It can dim a requested 50% white substantially. It cannot measure current
   or protect the analog outputs. Verify power and temperature under load.
3. Expect a blue comet for 1.2 seconds. Press and release SW3 to toggle
   white light. Hold for three seconds and release to restart the board.
   A press held through boot must be released before a new press registers.
4. With a compatible tower, expect red, yellow, then green for 300 ms each,
   separated by 100 ms off. A short press interrupts only the strip effect.
   RGB+CCT mode leaves CN2 off until commanded and uses 5 kHz PWM.
5. The startup sequence leaves the buzzer off. With a tower lamp lit,
   send `beep` and check for one short sound with no change to the lamp.
   Verify that `off` clears all outputs.

Use **Einstellungen → Test** to preview lights and pulses. The page shows
the requested terminal levels and SW3 actions. Each test expires after
20 seconds. **Alles aus** cancels the test immediately. **Übersicht** shows
the current printer and output states. It only allows switching outputs off.
Stopping one output preserves the remaining test time on the other.
**Protokoll** polls recent events.

Use **Einstellungen → Lichtprofil** to export or preview and import a
versioned JSON profile. It excludes credentials and board identity.
Set the short and long press actions in the profile to disable a gesture, toggle
either output or both, or switch everything off. Restart is long-press only.
Adjust the color, brightness, physical terminal mappings and animation times
on the same page. Set either animation duration to zero to disable it.
Select **Nicht belegt** for **Summer** to disable sound. The defaults
are 120 ms per beep and 150 ms between beeps. A running sequence rejects
new triggers until it ends or is cancelled.

### Serial commands

Send one line per command at 115200 baud. Changes last until restart.
All color and PWM components are decimal values from 0 to 255.

| Command | Effect |
| --- | --- |
| `boot` | Replay both enabled animations, then return to idle |
| `boot strip`, `boot tower` | Preview one start animation |
| `strip off` | Clear the digital output |
| `toggle` | Toggle the digital light using its most recent settings |
| `light 255 180 90 25` | Set RGB and requested brightness (1–100 percent) and turn on |
| `lightw 0 0 0 255 10` | In RGBW mode, set R G B W and brightness. This example uses only white at 10 percent. |
| `tower red`, `tower yellow`, `tower green` | Select one tower segment |
| `beep`, `beep 1`, `beep 2`, `beep 3` | Play one to three short pulses in tower mode |
| `beep off` | Cancel sound only, preserving both lights |
| `pwm 0 0 0 32 16` | Set R, G, B, warm white and cool white in RGB+CCT mode |
| `analog off` | Clear CN2 including the buzzer while leaving CN1 alone |
| `off` | Cancel all animations and sound and clear all outputs |

### Host tests

Run the stock profile tests with a C++17 compiler and assertions enabled.

```sh
c++ -std=c++17 -Wall -Wextra -Werror -Isrc tests/lighting_test.cpp -o lighting_test
./lighting_test
```

The tests simulate button bounce, press timing, boot sequences, current
limiting, channel selection and serial input. After building, run the profile
and captive DNS tests against the same managed cJSON dependency.

```sh
JSON=managed_components/espressif__cjson/cJSON
cc -c "$JSON/cJSON.c" -o .pio/cJSON.o
c++ -std=c++17 -Isrc -I"$JSON" tests/settings_test.cpp .pio/cJSON.o -o .pio/settings_test
.pio/settings_test
c++ -std=c++17 -Isrc -Imanaged_components/bblanchon__arduinojson/src tests/printer_test.cpp -o .pio/printer_test
.pio/printer_test
python tests/check_images.py
node tests/backup_test.cjs
```

## Development

PandaBoards publishes firmware changes to `dev`. Only pull requests from this
repository's `dev` branch go into `main`. The `gh-pages` branch contains the
generated documentation. Please use [issues](https://github.com/derDeno/PandaLED/issues)
for bug reports and feature requests.
