# Automatisierung der PS5 (Tests ohne Person an der Konsole)

Getestet am 13.12.2026 auf Firmware 13.60 (`fw=0x13600007`).

| Was | Werkzeug | Befehl |
|---|---|---|
| Spiel starten / beenden | `ngm-probe` (Port 9050) | `tools/ngm_probe.py <ip> cmd "launch PPSA38500"`, `cmd kill`, `cmd app` |
| Nach Absturz neu starten | `tools/ngm_watch.py` | `python tools/ngm_watch.py <ip>` (Log: `~/nextgenm-logs/watch.log`) |
| Controller bedienen | [PS5 DevLoop](https://github.com/griches/PS5_DevLoop) (Port 9112, GPL-3.0, eigenes Werkzeug) | `tools/ps5loop.py open`, `seq right cross wait:1000`, `close` |
| Screenshot | PS5 DevLoop | `tools/ps5loop.py shot` → `captures/shot-*.jpg` |

Einrichtung:

1. Payloads aus der CI holen: `gh run download <run> -D ~/nextgenm-payloads` (Artefakte `ps5-payloads`, `ps5-devloop`).
2. Probe ersetzen: `tools/ngm_probe.py <ip> cmd quit`, dann `deploy …/ngm-probe.elf`.
3. DevLoop laden: `tools/ngm_probe.py <ip> deploy …/ps5loop.elf`. Den PC-Teil von DevLoop gibt es
   als Klon auf demselben Commit (`118000a`), dort `.env` mit `PS5_HOST=<ip>` anlegen.

Hinweise:

- `ps5loop.py open` trennt den echten Controller, mit der PS-Taste kommt er zurück.
- `shot` hält 1,2 s lang Create gedrückt und löscht das Bild danach wieder aus der Galerie. Ohne HDR ist das Bild ein JPEG.
  Den Schritt zum Verkleinern mit ImageMagick (`magick`) überspringt man, wenn es nicht installiert ist; das Original bleibt dann erhalten.
- Geprüft: `launch PPSA38500` startet GTA VI (App-ID zurückgemeldet, Prozess läuft). Screenshot vom Home-Bildschirm funktioniert.
  Steuerung im Spiel ist noch nicht ausprobiert.
