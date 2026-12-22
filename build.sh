#!/bin/bash
# Build JADE Touch with arduino-cli (setup: see the wiki page "Installation").
#   ./build.sh            compile into build/
#   ./build.sh ota        compile, restart the display, update over WLAN (HOST=jade-touch.local, password from
#                         JADE_Touch/secrets.h, NORESTART=1 skips the restart)
#   ./build.sh usb        compile and upload over USB (PORT=/dev/ttyACM0, on a Mac /dev/cu.usbmodem...)
set -e
cd "$(dirname "$0")"
# Restart the display before an update over WLAN: after hours of running, internal RAM is fragmented and espota
# breaks off ("Broken pipe"); right after a restart there is enough. Then wait until it answers again.
dev_up() { curl -s -m 8 "http://$1/api/state" | sed -n 's/.*"up":\([0-9]*\).*/\1/p'; }  # uptime in seconds
wait_back() {  # host, uptime measured at $SECONDS = $3: until the display answers with a smaller uptime than it
  for _ in $(seq 1 120); do  # would have without a restart, i.e. it has restarted
    sleep 1
    U=$(dev_up "$1")
    [ -n "$U" ] && [ "$U" -lt $(($2 + SECONDS - $3)) ] && return 0
  done
  return 1
}
restart_first() {
  [ -n "$NORESTART" ] && return 0
  local up t0=$SECONDS; up=$(dev_up "$1")
  if [ -z "$up" ]; then echo "Hinweis: $1 antwortet nicht, Update ohne vorherigen Neustart." >&2; return 0; fi
  echo "Neustart vor dem Update (läuft seit $up s) ..."
  curl -s -m 5 -X POST "http://$1/api/restart" >/dev/null || true
  wait_back "$1" "$up" "$t0" || { echo "Abbruch: $1 ist nach dem Neustart nicht wieder erreichbar." >&2; exit 1; }
}  # no extra wait: a few seconds later the first downloads take the memory again
version() { curl -s -m 8 "http://$1/api/state" | sed -n 's/.*"ver":"\([^"]*\)".*/\1/p'; }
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
    H="${HOST:-jade-touch.local}"
    # the IPv4 address once: curl on the Mac does not always reach .local names, espota and Python do
    # (mDNS sometimes does not answer: a few tries, then the address of the last update, kept in build/.host)
    N="$H"; H=""
    for _ in 1 2 3 4 5; do
      H=$(python3 -c "import socket,sys; print(socket.gethostbyname(sys.argv[1]))" "$N" 2>/dev/null) && break
      sleep 2
    done
    [ -z "$H" ] && [ -z "$HOST" ] && [ -f build/.host ] && H=$(cat build/.host) && echo "Hinweis: $N nicht gefunden, nehme $H vom letzten Update." >&2
    [ -z "$H" ] && { echo "Abbruch: $N nicht gefunden (HOST=<IP-Adresse> ./build.sh ota)." >&2; exit 1; }
    echo "$H" > build/.host
    echo "Display: $H"
    ota_try() { restart_first "$H"; up=$(dev_up "$H"); up=${up:-999999}; t0=$SECONDS; python3 "$DATA/packages/esp32/hardware/esp32/$CORE/tools/espota.py" -i "$H" -a "$PW" -f build/JADE_Touch.ino.bin; }
    ota_try || { echo "Upload abgebrochen, zweiter Versuch nach erneutem Neustart ..."; ota_try; }
    echo "Warte auf den Neustart ..."
    wait_back "$H" "$up" "$t0" && echo "Läuft: $(version "$H")" || echo "Hinweis: $H meldet sich noch nicht." >&2 ;;
  usb)
    arduino-cli upload --fqbn "$FQBN" -p "${PORT:-/dev/ttyACM0}" --input-dir build JADE_Touch ;;
esac
