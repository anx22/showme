# PawnIO module for the CPU temperature

`AMDFamily17.bin` is the signed module that the already installed [PawnIO](https://pawnio.eu) driver runs to read registers of AMD Zen processors. The driver itself is not part of Show Me.

- Author: namazso, license: LGPL-2.1-or-later, see [COPYING](COPYING)
- Source: [AMDFamily17.p at commit 7dd8911](https://github.com/namazso/PawnIO.Modules/blob/7dd89110/AMDFamily17.p)
- Taken unchanged from [LibreHardwareMonitor v0.9.5](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/tree/v0.9.5/LibreHardwareMonitorLib/Resources/PawnIo)
- SHA-256: `CD59598344B54A23178CCF9223239F60A3111BD86FF2C7BEA2C9D1CEF89E095B`

This older module can only read. Newer versions can also change processor settings, which Show Me does not need.
