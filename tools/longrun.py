"""Eigenverbrauch im Tray: python tools/longrun.py <Minuten> <Datei.csv>
Spalten: Sekunde; CPU-Mittel seit Start in % der Gesamtleistung; privater Arbeitssatz MB; privater Speicher MB; Handles; GDI; USER"""
import sys, os, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from window import EXE, stat, tray

if tray(): sys.exit('Show Me läuft bereits. Bitte zuerst beenden.')
subprocess.Popen([EXE], creationflags=0x208)
while not tray(): time.sleep(.1)
time.sleep(3)
first, start = stat(), time.time()
with open(sys.argv[2], 'w') as out:
    while time.time() - start < float(sys.argv[1]) * 60 and tray():
        time.sleep(15)
        s = stat()
        if not s: break
        t = time.time() - start
        out.write(f"{t:.0f};{(s['cpu'] - first['cpu']) / t / os.cpu_count() * 100:.4f};{s['pws']:.2f};{s['priv']:.2f};{s['handles']};{s['gdi']};{s['user']}\n")
        out.flush()
subprocess.run([EXE, '--exit'])
