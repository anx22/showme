<img src="site/assets/icon.svg" alt="" width="96" height="96">

# Show Me

**Sieh, was deine Workstation ausbremst.** Show Me ist ein nativer Systemmonitor für die Traybar von Windows 11 und zeigt CPU, GPU, VRAM, PCIe, Laufwerke und Netzwerk. Gemacht ist er für 3D, Rendering und Videoschnitt: Alle Ressourcen liegen auf einer Zeitachse, und der Engpass wird benannt.

[Projektseite](https://anx22.github.io/showme/de/) · [Funktionsweise (Englisch)](docs/how-it-works.md) · [Leitfaden zu Engpässen](docs/bottlenecks.de.md) · [English](README.md)

> [!IMPORTANT]
> Das vollständige Programm liegt in diesem Repository, und du kannst es [selbst bauen](#selbst-bauen). Einen Download gibt es noch nicht. Über **Watch → Custom → Releases** erfährst du von der ersten Veröffentlichung.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/quick-view-de-dark.png">
  <img src="docs/images/quick-view-de-light.png" alt="Quick View mit VRAM, GPU, PCIe, RAM, CPU, Laufwerk und Netz. Die Diagnose lautet: CPU voll ausgelastet, kein Engpass." width="480">
</picture>

*Die Quick View während einer Aufgabe in der Unreal Engine: echte Messwerte, gezeichnet vom Code des Programms.*

## Warum noch ein Systemmonitor?

Eine GPU bei 58 % sagt wenig aus. Vielleicht wartet sie auf einen CPU-Kern, auf Daten vom Laufwerk oder auf Texturen, die nicht mehr in den VRAM passen. Welcher Fall vorliegt, erkennt man erst, wenn man weiß, was sich zuerst verändert hat.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="site/assets/illustration-de-dark.png">
  <img src="site/assets/illustration-de-light.png" alt="Sechs Ressourcen auf einer Zeitachse: Der VRAM erreicht 98 %, in derselben Sekunde steigt der PCIe-Verkehr und die GPU-Last fällt. VRAM ist als Ursache markiert.">
</picture>

*Illustration mit Beispielkurven, kein Screenshot.*

Um diese Frage herum ist Show Me gebaut. Alle Ressourcen teilen dieselben 60 Sekunden, und eine regelbasierte Diagnose sucht nach bekannten Mustern:

| Was passiert | Was Show Me daraus schließt |
|---|---|
| GPU bei 99 %, stabiler Takt | Gesunde Volllast, keine Meldung |
| GPU bei 35 %, ein CPU-Kern bei 100 % | Mögliches CPU-Limit |
| VRAM fast voll, Transfers nehmen zu | Möglicher VRAM-Engpass |
| Laufwerk 100 % aktiv, wenig Durchsatz, hohe Latenz | I/O-Engpass |
| Takt sinkt, Treiber bestätigt Thermal-Limit | Thermische Drosselung |
| Transferrate nahe der Anschlussbandbreite | Leitung ausgelastet, keine Meldung |

Ursachen, Symptome und Vermutungen bleiben getrennt. Reicht die Evidenz nicht aus, gibt es keine Diagnose.

## Was gemessen wird

| Ressource | Messwerte |
|---|---|
| CPU | Gesamtlast, stärkster Kern, Takt und effektiver Takt, Leistungsaufnahme. Bei AMD Ryzen auch die Temperatur, als [Zusatzfunktion](#cpu-temperatur) |
| GPU | 3D, Compute/CUDA, Copy, Video-Encode und Video-Decode getrennt; Temperatur, Leistung. Bei NVIDIA-Karten auch Takt und aktive Limits |
| VRAM und PCIe | Belegter und vorhandener Speicher. Bei NVIDIA-Karten auch Generation, Breite und Durchsatz der Verbindung |
| Arbeitsspeicher | Belegt, verfügbar, Commit-Auslastung und Commit-Limit, Hard Page Faults |
| Laufwerke | Lese- und Schreibrate je physischem Laufwerk, aktive Zeit, IOPS, Latenz, Warteschlange. Bei SSDs auch Temperatur, Verschleiß und kritische Warnungen |
| Netzwerk | Download und Upload je Adapter im Verhältnis zur Linkgeschwindigkeit oder zum eigenen Anschluss. VPN-Verkehr zählt nicht doppelt |
| Prozesse | Größte Verbraucher je Ressource, bei Bedarf ermittelt |

Liefert Windows oder der Treiber einen Messwert nicht, erscheint er als nicht verfügbar und nie als Null.

## Drei Ebenen

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/tray-dark.png">
  <img src="docs/images/tray-light.png" alt="Tray-Icons für CPU, GPU, VRAM, RAM, PCIe, Laufwerk und Netz" width="168">
</picture>

- **Tray-Icon:** zeigt, welche Ressource am stärksten belastet ist, wie hoch die Last liegt und ob etwas nicht stimmt.
- **Quick View:** Ein Linksklick öffnet alle Ressourcen nebeneinander, mit den letzten 60 Sekunden und der Diagnose in Worten.
- **Detailansicht:** Ein Klick auf eine Ressource zeigt ihre einzelnen Einheiten, Grenzen und größten Prozesse, wahlweise über 60 Sekunden oder 10 Minuten.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/gpu-de-dark.png">
  <img src="docs/images/gpu-de-light.png" alt="Detailansicht der GPU mit Lastverlauf, VRAM-Belegung nach Prozess, PCIe-Verkehr, Einheiten, Leistung und Temperatur" width="760">
</picture>

In den Einstellungen wählst du App-Icon, weitere Tray-Symbole, Autostart, Meldungen, Sprache (Deutsch oder Englisch) und die Schwellen für VRAM, Commit und GPU-Temperatur.

## CPU-Temperatur

Prozessoren verraten ihre Temperatur nur einem Kernel-Treiber. Show Me liefert keinen mit, deshalb ist dieser Wert ab Werk aus. Ist [PawnIO](https://pawnio.eu) schon installiert, etwa durch FanControl oder LibreHardwareMonitor, lässt er sich in den Einstellungen einschalten. Das geht mit AMD Ryzen; Intel-Prozessoren werden noch nicht unterstützt.

- Beim Einschalten fragt Windows einmal nach Adminrechten und richtet einen kleinen Dienst ein. Show Me selbst läuft weiter ohne.
- Der Dienst liest nur diesen einen Wert, nur solange das Fenster von Show Me offen ist, und nimmt keine Befehle anderer Programme an.
- Beim Ausschalten fragt Windows noch einmal, danach sind Dienst und Ordner vollständig entfernt. Bitte ausschalten, bevor du Show Me löschst.

## Eigenverbrauch

Das sind Zielwerte für den Betrieb in der Traybar. Die Messwerte stammen später aus dem Testbericht des Release-Builds.

| | Ziel | Gemessen |
|---|---|---|
| CPU im Durchschnitt | unter 0,1 % der Gesamtkapazität | noch nicht gemessen |
| Private Working Set | unter 15 MB, möglichst unter 5 MB | noch nicht gemessen |
| GPU | praktisch 0 % | noch nicht gemessen |
| Schreibzugriffe | keine kontinuierlichen | noch nicht gemessen |

## Grundsätze

- C++23 auf Win32, Direct2D und DirectWrite. Kein Electron, kein WebView, kein .NET.
- Eine portable EXE ohne Installer. NVIDIAs Bibliothek NVML belegt allein rund 19 MB und läuft deshalb nur bei Bedarf in einem kurzlebigen Hilfsprozess.
- Keine Telemetrie, keine Cloud, kein Konto.
- Kein eigener Kernel-Treiber. Messwerte, die einen bräuchten, erscheinen als nicht verfügbar. Für die CPU-Temperatur kann ein schon vorhandener PawnIO-Treiber genutzt werden.

## Selbst bauen

Nötig sind Windows 11 x64 und Visual Studio 2022 mit dem C++-Workload und dem Windows SDK 10.0.26100.

```powershell
./build.ps1
```

Das Skript baut die Release-Konfiguration und führt die Tests aus. Danach startest du das Programm, es erscheint in der Traybar:

```powershell
./build/Release/ShowMe.exe
```

Ein eigenes Kommandozeilenwerkzeug gibt alle Sensoren und ihre Verfügbarkeit aus:

```powershell
./build/Release/showme_probe.exe info
./build/Release/showme_probe.exe watch 30
```

Entwickelt wird auf einer NVIDIA RTX 4080. Andere Grafikkarten sind bisher ungetestet.

Show Me wurde mit Claude entwickelt, einem KI-Modell von Anthropic.

## Mitmachen

Besonders helfen Rückmeldungen von anderer Hardware. Näheres steht in [CONTRIBUTING.md](CONTRIBUTING.md) (Englisch). Bei Sicherheitsproblemen bitte zuerst [SECURITY.md](SECURITY.md) (Englisch) lesen.

## Lizenz

[GPL-3.0](LICENSE). Du darfst Show Me nutzen, ändern und weitergeben. Wer eine Abwandlung verbreitet, muss deren Quellcode unter derselben Lizenz zugänglich machen.

Programm und Projektseite verwenden die Schrift [Archivo](https://github.com/Omnibus-Type/Archivo) unter der SIL Open Font License. Das [PawnIO-Modul](assets/pawnio) für die CPU-Temperatur stammt von namazso und steht unter LGPL-2.1-or-later.
