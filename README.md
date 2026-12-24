<p align="center"><img src="packaging/icon.svg" width="110" alt=""></p>
<h1 align="center">Lakuen System Monitor</h1>
<p align="center">A control centre for SteamOS · Ein Kontrollzentrum für SteamOS<br>
<b>by Dominic Lesina x Claude</b></p>
<p align="center">
<a href="https://github.com/elkarbeenus/Lakuen-System-Monitor/releases/latest"><b>⬇ Download AppImage</b></a> ·
<a href="#english">English</a> · <a href="#deutsch">Deutsch</a></p>

![Overview](docs/en/home.png)

## English

See what your CPU, GPU, memory, drives and network are doing, **which program is behind it**, and what is slowing your system down right now.

### What it shows

| Page | Contents |
|---|---|
| **Overview** | All important values, the top programs on CPU, GPU and RAM, every core, and plain-language hints |
| **Processor** | Usage and clock of every core, temperature, governor, boost, load, waiting times |
| **Graphics card** | Usage, chip and memory clock, edge / hotspot / memory temperature, power and limit, fan, voltage, PCIe link, video memory |
| **Memory** | **RAM clock**, data rate, every module with its part number, programs / cache / free, swap and zram |
| **Drives** | Read and write speed, temperature, how busy each drive is, free space |
| **Network** | Speed, totals, address, link speed, Wi-Fi signal |
| **Programs** | CPU, cores, **GPU and video memory**, RAM and drive use per program. Search, group, end, lower priority |
| **Sensors** | Every sensor of the system with lowest, average and highest value |
| **Control** | CPU governor, energy preference, boost, scheduler, GPU clock mode, GPU power limit |
| **Recording** | Record a gaming session to CSV, with lowest, average and highest values |
| **System** | Hardware, versions, battery health, failed services, report to copy |

**Hints** tell you, for example, whether the CPU or the GPU is the limit, whether video memory is running out, whether something is too hot, or whether your RAM runs slower than it could because XMP / DOCP / EXPO is off in the BIOS.

![Graphics card](docs/en/gpu.png)
![Programs](docs/en/procs.png)

<sub>The pictures show invented demo data.</sub>

### Install

