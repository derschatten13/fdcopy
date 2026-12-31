# fdcopy

*[English documentation](README.md)*

Kopiert Diskettenimages auf Laufwerke **CMD FD-2000 / FD-4000** und zurück, mit einem **ZoomFloppy** (xum1541) und
[OpenCBM](https://github.com/OpenCBM/OpenCBM) unter Windows, im Stil von `d64copy`.

- Schreibt und liest komplette Images: `.d1m`, `.d2m`, `.d4m` und `.d81`.
- **Kein 2,88-MB-Laufwerk am PC nötig:** Das FD-Laufwerk liest und schreibt selbst.
- **Eingebauter Schnelllader** mit rund 7 KB/s über das serielle Kabel. Er läuft im Speicher des Laufwerks und
  funktioniert mit der Original-Firmware des ZoomFloppy.
- **Schnelle Prüfung:** Das Laufwerk berechnet die Prüfsummen selbst, die Daten müssen nicht zurück über das Kabel.
- Formatiert unformatierte Disketten automatisch.
- Enthält **`fdformat`** zum Formatieren leerer Disketten.

> **Achtung:** Eine Diskette mit passender Aufteilung wird beim Schreiben **ohne Rückfrage** überschrieben. Mit
> `--ask` fragt das Programm vorher nach. Wichtige Disketten am besten mit dem Schreibschutz sichern. `fdformat`
> löscht die Diskette ohne Rückfrage.

## Voraussetzungen

- Windows, 64 Bit
- [OpenCBM](https://opencbm.trikaliotis.net/) 0.4.99.104 (64 Bit) mit funktionierendem WinUSB-Treiber für den
  ZoomFloppy
- CMD FD-2000 oder FD-4000. ED-Disketten (`.d4m`) gehen nur mit der FD-4000.
- Für den Schnelllader sollte nur das FD-Laufwerk am seriellen Bus hängen.

## Installation

[`bin/fdcopy.exe`](bin/fdcopy.exe) und [`bin/fdformat.exe`](bin/fdformat.exe) herunterladen und in einen beliebigen Ordner kopieren, zum Beispiel nach
`C:\Program Files\opencbm`. Die Programme sind nicht signiert, deshalb kann Windows beim ersten Start warnen.

Danach die Verbindung testen. Das schreibt keine Daten auf die Diskette (12 ist die Gerätenummer des Laufwerks):

```
fdcopy -S 12
```

## Benutzung

```
fdcopy [OPTION]... QUELLE ZIEL
```

Eines von beiden ist eine Image-Datei, das andere eine Gerätenummer (4-30).

| Aufgabe | Befehl |
|---|---|
| Image schreiben und prüfen | `fdcopy spiel.d4m 12` |
| Diskette als Image sichern | `fdcopy 12 sicherung.d4m` |
| Partitionen und Dateien eines Images anzeigen | `fdcopy -i spiel.d4m` |
| Partitionen einer Diskette anzeigen | `fdcopy -i 12` |
| Diskette mit Image vergleichen | `fdcopy -c spiel.d4m 12` |
| Schnelllader testen | `fdcopy -S 12` |

### Optionen

| Option | Bedeutung |
|---|---|
| `-h`, `--help` | Hilfe anzeigen |
| `-V`, `--version` | Version anzeigen |
| `-@`, `--adapter=plugin:bus` | OpenCBM-Plugin und Bus auswählen |
| `-q`, `--quiet` | nur Fehler anzeigen |
| `-n`, `--no-progress` | kein Fortschrittsbalken, keine Uhr beim Formatieren |
| `-i`, `--info` | Inhalt eines Images oder Partitionen einer Diskette anzeigen |
| `-c`, `--check` | Diskette mit Image vergleichen |
| `-S`, `--speed-test` | Schnelllader testen, ohne den Disketteninhalt anzurühren |
| `-t`, `--transfer=MODE` | `auto` (Standard, wie `serial2`), `serial2`/`s2` (Schnelllader), `original` (langsames Standardprotokoll) |
| `-r`, `--retry-count=COUNT` | Anzahl der Versuche (Standard 3) |
| `-b`, `--bam-only` | nur belegte Blöcke schreiben, siehe unten |
| `-f`, `--format` | vor dem Schreiben immer formatieren, ohne Rückfrage und ohne Prüfung der Diskettensorte |
| `-N`, `--no-verify` | nach dem Schreiben nicht prüfen |
| `-a`, `--ask` | vor dem Schreiben nachfragen |
| `-d`, `--dry-run` | alles prüfen, aber nichts schreiben |
| `-I`, `--ignore-errors` | beim Lesen unlesbare Blöcke durch leere ersetzen |
| `-p`, `--partition=N` | nur Partition N des Images schreiben oder prüfen |
| `-P`, `--target-partition=N` | stattdessen Partition N der Diskette benutzen |
| `-R`, `--resume=BLOCK` | abgebrochenes Schreiben fortsetzen (braucht `-p`) |
| `-L`, `--library=PATH` | diese `opencbm.dll` benutzen |

`-d` und `-i` haben hier eine andere Bedeutung als bei `d64copy`.

### Wann wird formatiert?

| Diskette | Was passiert |
|---|---|
| unformatiert | wird formatiert, dann beschrieben |
| als andere Sorte formatiert (z. B. ED-Diskette bei einem `.d81`) | Abbruch, nichts wird verändert |
| richtige Sorte, aber andere Partitionen als im Image (Nummer, Typ oder Größe) | **fragt nach**, formatiert und schreibt dann |
| gleiche Partitionen wie im Image | wird direkt beschrieben |

Bei einer unformatierten Diskette lässt sich die Sorte nicht erkennen. Immer die richtige einlegen: DD für `.d1m` und
`.d81`, HD für `.d2m`, ED für `.d4m`.

Es zählt nur die Aufteilung, nicht der Inhalt. Mit `-p` wird nie formatiert.

### D81-Images in Partitionen schreiben

HD- und ED-Disketten fassen zwei oder vier D81-Images, eines pro 1581-Partition. Die anderen Partitionen bleiben
unverändert:

```
fdformat -t ed8 12 "SPIELE,01"
fdcopy -P 1 erstes.d81 12
fdcopy -P 2 zweites.d81 12
```

### Nur belegte Blöcke schreiben

`-b` lässt als frei markierte Blöcke aus und spart Zeit, wenn das Image nicht voll ist. **Nicht für Disketten
verwenden, deren Daten nicht im Verzeichnis stehen.** Vorher prüfen: `fdcopy -i` muss für jede Partition
`0 blocks marked free still contain data` melden.

## fdformat

```
fdformat [OPTION]... --type=TYP GERÄT NAME[,ID]
```

| Typ | Diskette | Ergebnis |
|---|---|---|
| `81` | DD | echte 1581-Diskette ohne Partitionen |
| `DD8` / `DDN` | DD | CMD 800K, eine 1581-Partition / eine Native-Partition |
| `HD8` / `HDN` | HD | CMD 1,6M, zwei 1581-Partitionen / eine Native-Partition |
| `ED8` / `EDN` | ED | CMD 3,2M, vier 1581-Partitionen / eine Native-Partition (nur FD-4000) |

Beispiel: `fdformat -t hdn 12 "MEINE DISK,01"`

Dabei wird die ganze Diskette gelöscht. Ist sie schon als andere Sorte (DD, HD, ED) formatiert, bricht fdformat ab,
außer mit `--force`. Mit `--ask` fragt es vorher nach. Für andere Aufteilungen gibt es die CMD FD-Tools.

`cbmformat` und `cbmforng` von OpenCBM sind nur für die 1541 und dürfen nicht mit FD-Laufwerken benutzt werden.

### Rückgabewerte

`0` Erfolg, `1` Unterschiede oder unlesbare Blöcke (oder bei `--ask` nicht bestätigt), `2` Fehler, `3` abgebrochen,
`4` Laufwerk antwortet nicht mehr.

## Geschwindigkeit

Gemessen an einer FD-4000 mit ED-Diskette:

| | Standardprotokoll | Schnelllader |
|---|---|---|
| Übertragung | rund 0,7 KB/s | rund 7 KB/s |
| Schreiben | 76 min (12800 Blöcke) | 11:14 (12800 Blöcke) |
| Vergleichen | 78 min | 2:59 |
| Einlesen | nicht gemessen | 9:04 (12800 Blöcke) |

An einer FD-2000 wurde eine komplette HD-Diskette (6400 Blöcke) mit Version 2.7 in 5:59 geschrieben und in 1:54 geprüft; das Einlesen dauerte mit Version 2.8 5:04, das Formatieren 1:25 (1581-Format auf DD-Diskette: 1:22). An einer FD-4000 dauerte das Formatieren 1:26 (HD), 1:25 (ED) und 1:39 (1581-Format).
Ein `.d81` (3200 Blöcke) wurde in 3:18 geschrieben (FD-4000), in 1:10 geprüft (beide) und in 2:40 eingelesen (FD-2000).

## Stand

| Funktion | Echte FD-4000 (DOS V1.40) | Echte FD-2000 | Simulation |
|---|---|---|---|
| Schnelllader (`--speed-test`) | ja | ja | ja |
| Schreiben und Prüfen, eine Native-Partition | ja (ED) | ja (HD) | ja |
| Diskette als Image einlesen | ja (ED), identisch mit dem Original-Image | ja (HD), identisch mit dem Original-Image | ja |
| Automatisches Formatieren | ja (ED) | ja (HD) | ja |
| `fdformat` | ja (HD, ED, 1581-Format) | ja (HD, 1581-Format) | ja |
| `.d81` auf einer echten 1581-Diskette | geschrieben und geprüft | geprüft und eingelesen (die in der FD-4000 geschriebene Diskette), identisch mit dem Original-Image | ja |
| CMD-DD-Disketten (`.d1m`), eine Native-Partition | formatiert, eingelesen, geschrieben und geprüft (fast leere Diskette) | noch nicht bestätigt | ja |
| `.d81` in 1581-Partitionen (`-P`) | ja (HD, beide Partitionen) | noch nicht bestätigt | ja |
| Gemischte Partitionen anlegen (1541, 1571, Native, 1581) | ja (HD), geschrieben und geprüft | ja (HD), geschrieben, geprüft und eingelesen, identisch mit dem Original-Image | ja |

Rückmeldungen sind willkommen.

### Bekannte Einschränkungen

- **Eigene Aufteilungen:** Alles außer einer großen Native-Partition oder reinen 1581-Partitionen legt fdcopy an,
  indem es die Partitionstabelle im Systembereich der Diskette direkt schreibt. Die Tabelle wird vor und nach dem
  Schreiben geprüft. Eventuell muss die Diskette kurz herausgenommen und wieder eingelegt werden, damit das Laufwerk
  die neue Tabelle einliest. Das funktioniert an einer echten FD-2000 und FD-4000 mit HD-Disketten, auf ED- und
  DD-Disketten sind gemischte Aufteilungen noch nicht bestätigt. Passen die Partitionen auf der Diskette schon zum
  Image, schreibt fdcopy sie ohne Formatieren.
- **Systembereich:** Die Inhalte der Partitionen werden Block für Block kopiert, der Systembereich nicht. Beim Einlesen
  wird er aus der Partitionsliste nachgebaut.
- **Kopierschutz** wird nicht unterstützt, nur die logischen Blöcke der Partitionen.

## Hilfe bei Problemen

| Meldung | Was tun? |
|---|---|
| `ZoomFloppy not found` | Anstecken und WinUSB-Treiber prüfen ([Zadig](https://zadig.akeo.ie/) kann ihn installieren). |
| `20,READ ERROR` auf Spur 1, `74,DRIVE NOT READY` | Dreht sich die Diskette? Ist es die richtige Sorte (DD/HD/ED)? Eine andere Diskette probieren. Alte Laufwerke müssen eventuell gereinigt werden. |
| `26,WRITE PROTECT ON` oder `The disk is write protected` | Schreibschutz entfernen. |
| `The fast loader no longer responds` | Diskette herausnehmen, Laufwerk aus- und einschalten, ZoomFloppy neu anstecken. Andere Laufwerke abstecken oder `-t original` benutzen. |

Bei einem Fehler zeigt fdcopy die letzten Schritte der Kommunikation mit dem Laufwerk. Bitte bei Fehlermeldungen
mitschicken.

## Technik, Übersetzen und Tests

Siehe [englische Anleitung](README.md#how-it-works).

## Lizenz

GNU General Public License, Version 2 oder später, siehe [LICENSE](LICENSE). Hinweise zu den verwendeten Quellen
stehen in der [englischen Anleitung](README.md#license-and-credits). Benutzung ohne Gewähr: Bitte Sicherungen der
Disketten aufbewahren.
