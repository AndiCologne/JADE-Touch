#!/bin/bash
# Build JADE Touch with arduino-cli (setup: see the wiki page "Installation").
#   ./build.sh            compile into build/
#   ./build.sh ota        compile and update over WLAN (HOST=jade-touch.local, password from JADE_Touch/secrets.h)
#   ./build.sh usb        compile and upload over USB (PORT=/dev/ttyACM0, on a Mac /dev/cu.usbmodem...)
set -e
cd "$(dirname "$0")"
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi"
CORE=3.3.13
if [ ! -f JADE_Touch/secrets.h ]; then
  echo "Hinweis: JADE_Touch/secrets.h fehlt, die Firmware hat dann KEIN Passwort für Updates per WLAN." >&2
  [ "$1" = ota ] && { echo "Abbruch: ohne secrets.h würde ein OTA-Update den Passwortschutz entfernen." >&2; exit 1; }
fi
arduino-cli compile --fqbn "$FQBN" --output-dir build JADE_Touch
case "$1" in
  ota)
    PW=$(sed -n 's/.*OTA_PASSWORD "\(.*\)".*/\1/p' JADE_Touch/secrets.h)
    DATA=$(arduino-cli config get directories.data)  # ~/.arduino15 (Linux), ~/Library/Arduino15 (Mac)
    python3 "$DATA/packages/esp32/hardware/esp32/$CORE/tools/espota.py" -i "${HOST:-jade-touch.local}" -a "$PW" -f build/JADE_Touch.ino.bin ;;
  usb)
    arduino-cli upload --fqbn "$FQBN" -p "${PORT:-/dev/ttyACM0}" --input-dir build JADE_Touch ;;
esac
