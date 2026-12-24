---
name: verify
description: Show Me bauen, am laufenden Programm prüfen und zu brechen versuchen. Nach jeder Änderung am Verhalten ausführen.
---

# Show Me prüfen

1. Läuft Show Me noch, zuerst beenden, sonst ist die EXE gesperrt: `build\Release\ShowMe.exe --exit`
2. Bauen und Tests: `./build.ps1`
3. Bilder aller Ansichten, auch hell und mit Befunden: `build\Release\showme_preview.exe <Ordner> 150`. Die Werte darin sind Beispielwerte. `--texts` und `--layout` melden Texte, die nicht passen oder sich überdecken, in beiden Sprachen.
4. Am laufenden Programm mit `tools/window.py`: `cmd(1)` öffnet, `cmd(2)` Einstellungen, `cmd(4)` Pause, `cmd(5)` beendet, `click(x, y)` in DIP, `key(code)`, `shot(datei)` nimmt nur das eigene Fenster auf, `stat()` liefert den Verbrauch. Umlaute in der Ausgabe brauchen `PYTHONUTF8=1`.
5. Zu brechen versuchen: 20-mal schnell öffnen und schließen, `TaskbarCreated` senden, Pause, zweiter Start, Esc auf jeder Seite.
6. Messwerte: `showme_probe info`, `watch <Sekunden>` und `cost <Durchgänge>` neben den Windows-Leistungsindikatoren.
7. Verbrauch: `python tools/longrun.py 60 <Datei.csv>`

Gut zu wissen
- Das Fenster schließt sich, sobald ein anderes Programm den Fokus nimmt. Eine Aufnahme kann deshalb leer bleiben; dann wiederholen.
- Echte Aufnahmen zeigen Prozessnamen. Vor dem Veröffentlichen ansehen.
- Standby, Explorer-Neustart, Adapterwechsel und Volllast unterbrechen die Arbeit am Rechner. Vorher Zeitpunkt klären.
