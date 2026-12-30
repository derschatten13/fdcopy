# fdcopy

*[English documentation](README.md)*

Kopiert Diskettenimages auf Laufwerke **CMD FD-2000 / FD-4000** und zurück, mit einem **ZoomFloppy** (xum1541) und
[OpenCBM](https://github.com/OpenCBM/OpenCBM) unter Windows, im Stil von `d64copy`.

- Schreibt und liest komplette Images: `.d1m`, `.d2m`, `.d4m` und `.d81`.
- **Kein 2,88-MB-Laufwerk am PC nötig:** Das FD-Laufwerk liest und schreibt selbst.
- **Eingebauter Schnelllader** mit rund 7 KB/s über das serielle Kabel. Er läuft im Speicher des Laufwerks und
  funktioniert mit der Original-Firmware des ZoomFloppy.
- **Schnelle Prüfung:** Das Laufwerk berechnet die Prüfsummen selbst, die Daten müssen nicht zurück über das Kabel.
- Formatiert die Diskette automatisch, wenn ihre Aufteilung nicht zum Image passt.

> **Achtung:** Beim Schreiben wird die Diskette **ohne Rückfrage** überschrieben oder formatiert. Mit `--ask` fragt
> das Programm vorher nach. Wichtige Disketten am besten mit dem Schreibschutz sichern.

## Voraussetzungen

- Windows, 64 Bit
- [OpenCBM](https://opencbm.trikaliotis.net/) 0.4.99.104 (64 Bit) mit funktionierendem WinUSB-Treiber für den
  ZoomFloppy
- CMD FD-2000 oder FD-4000. ED-Disketten (`.d4m`) gehen nur mit der FD-4000.
- Für den Schnelllader sollte nur das FD-Laufwerk am seriellen Bus hängen.

## Installation

[`bin/fdcopy.exe`](bin/fdcopy.exe) herunterladen und in einen beliebigen Ordner kopieren, zum Beispiel nach
`C:\Program Files\opencbm`. Das Programm ist nicht signiert, deshalb kann Windows beim ersten Start warnen.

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
| `-n`, `--no-progress` | keine Fortschrittsanzeige |
| `-i`, `--info` | Inhalt eines Images oder Partitionen einer Diskette anzeigen |
| `-c`, `--check` | Diskette mit Image vergleichen |
| `-S`, `--speed-test` | Schnelllader testen, ohne den Disketteninhalt anzurühren |
| `-t`, `--transfer=MODE` | `auto` (Standard, wie `serial2`), `serial2`/`s2` (Schnelllader), `original` (langsames Standardprotokoll) |
| `-r`, `--retry-count=COUNT` | Anzahl der Versuche (Standard 3) |
| `-b`, `--bam-only` | nur belegte Blöcke schreiben, siehe unten |
| `-f`, `--format` | vor dem Schreiben immer formatieren |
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
| andere Partitionen als im Image (Nummer, Typ oder Größe) | wird formatiert, dann beschrieben |
| gleiche Partitionen wie im Image | wird direkt beschrieben |

Es zählt nur die Aufteilung, nicht der Inhalt. Mit `-p` wird nie formatiert.

### Nur belegte Blöcke schreiben

`-b` lässt als frei markierte Blöcke aus und spart Zeit, wenn das Image nicht voll ist. **Nicht für Disketten
verwenden, deren Daten nicht im Verzeichnis stehen.** Vorher prüfen: `fdcopy -i` muss für jede Partition
`0 blocks marked free still contain data` melden.

### Rückgabewerte

`0` Erfolg, `1` Unterschiede oder unlesbare Blöcke (oder bei `--ask` nicht bestätigt), `2` Fehler, `3` abgebrochen,
`4` Laufwerk antwortet nicht mehr.

## Geschwindigkeit

Gemessen an einer FD-4000 mit ED-Diskette:

| | Standardprotokoll | Schnelllader |
|---|---|---|
| Übertragung | rund 0,7 KB/s | rund 7 KB/s |
| Schreiben | 76 min (12800 Blöcke) | rund 11 min (10631 Blöcke) |
| Vergleichen | 78 min | rund 7 min |

## Stand

| Funktion | Echte FD-4000 (DOS V1.40) | Simulation |
|---|---|---|
| ED-Diskette mit einer Native-Partition formatieren und schreiben | ja | ja |
| Schnelllader (Schreiben) und schnelle Prüfung | ja | ja |
| Diskette mit dem Schnelllader einlesen | noch nicht bestätigt | ja |
| DD-, HD- und 1581-Disketten, vier 1581-Partitionen | noch nicht bestätigt | ja |
| Eigene oder gemischte Partitionen anlegen | **klappt voraussichtlich nicht**, siehe unten | ja |
| FD-2000 | noch nicht bestätigt | - |

Rückmeldungen sind willkommen.

### Bekannte Einschränkungen

- **Eigene Aufteilungen:** Alles außer einer großen Native-Partition oder reinen 1581-Partitionen legt fdcopy an,
  indem es den Systembereich der Diskette direkt schreibt. An einer echten FD-4000 scheiterte schon das Lesen dieses
  Bereichs mit Fehler `$04`. Solche Partitionen deshalb bitte vorher mit den CMD FD-Tools anlegen. Passen sie zum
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
