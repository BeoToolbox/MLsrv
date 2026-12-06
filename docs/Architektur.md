# Architektur MLsrv

Stand 2026-12-05, vom Auftraggeber so vereinbart.

## Zweck

Das Original BeoIpcML.exe erreicht die BeoPort-Box über den eigenen Kerneltreiber `beopcusb.sys` (2002, kein ARM64).
Der Nachbau ersetzt diesen Zugang durch WinUSB (Windows) bzw. libusb (Linux, macOS). Alles andere ist 1:1 das Original.

## Regeln

1. **MLsrv ist BeoIpcML 1:1 mit öffentlichen Methoden.** MLsrv enthält die ML-Units des Originals mit ihren
   öffentlichen Methoden, nicht weniger und nichts dazu. Code wird nicht für Tests umgebaut. Tests richten sich nach
   dem Original.
2. **Beide MLsrv haben dasselbe Interface**, egal in welcher Sprache: C# (`dotnet/src/MLsrv`) und C++ (`cpp`). Die
   C-Schnittstelle `mlsrv.h` (C++) hat: alle öffentlichen Member, alle öffentlichen
   Konstruktoren, die es im Original gibt (dazu Settings und TTimer), öffentliche Enums und Konstanten. Ausnahmen verlassen sie
   nicht; die Meldung gibt `mlsrv_LastError` (`mlsrvcontrol_LastError`).
3. **`mlsrv.dll` ist vollständig**: Sie enthält alle öffentlichen Methoden und darf unübersichtlich sein.
4. **`mlsrvcontrol.dll` ist einfach.** Andere Programme benutzen sie über `mlsrvcontrol.h`. Intern verwendet sie
   `mlsrv.dll` über `mlsrv.h`. Der Kern existiert einmal, in `mlsrv.dll`.
5. Das Original-Binary ist maßgeblich. Fehlende Original-Zustände werden nachgebaut, nicht umgangen.

## Was MLsrv über das Original hinaus hat (vereinbart)

| Ersatz für | Im Nachbau | Grund |
|---|---|---|
| Windows-Registry | `TMLserverSettings` (Load, ValueExists, ReadInteger, WriteInteger, ReadBinary, WriteBinary) | MLsrv liest selbst keine Werte, der Host reicht sie herein |
| Windows-Message-Queue: WM_TIMER | `TTimer.ProcessTimers`, `TTimer.NextDue` | Jemand muss die fälligen Timer auslösen und weiß so, wie lange er warten darf |
| Windows-Message-Queue: Meldungen des USB-Lese-Threads | `TUSBMLproxy.Poll` | Jemand muss die Box lesen |
| `beopcusb.sys`, `TMLServerWDM` und sein Lese-Thread (24 Prozeduren 0x41c5f5c..0x41c7554, jede im Quelltext ihrem Ersatz zugeordnet) | USB-Zugriff über WinUSB/libusb in `TMLServerWDM` | Zweck des Projekts |
| (kein Original-Gegenstück) | `TMLcentralSources.OriginalCompatibility` (Standard aus: der PC folgt einem Quellwechsel am Master) | Vom Auftraggeber gewünschtes Verhalten; `true` = wie das Original |

Nicht nachgebaut: `TRS232MLproxy` (Unit 0x41c84d0). Er braucht den Win9x-Treiber `\\.\VML_L2D.VXD` und wird
im Original unter NT nie angelegt.

MLsrv hat keinen eigenen Thread. Wie im Original die Message-Loop der EXE treibt der Host MLsrv an, über
`ProcessTimers`, `NextDue` und `Poll`.

## MLsrvControl

- Thread, Befehlswarteschlange und Antrieb (`ProcessTimers`, `Poll`) liegen in MLsrvControl.
- Einfache Befehle (Play, Number, Key, Standby, Lautstärke …), Abfragen und Ereignisse.
- Programme wie BeoControl, der BeoIpcML-Nachbau und BeoPort.Cli bekommen den Thread über MLsrvControl. Für alles
  Weitere greifen sie über `Admin` direkt auf MLsrv zu, und zwar im Thread von MLsrvControl.

## Umbau (Stand)

1. Gegenrichtung prüfen: Original-Methoden der ML-Units, die in C# fehlen, ergänzen.
2. C#-MLsrv: Die Telegramm-Hilfsmethoden ohne Original-Entsprechung (`…Telegram`, `HexText`, `Finish`, `Parse`,
   `ToBytes`) kommen zurück in die Original-Methoden. Thread und Warteschlange kommen raus.
3. C#-MLsrvControl: übernimmt Thread, Warteschlange und Antrieb.
4. C++ wird genauso aufgebaut. `mlsrv.h` enthält alle öffentlichen Methoden. `mlsrvcontrol`
   bekommt den Thread.
5. Nutzer anpassen: BeoIpcML-Nachbau, beide BeoPort.Cli, BeoControl `Pc2Device`.
