# How Show Me works

This page describes the code in this repository.

## Structure

| Folder | Task |
|---|---|
| `src/sensors` | Reads values from Windows and, on demand, from NVIDIA's NVML |
| `src/core` | Shared vocabulary of readings, history, number formatting, settings |
| `src/analysis` | Rule-based diagnosis. It knows neither the sensors nor the display |
| `src/ui` | Draws the views and the tray icon from readings and findings. It knows neither the window nor the sensors |
| `src/app` | Program start, tray, window, keyboard and accessibility |
| `tools/preview.cpp` | Renders all views with clearly marked example data to image files |
| `tools/probe.cpp` | Command-line tool to check sensors and their cost |
| `tests` | Tests for formatting, history and rules |

## When it measures

One thread does all the measuring and sleeps in between. The interval depends on whether anyone is looking:

| State | Interval |
|---|---|
| A window is open | 1 second |
| Tray only | 2 seconds |
| Display off | 10 seconds |
| Paused or in standby | no measurements |

In the tray, Windows may shift a measurement slightly to combine it with other wakeups. Idle GPU engines are queried in turn, at every fourth pass.

## Where the values come from

| Resource | Source | Limits |
|---|---|---|
| CPU | System information and performance counters | Temperature is optional, see below. Power draw depends on the processor's energy counters. |
| GPU load, VRAM, temperature | Windows graphics kernel | Not tied to a manufacturer, but only tested on NVIDIA so far. With several cards, the one with the most dedicated memory is shown. |
| GPU clock, PCIe throughput, limits, throttle reasons | NVML | NVIDIA only |
| Drives | Storage queries without read or write access | No administrator rights needed. Temperature and health are read for SSDs only. |
| Network | IP Helper API | Counted at the physical adapter. Tunnels are listed separately and never added to a total. |
| Processes | System information and performance counters | Only while a window is open or a finding needs a culprit |

Loading NVML takes up about 19 MB that isn't released afterwards. It therefore runs in a helper process, started from the same EXE while a window is open or when a hot GPU has to be checked for throttling. When the helper ends, the memory is free again.

The CPU temperature sits in a register that only a kernel driver can read. Show Me uses the PawnIO driver if it is already installed and the option is switched on. PawnIO only answers administrators, so a Windows service does the reading:

- It is a copy of the same EXE in its own folder under Program Files, where only administrators can replace it.
- It reads one register of AMD Zen processors, with the same lock that LibreHardwareMonitor and FanControl use, and puts the number into shared memory. Logged-on users can read that memory and nothing else. There is no channel for commands.
- It looks once per second whether someone has the shared memory open. Show Me does that only while its window is open; otherwise the service leaves the driver alone.
- It uses about 1.1 MB of private memory. In 25 seconds idle and 25 seconds of readings, its CPU time stayed below what Windows can count (about 16 ms), measured on a Ryzen 5 5600X.
- The option is on when the service exists. Switching it off removes the service, the file and the folder.

The window, its fonts and its drawing surface exist only while it is open. Everything is drawn by the CPU, so the display uses no GPU memory of its own. The image is redrawn once per second and when you point at something. After closing, the memory goes back to Windows within a few seconds.

Settings are written to `ShowMe.ini` next to the EXE, or to `%LOCALAPPDATA%\ShowMe` if that folder is read-only, and only when you change something.

A missing value always carries a reason: not ready yet, measured on demand, temporarily failed, switched off, impossible without a kernel driver, or not supported by the device.

## How a finding comes about

A condition has to hold for several seconds before it is reported, and must be gone for several seconds before the report is withdrawn. The second threshold is lower than the first in most rules, so that a value hovering around the limit doesn't cause flicker.

These are the default conditions:

| Finding | Condition | Held for |
|---|---|---|
| Possible CPU limit | Busiest core at 95% or more, total CPU load under 80%, 3D or compute load between 15 and 75%. With three or more busy threads the finding names the CPU, otherwise a single core | 10 s |
| VRAM bottleneck | Card with at least 1.5 GB of its own memory, VRAM at 95% or more, GPU active but under 90%, and data on the move: high PCIe traffic, a busy copy engine or growing shared memory | 5 s |
| Thermal throttling | The driver reports a thermal limit | 5 s |
| Power supply holds back the GPU | The driver reports the external power brake, GPU load at 20% or more | 3 s |
| Clock lowered, reason unclear | The driver reports a hardware slowdown without naming heat or power, the clock has dropped by more than 3%, GPU load at 20% or more | 5 s |
| CPU limited by firmware | Performance limit under 95%, CPU load at 30% or more | 10 s |
| Memory pressure | Memory at 94% or more with heavy paging, or commit charge at 92% or more | 5 s |
| Memory exhausted | Commit charge at 98% or more | 3 s |
| Slow drive | Active 95% of the time, latency at 20 ms or more (HDD: 100 ms), under 100 MB/s (HDD: 20 MB/s). Also reported when requests are waiting but none completes | 5 s |
| Drive too hot | At or above the drive's own critical temperature | at once |
| Drive failing | The NVMe health log reports a critical warning | at once |
| Network errors | 10 or more errors or discarded packets per second, and at least 0.1% of all packets | 5 s |

Every finding has a level of evidence: suspected, likely or confirmed. A single busy core is only ever *suspected* to be the limit. If a second finding is active, the overview names it as well. Thermal throttling counts as *confirmed* once the driver reports it and the clock has actually dropped.

Full load on the GPU, CPU, network or a drive is recognised as such and is not a finding.
