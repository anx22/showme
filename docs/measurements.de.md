# Messbericht zu Show Me 0.1.0

[English](measurements.md)

Gemessen am 24. Dezember 2026 mit dem Release-Build auf einem Rechner: Ryzen 5 5600X, 32 GB RAM, RTX 4080, Windows 11 Pro (Build 26300), 4K-Bildschirm mit 150 %. Während der Messungen lief viel andere Arbeit, die CPU war oft voll ausgelastet. Messungen auf einem ruhigen Rechner und auf anderer Hardware fehlen.

## Eigenverbrauch

| | Ziel | Gemessen | Einstufung |
|---|---|---|---|
| CPU im Tray, Mittel über 60 Minuten | unter 0,1 % der Gesamtleistung | 0,015 % | erreicht |
| Privater Arbeitssatz im Tray | unter 15 MB, möglichst unter 5 MB | im Mittel 2,0 MB, höchstens 4,0 MB | erreicht, auch das strengere Ziel |
| GPU im Tray | praktisch 0 % | Windows führt für den Prozess keine GPU-Einheit | erreicht |
| Schreibzugriffe im Tray | keine laufenden | 0 Byte | erreicht |
| Handles und GDI-Objekte im Langzeitlauf | kein Anstieg | Handles 185 bis 195, am Ende 190; GDI durchgehend 7 | erreicht |

Der Langzeitlauf maß den Stand vor der englischen Oberfläche und der CPU-Temperatur. Ein Kontrolllauf über 15 Minuten mit der veröffentlichten Datei ergab 0,013 % CPU und 2,3 MB, höchstens 2,4 MB. In den Langzeitlauf fiel zwischen Minute 18 und 20 ein Test des Temperaturdienstes.

Mit offenem Fenster sind es 0,2 bis 0,3 % CPU und 12 bis 15 MB. Dazu kommt der Hilfsprozess für NVIDIA-Werte mit 0,03 % CPU und 20 MB. Hauptprogramm und Hilfsprozess zusammen liegen damit über 15 MB. Das Ziel gilt für den Tray-Betrieb, in dem der Hilfsprozess nicht läuft. Eine Ausnahme sind 20 Sekunden, wenn eine Drosselung der GPU belegt werden soll, und die Einstellung, NVIDIA-Werte dauerhaft zu lesen.

Die CPU-Temperatur ist eine Zusatzfunktion und ab Werk aus. Eingeschaltet läuft dafür ein kleiner Windows-Dienst:

| Temperaturdienst | Privater Arbeitssatz | CPU-Zeit |
|---|---|---|
| 25 s Ruhe | 1,1 MB | kein messbarer Zuwachs, Windows zählt in Schritten von rund 16 ms |
| 25 s Lesen | 1,1 MB | kein messbarer Zuwachs |

## Genauigkeit

Verglichen wurde sekundenweise mit den Leistungsindikatoren von Windows, aus denen auch der Task-Manager schöpft, und mit `nvidia-smi`.

| Wert | Show Me | Vergleich | Bemerkung |
|---|---|---|---|
| CPU-Last | 99,99 % | 99,99 % | größte Abweichung 0,13 Punkte, nur unter Volllast verglichen |
| CPU-Takt, Anteil vom Basistakt | 113,7 % | 113,5 % | |
| RAM | 58,12 % | 58,12 % | |
| Speicherzusage | 56,33 % | 56,39 % | |
| VRAM | 4,06 GiB | 4,06 GiB | |
| GPU 3D | 29,8 % | 29,2 % | einzelne Sekunden weichen stark ab, weil die Messfenster versetzt sind |
| NVMe-Laufwerk bei etwa 3 GB/s Lesen | 1.205 MB/s | 1.176 MB/s | Mittel über 23 Sekunden, davon 10 mit Leselast |
| GPU-Leistung | 34,8 W | 39,7 W | nicht zeitgleich abgelesen, daher kein Beleg für die Genauigkeit |

Ein Test mit CUDA-Last hat gezeigt: Der NVIDIA-Treiber führt sie auf diesem Rechner unter „3D“ und nicht getrennt. Die Anzeige sagt das dazu.

## Geprüft

- 217 automatische Prüfungen für Verlauf, Formatierung, Einstellungen, Diagnose und Tray-Symbole, ohne Fehler
- Erster Start mit Hinweis, stiller zweiter Start und Sprachwechsel am laufenden Programm
- Alle Seiten, Tastatur, Pause, zweiter Start, Beenden, Autostart und Kontextmenü am laufenden Programm
- 95-mal öffnen und schließen ohne fortlaufenden Speicheranstieg
- Alle Befundtexte passen auf Deutsch und Englisch in ihre Zeilen
- Bedienungshilfen: Namen, Werte und Schalter sind über die Windows-Schnittstelle lesbar und bedienbar
- Darstellung bei 100, 125, 150, 175, 200 und 250 % sowie Tray-Symbole von 16 bis 40 Pixeln, hell und dunkel, an gerenderten Bildern mit Beispielwerten
- CPU-Temperatur mit echtem Treiber: Einrichten, 25 Messwerte von 72,6 bis 75,4 °C und Entfernen ohne Reste
- Der Release-Build ergibt in drei verschiedenen Ordnern dieselbe Datei

## Offen

- Echter Standby, Explorer-Neustart und Adapterwechsel. Bisher wurden nur die Nachrichten nachgestellt, die Windows dabei schickt.
- Gezielte Dauerlast mit Rendering, Videoschnitt und Netzwerk
- Helles Design und Skalierungswechsel am laufenden Programm
- Vergleich mit HWiNFO und GPU-Z
- Laufzeit über mehrere Tage
- Die Meldung eines kritischen Befunds im Windows-Benachrichtigungsbereich
- Ob der Hilfsprozess bei offenem Fenster eine schlafende GPU weckt
- CPU-Temperatur: der Schalter im laufenden Fenster, ein Windows-Neustart mit eingerichtetem Dienst, andere Ryzen-Generationen und der Vergleich mit einem zweiten Messprogramm

## Selbst nachmessen

```powershell
./build.ps1
python tools/longrun.py 60 verbrauch.csv
./build/Release/showme_probe.exe watch 30
```
