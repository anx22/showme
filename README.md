<img src="site/assets/icon.svg" alt="" width="96" height="96">

# Show Me

**See what is holding your workstation back.** Show Me is a native Windows 11 tray monitor for CPU, GPU, VRAM, PCIe, drives and network, made for 3D, rendering and video work. It puts every resource on one time axis and names the bottleneck.

[Project page](https://anx22.github.io/showme/) · [How it works](docs/how-it-works.md) · [Bottleneck guide](docs/bottlenecks.md) · [Deutsch](README.de.md)

> [!IMPORTANT]
> **[Download the preview version 0.2.0](https://github.com/anx22/showme/releases/tag/v0.2.0)**, unpack it and start `ShowMe.exe`. It needs Windows 11 x64, no installation and no administrator rights. So far it has been tested on one computer only, see [what is still untested](#what-is-still-untested).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/quick-view-en-dark.png">
  <img src="docs/images/quick-view-en-light.png" alt="Quick View with VRAM, GPU, PCIe, memory, CPU, drive and network. The diagnosis reads: CPU at its limit, the GPU still has headroom." width="480">
</picture>

*The Quick View on a busy workstation: real readings, drawn by the program’s own code.*

## Windows may warn you

The program isn't signed yet, so Windows may show “Windows protected your PC” at the first start. Before you choose **More info → Run anyway**, compare the checksum of the ZIP with `SHA256SUMS.txt` from the release page:

```powershell
Get-FileHash .\ShowMe-0.2.0-win-x64.zip -Algorithm SHA256
```

If the values differ, don't start the program.

With the [GitHub CLI](https://cli.github.com) you can also check that the download was built from this source code on GitHub's own servers:

```powershell
gh attestation verify .\ShowMe-0.2.0-win-x64.zip --repo anx22/showme
```

## Why another system monitor?

A GPU at 58% tells you little. It may be waiting for a CPU core, for data from the drive, or for textures that no longer fit into VRAM. You only see which one when you know what changed first.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="site/assets/illustration-en-dark.png">
  <img src="site/assets/illustration-en-light.png" alt="Six resources on one time axis: VRAM reaches 98%, PCIe traffic rises and GPU load drops in the same second. VRAM is marked as the cause.">
</picture>

*Illustration with example curves, not a screenshot.*

Show Me is built around that question. All resources share the same 60 seconds, and a rule-based diagnosis looks for known patterns:

| What happens | What Show Me concludes |
|---|---|
| GPU at 99%, steady clock | Healthy full load, no alert |
| GPU at 35%, one or two CPU threads at 100% | Possible limit by a single core |
| GPU at 35%, many CPU threads at 100% | Possible CPU limit |
| VRAM almost full, transfers rising | Possible VRAM bottleneck |
| Drive 100% active, low throughput, high latency | I/O bottleneck |
| Clock falling, thermal limit confirmed by the driver | Thermal throttling |
| Transfer rate close to line speed | Connection fully used, no alert |

Causes, symptoms and guesses are kept apart. If the evidence isn't sufficient, there is no diagnosis.

## What it measures

| Resource | Readings |
|---|---|
| CPU | Total load, busiest core, clock and effective clock, power draw. On AMD Ryzen also the temperature, as an [optional extra](#cpu-temperature) |
| GPU | 3D, compute/CUDA, copy, video encode and decode separately; temperature, power. On NVIDIA cards also clock and active limits |
| VRAM and PCIe | Memory in use and capacity. On NVIDIA cards also link generation, width and throughput |
| Memory | In use, available, commit charge and limit, hard page faults |
| Drives | Read and write rate per physical drive, active time, IOPS, latency, queue depth. For SSDs also temperature, wear and critical warnings |
| Network | Download and upload per adapter against link speed or your own line speed. VPN traffic isn't counted twice |
| Processes | Biggest consumers per resource, looked up on demand |

A sensor that Windows or the driver doesn't provide is shown as unavailable, never as zero.

## Three levels of detail

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/tray-dark.png">
  <img src="docs/images/tray-light.png" alt="Tray icons for CPU, GPU, VRAM, memory, PCIe, drive and network" width="168">
</picture>

- **Tray icon:** shows which resource is under the most load, how high that load is and whether something is wrong.
- **Quick View:** a left click opens all resources side by side, with the last 60 seconds and the diagnosis in plain words.
- **Detail view:** a click on a resource shows its individual units, limits and biggest processes, over 60 seconds or 10 minutes.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/gpu-en-dark.png">
  <img src="docs/images/gpu-en-light.png" alt="GPU detail view with load history, VRAM usage by process, PCIe traffic, engines, power and temperature" width="760">
</picture>

In the settings, which open from the overview, you choose the app icon, extra tray icons, start with Windows, notifications, the language (English or German) and the thresholds for VRAM, commit charge and GPU temperature. **Copy system details** puts devices, driver version and sensor state on the clipboard for a bug report, without serial numbers, computer name or VPN provider.

## CPU temperature

Processors only reveal their temperature to a kernel driver. Show Me doesn't ship one, so this reading is off by default. If [PawnIO](https://pawnio.eu) is already installed, for example because of FanControl or LibreHardwareMonitor, you can switch it on in the settings. It works with AMD Ryzen; Intel processors are not supported yet.

- Switching it on asks for administrator rights once and sets up a small Windows service. Show Me itself keeps running without them.
- The service reads this one value, only while the Show Me window is open, and accepts no commands from other programs.
- After updating Show Me, choose **Update the service** in the settings once, so that the service matches the program.
- Switching it off asks once more and removes the service and its folder completely. Do this before you delete Show Me. If you already have, download it again: the switch in any copy removes the service.

## Footprint

Measured in the tray over 60 minutes on a Ryzen 5 5600X with an RTX 4080, while other programs kept the computer busy.

| | Target | Measured |
|---|---|---|
| Average CPU use | under 0.1% of total capacity | 0.015% |
| Private working set | under 15 MB, ideally under 5 MB | 2.0 MB on average, 4.0 MB at most |
| GPU use | practically 0% | no GPU engine in use |
| Disk writes | no continuous writes | 0 bytes |

The hour-long run used the build just before the English interface and the CPU temperature were added. A 15-minute check of version 0.1.0 gave 0.013% CPU and at most 2.4 MB.

With a window open, Show Me needs more: 0.2 to 0.3% CPU and 12 to 15 MB, plus about 20 MB for the helper process that reads NVIDIA values. The [measurement report](docs/measurements.md) has the details, including a comparison of the readings with Windows and `nvidia-smi`.

## What is still untested

- AMD and Intel graphics cards, Intel processors, and any computer other than the one above
- Real standby, an Explorer restart and a change of network adapter
- Long sessions of rendering, video editing or network transfers, and running for several days
- CPU temperature: other Ryzen generations, a Windows restart with the service set up, and a comparison with a second tool

If you try one of these, [a short report](https://github.com/anx22/showme/issues) helps, also when everything works.

## Principles

- C++23 on Win32, Direct2D and DirectWrite. No Electron, WebView or .NET.
- One portable EXE, no installer. NVIDIA's NVML library uses about 19 MB on its own, so it runs in a short-lived helper process only while it is needed.
- No telemetry, no cloud, no account.
- No kernel driver of its own. Readings that would require one are reported as unavailable. The CPU temperature can use a PawnIO driver you already have.

## Building from source

You need Windows 11 x64 and Visual Studio 2022 with the C++ workload and Windows SDK 10.0.26100.

```powershell
./build.ps1
```

The script builds the release configuration and runs the tests. Then start the program; it appears in the tray:

```powershell
./build/Release/ShowMe.exe
```

A separate command-line tool prints every sensor and its availability:

```powershell
./build/Release/showme_probe.exe info
./build/Release/showme_probe.exe watch 30
```

Show Me was developed with Claude, an AI model by Anthropic.

## Contributing

Reports from other hardware are especially useful. See [CONTRIBUTING.md](CONTRIBUTING.md). For security problems, please read [SECURITY.md](SECURITY.md) first.

## License

[GPL-3.0](LICENSE). You may use, change and share Show Me. If you distribute a modified version, its source code must be available under the same license.

The program and the project page use the typeface [Archivo](https://github.com/Omnibus-Type/Archivo) under the SIL Open Font License. The [PawnIO module](assets/pawnio) for the CPU temperature is by namazso, under the LGPL-2.1-or-later.
