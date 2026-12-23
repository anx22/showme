# Warum ist meine GPU beim Rendern nicht bei 100 %?

[English](bottlenecks.md)

Meist wartet sie auf etwas anderes. Dieser Leitfaden zeigt, wie du mit vorhandenen Werkzeugen herausfindest, worauf.

## Zuerst klären, ob überhaupt etwas falsch läuft

Eine nicht ausgelastete GPU ist nur dann ein Problem, wenn sie gerade arbeiten sollte. Während eine Szene lädt, Beschleunigungsstrukturen entstehen oder Bilder geschrieben werden, sind CPU oder Laufwerk beschäftigt und die GPU ruht. Entscheidend ist die Phase, die am längsten dauert.

Prüfe außerdem, ob du die richtige Kurve liest. Der Task-Manager teilt die GPU in Engines auf, und Rendering über CUDA oder OptiX erscheint womöglich nicht unter **3D**. Unter **Leistung → GPU** lässt sich jede Kurve über den kleinen Pfeil auf eine andere Engine umstellen.

## Ein CPU-Kern am Limit

**Muster:** Die GPU-Last ist niedrig, die gesamte CPU-Last wirkt harmlos, ein Kern steht bei 100 %.

Bei einer CPU mit 16 Threads hebt ein einzelner voll ausgelasteter Thread die Gesamtlast nur um rund 6 %. Klicke im Task-Manager mit rechts auf die CPU-Kurve und stelle das Diagramm auf logische Prozessoren um. Windows kann den Thread zwischen Kernen verschieben; achte deshalb auch auf eine Volllast, die von Kern zu Kern springt.

**Was hilft:** höhere Einzelkernleistung, weniger Szenenelemente, die auf einem Thread berechnet werden, Caches für Simulationen und Generatoren.

## VRAM ist voll

**Muster:** Der dedizierte GPU-Speicher ist fast ausgeschöpft, gemeinsam genutzter GPU-Speicher oder PCIe-Verkehr steigt, die GPU-Last fällt.

Voller VRAM allein beweist nichts, denn viele Programme reservieren, was sie bekommen. Entscheidend ist, ob Daten hin und her wandern. Manche Renderer kommen damit bei bestimmten Daten gut zurecht: Laut [Maxon](https://support.maxon.net/hc/en-us/articles/1500006456741-What-is-out-of-core-rendering) kann Redshift große Textursätze ohne Tempoverlust im Arbeitsspeicher halten, während andere Daten Leistung kosten oder das Rendering abbrechen lassen können. Der Task-Manager zeigt dedizierten und gemeinsam genutzten GPU-Speicher, GPU-Z die Auslastung der Busschnittstelle.

**Was hilft:** andere Programme mit GPU-Nutzung schließen, kleinere Texturen, Instanzen statt Kopien, geringere Unterteilung.

## Die GPU drosselt

**Muster:** Die Last bleibt hoch, der Takt fällt, Bilder brauchen länger.

Die Last sagt nur, dass die GPU beschäftigt ist, nicht wie schnell sie arbeitet. Bei NVIDIA-Karten hilft dieser Aufruf während des Renderns:

```
nvidia-smi -q -d PERFORMANCE
```

Die Ausgabe nennt die aktiven Gründe für einen verringerten Takt. NVIDIA [unterscheidet](https://docs.nvidia.com/deploy/nvml-api/620/api/group__nvmlClocksEventReasons.html) dabei unter anderem zwischen Leistungsgrenze und thermischer Drosselung. Eine erreichte Leistungsgrenze ist unter Volllast üblich und kein Defekt. Thermische Drosselung deutet auf die Kühlung hin.

## Das Laufwerk kommt nicht nach

**Muster:** Das Laufwerk ist zu 100 % aktiv, bewegt aber wenig Daten und antwortet langsam.

Die aktive Zeit allein führt in die Irre: Eine schnelle SSD kann zu 100 % aktiv sein und trotzdem Reserven haben. Vergleiche im Task-Manager die aktive Zeit mit der Übertragungsrate und der durchschnittlichen Antwortzeit.

**Was hilft:** Caches und Medien auf ein eigenes Laufwerk legen, auf SSDs Platz frei lassen, sehr kleine Dateien vermeiden.

## Auf die Reihenfolge kommt es an

Oft treten mehrere dieser Muster zugleich auf. Die Ursache ist meist das, was sich zuerst verändert hat. Darauf beruht Show Me: Alle Ressourcen teilen eine Zeitachse.
