// CPU-Temperatur: Zusatzfunktion, ab Werk aus. Sie braucht einen vorhandenen PawnIO-Treiber und bringt keinen mit.
//
// Der Treiber antwortet nur Administratoren. Show Me bleibt ohne Adminrechte; ein kleiner Windows-Dienst aus
// derselben EXE liest ein einziges Register und legt die Zahl in einen Speicherbereich, den andere Programme
// nur lesen können. Er nimmt keine Befehle entgegen und liest nur, solange jemand den Bereich geöffnet hält.
// Ob die Funktion an ist, steht nirgends doppelt: Sie ist an, wenn der Dienst eingerichtet ist.
#pragma once
#include "sensors/sensor.h"

namespace showme {

enum class TempState : uint32_t { Starting, Ok, NoDriver, Failed };

struct TempShared {
    volatile LONG sequence;     // ungerade, während geschrieben wird
    uint32_t version;
    volatile LONG64 stampMs;    // GetTickCount64 der letzten Messung
    float celsius;
    TempState state;
};
inline constexpr uint32_t kTempVersion = 1;
inline constexpr wchar_t kTempMapping[] = L"Global\\ShowMe.CpuTemperatur";

// Was die Einstellungsseite anbieten kann
// Outdated: Der Dienst stammt aus einem anderen Stand der EXE.
enum class TempSetting : uint8_t { Off, On, Outdated, NoPawnIo, Unsupported };
TempSetting cpuTempSetting();

// Wohin der Dienst kopiert wird: ein eigener Ordner unter Programme, den nur Administratoren ändern können
bool cpuTempPaths(wchar_t (&folder)[MAX_PATH], wchar_t (&exe)[MAX_PATH]);

// Öffnet die eigene EXE zum Lesen; solange das Handle offen ist, bleibt sie unverändert.
Handle holdOwnExe(wchar_t (&path)[MAX_PATH]);
// Schreibt den Inhalt von `source` in eine neue Datei und vergleicht das Ergebnis; liefert einen Windows-Fehler.
DWORD copyExactly(HANDLE source, const wchar_t* target);

// Leseseite in Show Me
class CpuTemperature {
public:
    explicit CpuTemperature(const wchar_t* mapping = kTempMapping) : name_(mapping) {}
    ~CpuTemperature() { release(); }
    CpuTemperature(const CpuTemperature&) = delete;
    CpuTemperature& operator=(const CpuTemperature&) = delete;
    void sample(Snapshot& s);   // nur bei offenem Fenster
    void release();             // danach ruht der Dienst
    bool latest(float& celsius, Avail& state);  // false: Speicherbereich fehlt

private:
    const wchar_t* name_;
    Handle mapping_;            // bleibt offen: daran erkennt der Dienst, dass jemand liest
    const TempShared* shared_ = nullptr;
    ULONGLONG openedAt_ = 0;
};

// Umrechnung des Registers THM_TCON_CUR_TMP; manche ältere Ryzen melden absichtlich zu hohe Werte.
float cpuTempFromRegister(uint32_t raw);
float cpuTempOffset(const wchar_t* cpuName);

// Dienstseite: misst bis `stop` und nur, solange jemand liest. `read` liefert Starting, wenn es keinen neuen Wert gibt.
struct TempSource {
    virtual TempState read(float& celsius) = 0;
    virtual void rest() = 0;    // niemand liest: Treiber loslassen
};
void cpuTempServe(HANDLE stop, HANDLE mapping, TempShared* shared, TempSource& source);

// Einstieg für Dienst, Einrichten und Entfernen; liefert -1, wenn die Argumente nichts davon verlangen.
// `moduleResource` ist die Nummer des signierten PawnIO-Moduls in den Ressourcen der EXE.
int cpuTempMain(int argc, wchar_t** argv, int moduleResource);
inline constexpr wchar_t kTempInstall[] = L"--cpu-temp-install";
inline constexpr wchar_t kTempRemove[] = L"--cpu-temp-remove";

} // namespace showme
