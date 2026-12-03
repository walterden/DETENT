# PlatformIO pre-build script: optionally bakes the home WiFi credentials into the firmware so the
# device joins the network on first boot instead of opening its configuration access point.
#
# Usage (the values are read from the environment, never stored in the repository):
#   export SHIFTR_WIFI_SSID=... SHIFTR_WIFI_PASSWORD=...
#   pio run -e esp32dev -t upload
#
# Only applied while the device has no WiFi configured yet; afterwards the web interface wins.
import os

Import("env")

ssid = os.environ.get("SHIFTR_WIFI_SSID", "")
password = os.environ.get("SHIFTR_WIFI_PASSWORD", "")

if ssid and password:
    env.Append(CPPDEFINES=[
        ("SHIFTR_WIFI_SSID", env.StringifyMacro(ssid)),
        ("SHIFTR_WIFI_PASSWORD", env.StringifyMacro(password)),
    ])
    print("SHIFTR: presetting WiFi credentials for SSID '%s'" % ssid)
