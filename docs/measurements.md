# Measurements for Show Me 0.1.0

[Deutsch](measurements.de.md)

Measured on 24 December 2026 with the release build on one computer: Ryzen 5 5600X, 32 GB RAM, RTX 4080, Windows 11 Pro (build 26300), 4K display at 150%. A lot of other work was running at the same time, and the CPU was often fully loaded. Measurements on a quiet computer and on other hardware are still missing.

## Footprint

| | Target | Measured | Rating |
|---|---|---|---|
| CPU in the tray, average over 60 minutes | under 0.1% of total capacity | 0.015% | met |
| Private working set in the tray | under 15 MB, ideally under 5 MB | 2.0 MB on average, 4.0 MB at most | met, including the stricter target |
| GPU in the tray | practically 0% | Windows lists no GPU engine for the process | met |
| Disk writes in the tray | no continuous writes | 0 bytes | met |
| Handles and GDI objects during the long run | no growth | handles 185 to 195, 190 at the end; GDI 7 throughout | met |

The long run measured the version before the English interface and the CPU temperature were added. A control run of 15 minutes with the published file showed 0.013% CPU and 2.3 MB, at most 2.4 MB. A test of the temperature service ran between minutes 18 and 20 of the long run.

With a window open, it uses 0.2 to 0.3% CPU and 12 to 15 MB. The helper process for NVIDIA readings adds 0.03% CPU and 20 MB, so both together exceed 15 MB. The target applies to the tray, where the helper does not run. The exceptions are 20 seconds when GPU throttling needs to be confirmed, and the setting that reads NVIDIA values all the time.

The CPU temperature is an optional extra and off by default. When switched on, a small Windows service does the reading:

| Temperature service | Private working set | CPU time |
|---|---|---|
| 25 s idle | 1.1 MB | no measurable increase, Windows counts in steps of about 16 ms |
| 25 s of readings | 1.1 MB | no measurable increase |

## Accuracy

Readings were compared second by second with the Windows performance counters, which Task Manager also draws on, and with `nvidia-smi`.

| Reading | Show Me | Reference | Note |
|---|---|---|---|
| CPU load | 99.99% | 99.99% | largest deviation 0.13 points, compared under full load only |
| CPU clock, share of base clock | 113.7% | 113.5% | |
| RAM | 58.12% | 58.12% | |
| Commit charge | 56.33% | 56.39% | |
| VRAM | 4.06 GiB | 4.06 GiB | |
| GPU 3D | 29.8% | 29.2% | single seconds deviate a lot because the sampling windows are offset |
| NVMe drive reading at about 3 GB/s | 1,205 MB/s | 1,176 MB/s | average over 23 seconds, 10 of them under load |
| GPU power | 34.8 W | 39.7 W | not read at the same moment, so this says nothing about accuracy |

A test with a CUDA load showed that the NVIDIA driver on this computer reports it under "3D" and not separately. The display says so.

## Checked

- 217 automated checks for history, formatting, settings, diagnosis and tray icons, no failures
- First start with its hint, silent second start and switching the language in the running program
- All pages, keyboard, pause, second start, quitting, autostart and context menu in the running program
- Opened and closed 95 times without steadily growing memory
- Every finding fits its line in German and English
- Accessibility: names, values and switches can be read and operated through the Windows interface
- Display at 100, 125, 150, 175, 200 and 250% and tray icons from 16 to 40 pixels, light and dark, in rendered images with example data
- CPU temperature with the real driver: setup, 25 readings from 72.6 to 75.4 °C and removal without leftovers
- The release build produces the same file in three different folders

## Open

- Real standby, Explorer restart and network adapter change. So far only the messages that Windows sends in these cases were simulated.
- Sustained load from rendering, video editing and network transfers
- Light theme and a change of scaling in the running program
- Comparison with HWiNFO and GPU-Z
- Running for several days
- The Windows notification for a critical finding
- Whether the helper process wakes a sleeping GPU while a window is open
- CPU temperature: the switch in the running window, a Windows restart with the service set up, other Ryzen generations and a comparison with a second monitoring tool

## Measure it yourself

```powershell
./build.ps1
python tools/longrun.py 60 usage.csv
./build/Release/showme_probe.exe watch 30
```