1. Download [`Lakuen-System-Monitor-x86_64.AppImage`](https://github.com/elkarbeenus/Lakuen-System-Monitor/releases/latest).
2. Right-click it → Properties → Permissions → allow running it as a program.
3. Double-click. *Settings → Add to the start menu* creates a menu entry.

**Gaming Mode:** in Desktop Mode, right-click the start menu entry and choose *Add to Steam*.

### Updates

The program looks for a new version on GitHub at start and every six hours, downloads it, checks its SHA-256 checksum and replaces itself. The new version is active after the next start. You can turn off both the search and the installation in the settings.

### Good to know

- **Light on your games:** it is drawn by the CPU only and never uses the GPU it is watching.
- **Private:** no data is sent. The update check at GitHub is the only connection.
- **No root needed** to watch. Changing some settings asks for your password.
- **AMD graphics cards** show everything. Intel shows only basic values, NVIDIA almost none.
- CPU power draw is missing, because Linux lets only administrators read it.
- GPU use is visible only for your own programs, not for system processes.
- Made for SteamOS 3; it should also run on other current x86-64 Linux systems.

### Command line

```
--dump            print one measurement as JSON
--check-update    look for a new version
--update          install a new version
--tray            start hidden in the tray
--lang de|en      language
```

---

## Deutsch

Sieh, was CPU, GPU, Arbeitsspeicher, Laufwerke und Netzwerk gerade tun, **welches Programm dahintersteckt** und was dein System im Moment bremst.

![Übersicht](docs/de/home.png)

### Was es zeigt

| Seite | Inhalt |
|---|---|
| **Übersicht** | Alle wichtigen Werte, die größten Verbraucher bei CPU, GPU und RAM, jeder Kern und Hinweise in klarer Sprache |
| **Prozessor** | Auslastung und Takt jedes Kerns, Temperatur, Governor, Boost, Last, Wartezeiten |
| **Grafikkarte** | Auslastung, Chip- und Speichertakt, Temperatur von Rand / Hotspot / Speicher, Verbrauch und Limit, Lüfter, Spannung, PCIe-Anbindung, Grafikspeicher |
| **Arbeitsspeicher** | **RAM-Takt**, Datenrate, jeder Riegel mit Teilenummer, Programme / Cache / frei, Swap und zram |
| **Laufwerke** | Lese- und Schreibtempo, Temperatur, Beschäftigung, freier Platz |
| **Netzwerk** | Tempo, Gesamtmenge, Adresse, Verbindungsrate, WLAN-Signal |
| **Programme** | CPU, Kerne, **GPU und Grafikspeicher**, RAM und Laufwerk pro Programm. Suchen, bündeln, beenden, Priorität senken |
| **Sensoren** | Jeder Sensor des Systems mit tiefstem, mittlerem und höchstem Wert |
| **Steuerung** | CPU-Governor, Energie-Vorliebe, Boost, Scheduler, GPU-Takt-Modus, GPU-Powerlimit |
| **Aufzeichnung** | Spielrunde als CSV aufnehmen, mit tiefstem, mittlerem und höchstem Wert |
| **System** | Hardware, Versionen, Akku-Gesundheit, fehlerhafte Dienste, Bericht zum Kopieren |

Die **Hinweise** sagen dir zum Beispiel, ob CPU oder GPU das Limit ist, ob der Grafikspeicher knapp wird, ob etwas zu heiß ist oder ob dein RAM langsamer läuft, als er könnte, weil XMP / DOCP / EXPO im BIOS aus ist.

![Arbeitsspeicher](docs/de/ram.png)
![Steuerung](docs/de/control.png)

<sub>Die Bilder zeigen erfundene Demo-Daten.</sub>

### Installieren

1. [`Lakuen-System-Monitor-x86_64.AppImage`](https://github.com/elkarbeenus/Lakuen-System-Monitor/releases/latest) herunterladen.
2. Rechtsklick → Eigenschaften → Berechtigungen → als Programm ausführbar machen.
3. Doppelklick. *Einstellungen → Ins Startmenü eintragen* legt einen Menüeintrag an.

**Gaming Mode:** im Desktop-Modus Rechtsklick auf den Eintrag im Startmenü und *Zu Steam hinzufügen* wählen.

### Updates

Das Programm sucht beim Start und alle sechs Stunden auf GitHub nach einer neuen Version, lädt sie, prüft die SHA-256-Prüfsumme und ersetzt sich selbst. Aktiv ist die neue Version ab dem nächsten Start. Suche und Installation lassen sich in den Einstellungen abschalten.

### Gut zu wissen

- **Schont deine Spiele:** Gezeichnet wird nur mit der CPU, die beobachtete GPU bleibt unberührt.
- **Privat:** Es werden keine Daten gesendet. Die Update-Prüfung bei GitHub ist die einzige Verbindung.
- Zum Beobachten ist **kein Root nötig**. Manche Änderungen fragen nach deinem Passwort.
- **AMD-Grafikkarten** zeigen alles. Intel zeigt nur Grundwerte, NVIDIA fast nichts.
- Der CPU-Verbrauch fehlt, weil Linux ihn nur Administratoren lesen lässt.
- Die GPU-Nutzung ist nur für deine eigenen Programme sichtbar, nicht für Systemprozesse.
- Gemacht für SteamOS 3; sollte auch auf anderen aktuellen x86-64-Linux-Systemen laufen.

---

## Build / Bauen

Every push is built by [GitHub Actions](.github/workflows/build.yml); a tag `vX.Y.Z` publishes a release. By hand: Qt 6.5 or newer, then

```
cmake -B build && cmake --build build && ctest --test-dir build
```

Built with C++ and [Qt](https://www.qt.io) (LGPL v3).
