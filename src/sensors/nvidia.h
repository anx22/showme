// NVIDIA-Werte über NVML, ausgelagert in einen kurzlebigen Hilfsprozess derselben EXE.
//
// Grund: nvmlInit belegt rund 19 MB privaten Speicher und gibt ihn auch nach nvmlShutdown nicht frei.
// Der Hilfsprozess lebt nur, solange ein Fenster offen ist oder eine Diagnose den Beleg braucht.
// Beim Ende des Prozesses ist der Speicher vollständig zurückgegeben.
#pragma once
#include "sensors/sensor.h"

namespace showme {

struct NvidiaSample {
    uint32_t valid = 0;                 // Bitmaske: welche Felder der Treiber geliefert hat
    enum : uint32_t { kMemCtl = 1, kTemp = 2, kPower = 4, kClock = 8, kPcie = 16, kLink = 32, kThrottle = 64,
                      kPowerLimit = 128, kTempLimit = 256, kMaxClock = 512, kDefaultLimit = 1024, kLinkMax = 2048 };
    float memCtl = 0, tempC = 0, powerW = 0, clockMhz = 0, rxGBs = 0, txGBs = 0;
    float powerLimitW = 0, defaultLimitW = 0, tempLimitC = 0, maxClockMhz = 0;
    uint32_t gen = 0, genMax = 0, width = 0, throttle = 0;
};

class NvidiaHelper {
public:
    ~NvidiaHelper() { stop(); }
    bool start(uint32_t bus, uint32_t device);
    void stop();
    bool running();
    void pace(LONG ms);         // Abstand der Messungen, 1000 bis 5000
    // Liefert eine Messung, die höchstens maxAgeMs alt ist.
    bool latest(NvidiaSample& out, ULONGLONG maxAgeMs);

private:
    Handle process_, stop_, mapping_;
    struct Shared* shared_ = nullptr;
    LONG paceMs_ = 1000;
};

// Übersetzt die Drosselgründe von NVML. 0x08 heißt nur „Hardware bremst“ und steht auch bei Hitze (0x40) oder
// Stromversorgung (0x80); erst ohne diese beiden ist der Grund wirklich unklar.
uint32_t nvidiaThrottle(unsigned long long reasons);

// Einstieg des Hilfsprozesses; liefert -1, wenn die Argumente keinen Hilfsprozess verlangen.
int nvidiaHelperMain(int argc, wchar_t** argv);

} // namespace showme
