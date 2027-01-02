![fdcopy](.github/banner.svg)

# fdcopy

*[English documentation](README.en.md)*

Kopiert Diskettenimages auf Laufwerke **CMD FD-2000 / FD-4000** und zurück, mit einem **ZoomFloppy** (xum1541) und
[OpenCBM](https://github.com/OpenCBM/OpenCBM) unter Windows, im Stil von `d64copy`.

- Schreibt und liest komplette Images: `.d1m`, `.d2m`, `.d4m` und `.d81`.
- **Kein 2,88-MB-Laufwerk am PC nötig:** Das FD-Laufwerk liest und schreibt selbst.
- **Eingebauter Schnelllader** mit rund 7 KB/s über das serielle Kabel. Er läuft im Speicher des Laufwerks und
  funktioniert mit der Original-Firmware des ZoomFloppy.
- **Schnelle Prüfung:** Das Laufwerk berechnet die Prüfsummen selbst, die Daten müssen nicht zurück über das Kabel.
- Formatiert unformatierte Disketten automatisch.
- Enthält **`fdformat`** zum Formatieren leerer Disketten.
- Enthält **`hdcopy`** zum Sichern und Beschreiben der Partitionen einer **CMD HD** (experimentell).
- Enthält **`cmdread`** und **`cmdwrite`** zum Kopieren einzelner Dateien, für FD und HD.

![Ausgabe von fdcopy, aufgenommen mit dem simulierten Laufwerk aus tests/](.github/screenshot.png)

> **Achtung:** Beim Schreiben eines Images geht der alte Inhalt der Diskette verloren. Alle Programme fragen nach, bevor
> sie vorhandene Daten überschreiben oder löschen, und machen nur mit der Eingabe `YES` weiter. Mit `--yes` (oder `-y`)
> entfällt die Rückfrage, zum Beispiel für Batch-Dateien. Auch bei scheinbar
> unformatierten Disketten wird gefragt, denn das Laufwerk erkennt eine Diskette nicht immer beim ersten Mal. Wichtige Disketten am besten mit dem Schreibschutz sichern.

## Voraussetzungen

- Windows, 64 Bit
- [OpenCBM](https://opencbm.trikaliotis.net/) 0.4.99.104 (64 Bit) mit funktionierendem WinUSB-Treiber für den
  ZoomFloppy
- CMD FD-2000 oder FD-4000. ED-Disketten (`.d4m`) gehen nur mit der FD-4000.
- Für den Schnelllader sollte nur das FD-Laufwerk am seriellen Bus hängen.

## Installation

[`bin/fdcopy.exe`](bin/fdcopy.exe), [`bin/fdformat.exe`](bin/fdformat.exe) und bei Bedarf
[`bin/hdcopy.exe`](bin/hdcopy.exe), [`bin/cmdread.exe`](bin/cmdread.exe) und [`bin/cmdwrite.exe`](bin/cmdwrite.exe)
herunterladen und in einen beliebigen Ordner kopieren, zum Beispiel nach
`C:\Program Files\opencbm`. Steht dieser Ordner in der Umgebungsvariable `Path`, funktionieren die Befehle überall. Die Programme sind nicht signiert, deshalb kann Windows beim ersten Start warnen.

Danach die Verbindung testen. Das schreibt keine Daten auf die Diskette (12 ist die Gerätenummer des Laufwerks):

```
fdcopy -S 12
```

## Beispiele

In allen Beispielen ist `12` die Gerätenummer des Laufwerks. Enthält ein Dateiname Leerzeichen, gehört er in
Anführungszeichen.

### Schreiben

```
fdcopy "Mein Spiel.d2m" 12            HD-Image auf Diskette schreiben und prüfen
fdcopy "Mein Spiel.d4m" 12            ED-Image schreiben (nur FD-4000)
fdcopy disk1.d81 12                   D81 auf eine DD-Diskette schreiben
fdcopy --yes spiel.d2m 12             ohne Rückfrage überschreiben
fdcopy --format spiel.d2m 12          Diskette immer zuerst neu formatieren
fdcopy --dry-run spiel.d2m 12         nur nachsehen, was passieren würde
```

Unformatierte Disketten formatiert `fdcopy` selbst, `fdformat` ist dafür nicht nötig.

### Lesen

```
fdcopy 12 sicherung.d2m               HD-Diskette als Image sichern
fdcopy 12 sicherung.d4m               ED-Diskette als Image sichern (nur FD-4000)
fdcopy 12 sicherung.d81               1581-Diskette als Image sichern
fdcopy -I 12 rest.d2m                 beschädigte Diskette, unlesbare Blöcke bleiben leer
```

Es wird immer die ganze Diskette gelesen, mit allen Partitionen.

### Formatieren

```
fdformat -t hdn 12 "MEINE DISK,01"    HD, eine große Native-Partition
fdformat -t hd8 12 "MEINE DISK,01"    HD, zwei 1581-Partitionen
fdformat -t edn 12 "MEINE DISK,01"    ED, eine große Native-Partition (nur FD-4000)
fdformat -t 81 12 "MEINE DISK,01"     DD, echte 1581-Diskette
fdformat -f -t edn 12 "MEINE DISK,01" ED-Diskette, die als HD formatiert ist, wieder als ED
```

### Ansehen und prüfen

```
fdcopy -i 12                          Partitionen der Diskette anzeigen
fdcopy -i spiel.d4m                   Partitionen und Dateien eines Images anzeigen
fdcopy -c spiel.d4m 12                Diskette mit dem Image vergleichen
fdcopy -S 12                          Verbindung und Schnelllader testen
```

## Alle Befehle: fdcopy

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
| `-C`, `--create` | leeres Image anlegen, siehe [unten](#leere-images-anlegen) |
| `-t`, `--transfer=MODE` | `auto` (Standard, wie `serial2`), `serial2`/`s2` (Schnelllader), `original` (langsames Standardprotokoll) |
| `-r`, `--retry-count=COUNT` | Anzahl der Versuche (Standard 3) |
| `-b`, `--bam-only` | nur belegte Blöcke schreiben, siehe unten |
| `-f`, `--format` | vor dem Schreiben immer formatieren, ohne Prüfung der Diskettensorte |
| `-N`, `--no-verify` | nach dem Schreiben nicht prüfen |
| `-y`, `--yes` | vorhandene Daten ohne Rückfrage überschreiben |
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
| unformatiert | **fragt nach**, formatiert und schreibt dann |
| als andere Sorte formatiert (z. B. ED-Diskette bei einem `.d81`) | Abbruch, nichts wird verändert |
| richtige Sorte, aber andere Partitionen als im Image (Nummer, Typ oder Größe) | **fragt nach**, formatiert und schreibt dann |
| gleiche Partitionen wie im Image | **fragt nach** und schreibt dann |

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

## Alle Befehle: fdformat

```
fdformat [OPTION]... --type=TYP GERÄT NAME[,ID]
```

| Typ | Diskette | Ergebnis |
|---|---|---|
| `81` | DD | echte 1581-Diskette ohne Partitionen |
| `DD8` / `DDN` | DD | CMD 800K, eine 1581-Partition / eine Native-Partition |
| `HD8` / `HDN` | HD | CMD 1,6M, zwei 1581-Partitionen / eine Native-Partition |
| `ED8` / `EDN` | ED | CMD 3,2M, vier 1581-Partitionen / eine Native-Partition (nur FD-4000) |

| Option | Bedeutung |
|---|---|
| `-t`, `--type=TYP` | Format, siehe oben (muss angegeben werden) |
| `-f`, `--force` | Sorte der eingelegten Diskette nicht prüfen |
| `-y`, `--yes` | ohne Rückfrage formatieren |
| `-q`, `--quiet` | nur Fehler anzeigen |
| `-@`, `--adapter=plugin:bus` | OpenCBM-Plugin und Bus auswählen |
| `-L`, `--library=PATH` | diese `opencbm.dll` benutzen |
| `-h`, `--help` / `-V`, `--version` | Hilfe / Version anzeigen |

Die ID nach dem Komma kann entfallen.

Dabei wird die ganze Diskette gelöscht. Ist sie schon als andere Sorte (DD, HD, ED) formatiert, bricht fdformat ab,
außer mit `--force`. Vor dem Formatieren fragt es nach. Für andere Aufteilungen gibt es die CMD FD-Tools.

`cbmformat` und `cbmforng` von OpenCBM sind nur für die 1541 und dürfen nicht mit FD-Laufwerken benutzt werden.

### Rückgabewerte

`0` Erfolg, `1` Unterschiede oder unlesbare Blöcke (oder Rückfrage nicht bestätigt), `2` Fehler, `3` abgebrochen,
`4` Laufwerk antwortet nicht mehr.

## hdcopy: CMD HD (experimentell)

`hdcopy` kopiert Partitionen einer **CMD HD** als Image auf den PC und zurück. Es benutzt denselben Schnelllader.

> **Achtung:** Beim Schreiben wird der ganze Inhalt der gewählten Partition ersetzt. `hdcopy` fragt vorher nach, außer mit `--yes`. Vorher
> unbedingt mit `--all` eine Sicherung machen.

| Aufgabe | Befehl |
|---|---|
| Partitionen anzeigen | `hdcopy -i 13` |
| Alle Partitionen in einen Ordner sichern | `hdcopy -a 13 D:\HD-Backup` |
| Eine Partition sichern | `hdcopy -p 8 13 spiele.dnp` |
| Image in eine Partition schreiben und prüfen | `hdcopy -p 8 spiele.dnp 13` |
| Partition mit Image vergleichen | `hdcopy -c -p 8 spiele.dnp 13` |
| Leeres Image anlegen | `hdcopy -C 50 "SPIELE,01" spiele.dnp`, siehe [unten](#leere-images-anlegen) |
| Schnelllader testen | `hdcopy -S 13` |

`13` ist die Gerätenummer der HD. Beim Lesen steht sie vor dem Image, beim Schreiben dahinter.

| Partition | Image |
|---|---|
| 1541 | `.d64` (174848 Bytes) |
| 1571 | `.d71` (349696 Bytes) |
| 1581, 1581 CP/M | `.d81` (819200 Bytes) |
| Native | `.dnp`, genau so groß wie die Partition |

**Eigene Native-Images:** `hdcopy -i` zeigt unter `Tracks` die Größe der Partition. Mit `--create` ein leeres Image in
dieser Größe anlegen, zum Beispiel in DirMaster füllen und dann schreiben.

**Sicherung:** `--all` überspringt vorhandene Dateien, eine abgebrochene Sicherung lässt sich also fortsetzen. Für eine
neue Sicherung einen neuen Ordner nehmen. Nicht enthalten sind das HD-DOS und die Partitionstabelle. Zum
Wiederherstellen auf einer neuen Platte braucht man deshalb die HD-Utilities von CMD.

| Option | Bedeutung |
|---|---|
| `-i`, `--info` | Partitionen anzeigen |
| `-a`, `--all` | alle Partitionen in einen Ordner sichern |
| `-p`, `--partition=N` | diese Partition lesen, schreiben oder prüfen (1-254) |
| `-c`, `--check` | Partition mit Image vergleichen, nichts schreiben |
| `-C`, `--create` | leeres Image anlegen |
| `-S`, `--speed-test` | Schnelllader testen, ohne die Platte anzurühren |
| `-P`, `--park` / `-U`, `--unpark` | Köpfe parken / Platte wieder starten |
| `-I`, `--ignore-errors` | beim Lesen unlesbare Blöcke durch leere ersetzen |
| `-t`, `-r`, `-n`, `-q`, `-@`, `-L`, `-h`, `-V` | wie bei `fdcopy` |

**Getestet** an einer echten CMD HD-200 mit HD-DOS V1.92: Komplettsicherung von 11 Partitionen (27,5 MB in 84 Minuten,
keine Fehler), Lesen und Schreiben aller Typen (1541, 1571, 1581, 1581 CP/M und Native). Die Nachbarpartitionen blieben dabei
unverändert, und ein Spiel (Metal Dust) lädt einwandfrei aus einer so beschriebenen Native-Partition.

**Einschränkungen:**

- In Partitionen vom Typ **1581 CP/M** wird der Bootblock (Spur 1, Sektor 0) nicht geschrieben. Auch der normale
  Schreibbefehl des HD-DOS ändert ihn nicht.
- **Parken:** Auf der getesteten HD lief die Platte danach gleich wieder an, auch mit dem Originalprogramm von CMD. Die
  eingebaute Platte parkt laut Handbuch beim Ausschalten von selbst.
- Partitionen anlegen oder löschen kann `hdcopy` nicht, dafür gibt es die HD-Tools von CMD.

## cmdread und cmdwrite: einzelne Dateien

Diese beiden Programme kopieren einzelne Dateien und arbeiten mit **FD-2000, FD-4000 und CMD HD**. Sie erkennen selbst,
welches Laufwerk angeschlossen ist.

| Aufgabe | Befehl |
|---|---|
| Verzeichnis anzeigen | `cmdread -p 8 13` |
| Eine Datei holen | `cmdread -p 8 13 "PACMAN"` |
| Mehrere Dateien in einen Ordner holen | `cmdread -p 8 13 "LEVEL*" D:\Spiele` |
| Unterverzeichnis anzeigen | `cmdread -p 8 13 /ACTION/` |
| Datei aus einem Unterverzeichnis holen | `cmdread -p 8 13 "/ACTION/PACMAN"` |
| Datei schreiben | `cmdwrite -p 8 pacman.prg 13` |
| Mehrere Dateien in ein Unterverzeichnis schreiben | `cmdwrite -p 8 *.prg 13 /ACTION/` |
| Unter anderem Namen schreiben | `cmdwrite -p 8 --name="PACMAN" pm2.prg 13` |
| Vorhandene Datei ersetzen | `cmdwrite -p 8 --replace pacman.prg 13` |
| Schnell schreiben, ohne das DOS (siehe unten) | `cmdwrite -p 8 --fast pacman.prg 13` |
| Dateien löschen | `cmdwrite -p 8 --delete 13 "PAC*"` |
| Unterverzeichnis anlegen | `cmdwrite -p 8 --mkdir 13 /ACTION/` |

`13` ist die Gerätenummer. Ohne `-p` wird die aktuelle Partition benutzt. Bei 1581-Disketten entfällt `-p` immer.

- **Dateitypen:** PRG, SEQ und USR. Beim Lesen kommt die Endung `.prg`, `.seq` oder `.usr` dazu, beim Schreiben bestimmt
  sie den Typ und fällt weg. REL-Dateien werden nicht unterstützt.
- **Namen** werden beim Schreiben in Großbuchstaben umgewandelt und haben höchstens 16 Zeichen. `*` und `?` sind
  Platzhalter. Für einen Schrägstrich in einem Dateinamen `?` benutzen.
- **Sicherheit:** Vorhandene Dateien werden weder am PC noch auf dem Laufwerk einfach überschrieben. `--replace` und
  `--delete` fragen nach, außer mit `--yes`. Jede geschriebene Datei wird zurückgelesen und verglichen, und beim Ersetzen wird die alte erst
  danach gelöscht.
- **Tempo:** Lesen mit dem Schnelllader 5 bis 6 KB/s, Schreiben 0,7 bis 0,9 KB/s. Beim Schreiben verwaltet das DOS des
  Laufwerks alles selbst. Für viele Dateien ist ein ganzes Image mit `fdcopy` oder `hdcopy` schneller.
- **`--fast`** (experimentell) schreibt mit dem Schnelllader direkt auf die Blöcke statt über das DOS des Laufwerks. Zuerst kommen die Daten in
  freie Blöcke und werden geprüft, danach BAM und Verzeichnis. Bei einem Fehler stellt `cmdwrite` den alten Stand wieder her
  oder bittet um ein Validate. Tempo mit Prüfung: 1,5 bis 3,2 KB/s, also etwa zwei- bis viermal so
  schnell. Datum und Uhrzeit der Datei bleiben leer.
- **Unfertige Dateien** (im Verzeichnis mit `*`) löscht `cmdwrite` nicht. Hier hilft das Validate des DOS, zum Beispiel
  `cbmctrl command 13 "V8"` für Partition 8. Danach warten, bis die LED des Laufwerks aus ist. Das kann einige Minuten
  dauern, und so lange antwortet das Laufwerk nicht.

**Getestet** an einer echten CMD HD-200 (HD-DOS V1.92) mit einer Native-Partition: Lesen, Schreiben, Ersetzen und Löschen,
auch in Unterverzeichnissen. An einer FD-2000 (HD-Diskette) und einer FD-4000 (HD- und ED-Diskette) ebenso, mit je einer
1541-, 1571-, Native- und 1581-Partition. `--fast` an allen drei Laufwerken mit Dateien bis 439 KB: Inhalt identisch, und ein
Validate änderte die Zahl der freien Blöcke nicht. 1541-, 1571- und 1581-Partitionen einer CMD HD sind bei
`cmdread` und `cmdwrite` bisher nur in der Simulation getestet.

## Leere Images anlegen

`fdcopy` und `hdcopy` können leere, fertig formatierte Images anlegen, die man zum Beispiel in DirMaster füllt. Die
Endung bestimmt den Typ. Ein Laufwerk ist dafür nicht nötig.

| Befehl | Ergebnis |
|---|---|
| `fdcopy -C "NAME,01" neu.d64` | 1541, 664 Blöcke frei |
| `fdcopy -C "NAME,01" neu.d71` | 1571, 1328 Blöcke frei |
| `fdcopy -C "NAME,01" neu.d81` | 1581, 3160 Blöcke frei |
| `fdcopy -C "NAME,01" neu.d2m` | HD-Diskette, eine Native-Partition (ebenso `.d1m`, `.d4m`) |
| `fdcopy -C 1581 "NAME,01" neu.d2m` | HD-Diskette, zwei 1581-Partitionen (`.d1m` eine, `.d4m` vier) |
| `hdcopy -C 50 "NAME,01" neu.dnp` | Native-Partition mit 50 Spuren, Größe siehe `hdcopy -i` |

Die ID nach dem Komma kann entfallen. Vorhandene Dateien werden nie überschrieben.

## Geschwindigkeit

Gemessene Zeiten in Minuten für volle Disketten:

| Laufwerk, Diskette | Schreiben | Prüfen | Einlesen | Formatieren |
|---|---|---|---|---|
| FD-4000, ED (12800 Blöcke) | 11:14 | 2:59 | 9:04 | 1:25 |
| FD-2000, HD (6400 Blöcke) | 5:59 | 1:54 | 5:04 | 1:25 |
| `.d81` auf DD (3200 Blöcke) | 3:18 (FD-4000) | 1:10 | 2:40 (FD-2000) | 1:39 (FD-4000), 1:22 (FD-2000) |

Zum Vergleich: Mit dem Standardprotokoll (rund 0,7 KB/s statt 7 KB/s) dauert eine volle ED-Diskette 76 Minuten beim
Schreiben und 78 Minuten beim Vergleichen.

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
| Gemischte Partitionen anlegen (1541, 1571, Native, 1581) | ja (HD und ED), geschrieben und geprüft | ja (HD), geschrieben, geprüft und eingelesen, identisch mit dem Original-Image | ja |

**Praxistest:** Ein Spiel (Metal Dust) lädt auf echter Hardware einwandfrei von ED-, HD- und DD-Disketten, die mit
fdcopy geschrieben wurden.

Rückmeldungen sind willkommen.

### Bekannte Einschränkungen

- **Eigene Aufteilungen:** Alles außer einer großen Native-Partition oder reinen 1581-Partitionen legt fdcopy an,
  indem es die Partitionstabelle im Systembereich der Diskette direkt schreibt. Die Tabelle wird vor und nach dem
  Schreiben geprüft. Eventuell muss die Diskette kurz herausgenommen und wieder eingelegt werden, damit das Laufwerk
  die neue Tabelle einliest. Das funktioniert an einer echten FD-2000 und FD-4000 mit HD-Disketten und an der FD-4000 mit
  ED-Disketten. Auf DD-Disketten sind gemischte Aufteilungen noch nicht bestätigt. Passen die Partitionen auf der Diskette schon zum
  Image, schreibt fdcopy sie ohne Formatieren.
- **Systembereich:** Die Inhalte der Partitionen werden Block für Block kopiert, der Systembereich nicht. Beim Einlesen
  wird er aus der Partitionsliste nachgebaut.
- **Nicht getestet** sind außerdem ältere Laufwerks-Firmware als V1.40, andere Adapter als der ZoomFloppy und
  beschädigte Disketten.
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

## So funktioniert es

- Blöcke werden mit den Aufträgen des Laufwerks (Job Queue, `$80` lesen, `$90` schreiben) über logische Spur und
  Sektor innerhalb einer Partition gelesen und geschrieben, wie im CMD-FD-Handbuch beschrieben.
- Der Schnelllader kommt in freien Speicher des Laufwerks ab `$3800` und wird mit `M-E` gestartet. Er benutzt das
  Protokoll `serial2`, das die Original-Firmware des xum1541 schon kann. Jedes Paket aus bis zu vier Blöcken hat eine
  Prüfsumme.
- Beim Prüfen berechnet ein kleines Programm im Laufwerk für jeden Block eine CRC-16, nur Prüfsummen gehen über das
  Kabel. Vorher werden drei Blöcke zum Abgleich normal gelesen.
- Das FD-Laufwerk liest nach dem Schreiben normalerweise alles zurück. Prüft fdcopy die Diskette ohnehin, schaltet es
  das beim Schreiben ab (`U0>V0`) und danach wieder ein. Mit `--no-verify` bleibt es eingeschaltet.
- Die Partitionstabelle liegt auf der physischen Spur 80 hinter den Daten. Der Zugriff erfolgt mit den Aufträgen
  `$FC` und `$FE`.

## Selbst übersetzen

Nur nötig, wenn man etwas ändern will:

```
make -C src            # braucht mingw-w64 (x86_64-w64-mingw32-gcc)
make -C src turbo      # nach Änderungen an turbo.s oder check.s; braucht cc65 und Python 3
```

Die Tests laufen unter Linux ohne Laufwerk (gcc; `pip install py65` für die Simulation des Laufwerkscodes):

```
python3 tests/run-tests.py
```

| Pfad | Inhalt |
|---|---|
| `src/fdcopy.c` | das Programm |
| `src/fdformat.c` | fdformat, benutzt die Laufwerksfunktionen aus `fdcopy.c` |
| `src/hdcopy.c` | hdcopy, benutzt die Laufwerksfunktionen aus `fdcopy.c` |
| `src/cmdread.c`, `src/cmdwrite.c` | cmdread und cmdwrite, ebenso |
| `src/turbo.s` | Schnelllader, 65C02-Code für FD und HD |
| `src/check.s` | schnelle Prüfung, 65C02-Code für das Laufwerk |
| `src/turbo_inc.h`, `src/turbohd_inc.h` | übersetzter Laufwerkscode, erzeugt von `src/mkturbo.py` |
| `tests/` | simuliertes Laufwerk und Tests |
| `bin/` | fertige Windows-Programme |

## Lizenz und Quellen

GNU General Public License, Version 2 oder später, siehe [LICENSE](LICENSE). Das ist auch die Lizenz von OpenCBM.

- Die Sende- und Empfangsroutinen des Schnellladers stammen aus [OpenCBM](https://github.com/OpenCBM/OpenCBM),
  Copyright 1999 Michael Klein (BSD-Lizenz, Hinweis in [`src/turbo.s`](src/turbo.s)).
- Die Belegung der Anschlüsse der FD-Laufwerke stammt aus dem Quelltext des Emulators
  [VICE](https://vice-emu.sourceforge.io/).
- Das Programm wurde mit Hilfe von Claude (Anthropic) entwickelt.

fdcopy steht in keiner Verbindung zu CMD oder dem OpenCBM-Projekt. Benutzung ohne Gewähr: Bitte Sicherungen der
Disketten aufbewahren.
