# BeoPort / BeoLink PC 2 – USB-Protokoll

Stand: 2026-11-29. Quelle: statische Analyse mit REA (Ghidra 12.2) der ausgelieferten Dateien im Ordner `BeoPort`. Nichts davon wurde an echter Hardware beobachtet.

Analysierte Dateien:

| Datei | SHA-256 |
|---|---|
| `beopcusb.sys` | `0df2af8c99be1c726ddc312e3a9a79f285b95afecd007f47cdd40c38dcab6505` |
| `BeoIpcML.exe` | `4549062163f98cc37aebd1ca30c454d0432e1df57c65bd07b92b6d995f245a50` |

## 1. Gerät und Treiber

| Fakt | Wert |
|---|---|
| USB-ID | `VID_0CD4&PID_0101` („BeoLink PC 2") |
| Treiber | `beopcusb.sys`, 32-Bit x86, Version 3.0.0.1 (2002), entwickelt von Amplex |
| Interface-GUID | `0d3cb1c9-9cc6-46e2-9210-78e802c65e8e` |
| Herkunft | angepasstes Microsoft-DDK-Beispiel „BulkUsb" (Strings `BulkUsbEnable`, `SERVICES\BULKUSB\Parameters`) |

Der Treiber enthält kein eigenes Protokoll, er reicht Daten nur durch:

- Lesen/Schreiben ist nur auf Interrupt-Pipes erlaubt (Pipe-Typ 3), maximal 0x10000 Byte pro Anfrage, intern in Stücken zu 0x400 Byte.
- IOCTLs: `0x220000` Config-Deskriptor lesen, `0x220004` Geräte-Reset, `0x220008` Pipe-Reset.

Folge für den Nachbau: Ein eigener Kernel-Treiber ist nicht nötig, libusb reicht.

## 2. Verbindung (BeoIpcML.exe)

- Gerätepfad wird über die Interface-GUID gesucht (`SetupDiGetClassDevsA` usw.).
- Geöffnet werden drei Handles: das Gerät selbst, `<Pfad>\PIPE01` und `<Pfad>\PIPE00`.
- **Lesen:** eigener Thread, `ReadFileEx` auf `\PIPE00`.
- **Schreiben:** `WriteFile` (überlappend, mit Timeout) auf `\PIPE01`. Bei Fehler wird einmal wiederholt.

Config-Deskriptor, an der echten Box gelesen (2026-11-29, Geräte-Revision 0100):

| Endpunkt | Richtung | Typ | MaxPacket | Interval |
|---|---|---|---|---|
| `0x81` | IN (Box → PC) | Interrupt | 9 Byte | 10 |
| `0x01` | OUT (PC → Box) | Interrupt | 9 Byte | 10 |

Eine Konfiguration, ein Interface (Klasse `0xFF`, herstellerspezifisch). Das passt zu `PIPE00` = lesen und `PIPE01` = schreiben. Telegramme über 9 Byte verteilen sich auf mehrere Pakete und müssen beim Lesen anhand von Start, Länge und Ende zusammengesetzt werden (Annahme, noch nicht beobachtet).

Unter Windows (auch ARM64) genügt der mitgelieferte generische Treiber „WinUsb-Gerät", von Hand im Geräte-Manager zugewiesen.

## 3. Telegramm-Rahmen

Gilt für beide Richtungen.

| Byte | Inhalt |
|---|---|
| 0 | Start `0x60` |
| 1 | Länge = Gesamtlänge − 3 (= Nutzdaten + 1) |
| 2 | Service (obere 3 Bit) \| Objekt (untere 5 Bit) |
| 3 … n−2 | Nutzdaten |
| n−1 | Ende `0x61` |

Mindestlänge beim Empfang: 5 Byte im Handler (`FUN_041cec54`), 4 Byte im Debug-Formatierer (`FUN_041cb0ec`).

### Services (Byte 2 & 0xE0)

| Code | Name |
|---|---|
| `0x00` | INF |
| `0x20` | RD |
| `0x40` | RDS |
| `0x80` | STR |
| `0xA0` | STP |
| `0xE0` | WR |

Beim Empfang akzeptiert der Handler nur INF und RDS.

### Objekte (Byte 2 & 0x1F)

| Code | Name | Code | Name | Code | Name |
|---|---|---|---|---|---|
| `0x00` | ML | `0x0A` | PowerLink | `0x14` | FlashExtended |
| `0x01` | MLstatus | `0x0B` | Volume | `0x15` | PowerState |
| `0x02` | IR | `0x0C` | Bass | `0x16` | Option |
| `0x03` | Sound | `0x0D` | Treble | `0x19` | FanControl |
| `0x04` | Key | `0x0E` | Balance | `0x1A` | PLLinkData |
| `0x05` | SoundSW | `0x0F` | Loudness | `0x1C` | FanStatus |
| `0x06` | HeadPhoneSwitch | `0x10` | Flash | `0x1D` | UserSound |
| `0x07` | Device | `0x11` | Debug | | |
| `0x08` | Regs | `0x12` | HeadPhoneMute | | |
| `0x09` | Versions | `0x13` | DeviceID | | |

Tabellen im Binary: Service-Codes `0x421a784`, Objekt-Codes `0x421a7a8`.

## 4. Initialisierung nach dem Verbinden

| Schritt | Telegramm | Bedeutung |
|---|---|---|
| 1 | – | Wartezeit per Timer („INITIALISING: START DELAY") |
| 2 | `60 03 80 xx yy 61` | `STR`/`ML`: Master Link starten. `xx` = Konfigurationsbyte (Objektfeld +0x49), `yy` = `00` oder `FF` (abhängig von Feld +0x48) |
| 3 | Box → PC: `MLstatus` | |
| 4 | `60 01 29 61` | `RD`/`Versions`: Firmware-Version abfragen |
| 5 | Box → PC: `Versions` | Version < `0x30`: Meldung „firmware version is too low" |
| 6 | `60 nn F6 … 61` | `WR`/`Option`, nur ab Firmware `0x75` |
| 7 | – | bereit („INITIALISING: READY") |

Vor Schritt 7 werden nur `MLstatus` und `Versions` verarbeitet, alles andere wird ignoriert.

Options-Nutzdaten in Schritt 6 je nach Einstellung (Objektfeld +0x7e):

| Einstellung | Nutzdaten |
|---|---|
| 1 | `02 C0 C1 80` |
| 2 | `01 00 00 00` |
| 3 | `00 82 80 83` |
| 4 | `10 C1 80 83 04` |
| 5 | `10 C1 80 83 05` |
| 6 | `10 C1 80 83 06` |
| 7 | `10 80 80 83 07` |
| 8 | `10 C1 80 83 08` |

Weitere Beobachtungen:

- `Device`-Telegramm mit Wert `00`: Box hat sich selbst zurückgesetzt, die Initialisierung startet neu.
- `WR`/`ML`-Telegramme (Master-Link-Daten) gehen beim Senden über eine Warteschlange, nicht direkt auf die Pipe.

### Herkunft der Parameter in Schritt 2

- `xx` ist die Master-Link-Knotenadresse des PCs. Das Original liest sie aus dem Registry-Wert `LastLegalAdr` unter `HKLM\SOFTWARE\Bang & Olufsen\BeoLink PC`; ist er nicht im Bereich `0x01`–`0x7F`, wird `0x29` gesetzt (bei `SystemConfiguration` 4–7 stattdessen `0x01`).
- `yy` ist `0x00`: Das zugehörige Feld wird beim Erzeugen fest mit 1 belegt.

### Beobachtung an der echten Box (2026-11-29, BeoPort.Cli)

| Zeit | Richtung | Bytes | Bedeutung |
|---|---|---|---|
| 0 ms | TX | `60 03 80 29 00 61` | `STR`/`ML`, Knotenadresse `0x29` |
| 35 ms | RX | `60 05 49 01 30 01 03 61` | `RDS`/`Versions`, Daten `01 30 01 03` → Firmware `0x0130` (passt zu `V0130` in `BLA_USB2.hex`) |
| 4235 ms | RX | `60 04 01 01 01 29 61` | `INF`/`MLstatus`, Daten `01 01 29`, letztes Byte = Knotenadresse |
| 5238 ms | TX | `60 01 29 61` | `RD`/`Versions` |
| 5259 ms | RX | `60 05 49 01 30 01 03 61` | `RDS`/`Versions` |

- Vor dem ML-Start blieb `RD`/`Versions` ohne Antwort (10 s gewartet).
- Jedes Telegramm kam in einem einzelnen Paket an (alle ≤ 9 Byte).
- `WR`/`Option` wurde nicht gesendet.

Zweiter Lauf, Box an der Anlage angeschlossen:

| Bytes | Bedeutung |
|---|---|
| `60 04 01 01 01 2A 61` | `INF`/`MLstatus`: Die Box meldet jetzt Knotenadresse `0x2A`, obwohl `0x29` angefragt war |
| `60 04 41 01 01 2A 61` | `RDS`/`MLstatus`, gleiche Daten |
| `60 0C 00 80 0C 01 5E FF 00 00 12 01 04 0C 61` | `INF`/`ML`: Knoten `0x0C` an ALL, Typ `0x5E`, Payload-Typ `0x0012`, PCnt 1, Payload `04 0C`; kommt etwa alle 6 s |

- Im ML-Telegramm ist Byte 0 das Ziel und Byte 1 der Absender (Rundruf-Adresse `0x80` steht in Byte 0).
- Das 15-Byte-Telegramm kam über zwei USB-Pakete; das Zusammensetzen über Start und Längenbyte funktioniert.
- Die Payload hat PCnt + 1 Bytes.

Dritter Lauf (90 s), währenddessen an der Anlage: Radio ein, zweimal lauter, Quellenwechsel, Standby. Empfangen wurde ausschließlich der Rundruf von Knoten `0x0C`. Ohne `WR`/`Option` reicht die Box diese Vorgänge also nicht durch.

Vierter Lauf (90 s) mit `60 05 F6 00 82 80 83 61` (Variante 3) nach dem Start, gleiche Aktionen an der Anlage: wieder nur der Rundruf von Knoten `0x0C`, keine Antwort auf das Options-Telegramm.

Fünfter Lauf (90 s) mit `60 05 F6 02 C0 C1 80 61` (Variante 1, Option 2), gleiche Aktionen: Zusätzlich zum Rundruf kommt jetzt alle 6 s

`60 0E 00 C1 0C 01 0B 00 00 00 04 03 04 09 01 00 61` – Knoten `0x0C` an AM (`0xC1`), Typ `0x0B`, Payload-Typ `0x0004` (LINK_INFO_COMMAND_0), PCnt 3, Payload `04 09 01 00`.

Damit ist belegt, dass die Options-Nutzdaten den Empfang steuern: Erst mit `C1` in der Liste reicht die Box an AM adressierte Telegramme durch. Zu Radio, Lautstärke, Quellenwechsel und Standby kam weiterhin nichts; die Adresse `0x83` (ALL_SOURCE_USERS) war in diesem Lauf nicht in der Liste.

Sechster Lauf (90 s) mit `60 06 F6 10 C1 80 83 05 61` (Variante 5: AM, ALL, ALL_SOURCE_USERS), gleiche Aktionen: Es kamen nur die beiden bekannten 6-Sekunden-Telegramme von Knoten `0x0C` (je 15-mal) und einmalig direkt nach dem Start

`60 10 00 80 0C 01 5E 00 00 00 08 05 01 0C 63 F7 27 84 61` – Knoten `0x0C` an ALL, Typ `0x5E`, Payload-Typ `0x0008`, PCnt 5, Payload `01 0C 63 F7 27 84`.

Auch mit `0x83` im Filter erscheinen Radio, Lautstärke, Quellenwechsel und Standby nicht. Diese Vorgänge erzeugen an dieser Anlage offenbar keinen Verkehr, den die Box als reiner Mithörer zu sehen bekommt.

Zur Deutung der Bytes: Die Options-Nutzdaten sind ein Empfangsfilter. Die Bytes nach dem ersten sehen wie Knotenadressen aus (`C0` VM, `C1` AM, `80` ALL, `83` ALL_SOURCE_USERS), das erste Byte wie die B&O-Option des PCs (`00`, `01`, `02`, `10`).

## 4a. Direkte Box-Befehle des Originals (ohne Master Link)

Aus allen Sendeaufrufen in `BeoIpcML.exe` mit festem Service und Objekt (Byte-Scan, nicht einzeln dekompiliert):

| USB-Byte 2 | Service/Objekt | Daten im Original | Fundstelle |
|---|---|---|---|
| `F1` | `WR`/`Debug` | keine; beim USB-Verbinden („Transmitting cUPsrvWR,cUPobjDebug telegram to BLActive") | `0x41cbd1d` |
| `F1` | `WR`/`Debug` | `35` bzw. `32 13 D0` / `32 13 D6` | `0x4207ba5` ff. |
| `A7` | `STP`/`Device` | keine | `0x41ccb0a` |
| `E7` | `WR`/`Device` | `00` oder `01` | `0x41e80c7`, `0x41e76bb` |
| `EA` | `WR`/`PowerLink` | `FF`, `00`, `80`, `81` | `0x41e7f41`, `0x41e800d`, `0x41e768f` |
| `E5` | `WR`/`SoundSW` | 4 Bytes aus Parametern | `0x41e7c35` |
| `E3` | `WR`/`Sound` | 4 Bytes aus Parametern | `0x41e79a7` |
| `EB` | `WR`/`Volume` | `80`, `81`, `82`, `83` oder ein Wert | `0x41e7cb7` ff., `0x41e7829` |
| `EC`/`ED`/`EE` | `WR`/`Bass`, `Treble`, `Balance` | `80`, `81` oder ein Wert | `0x41e7d7f` ff. |
| `EF` | `WR`/`Loudness` | `FF` oder `00` | `0x41e78e2` |
| `F2` | `WR`/`HeadPhoneMute` | ein Byte | `0x41e7661` |
| `23`, `26` | `RD`/`Sound`, `RD`/`HeadPhoneSwitch` | keine | `0x41e77ce`, `0x41e76e1` |
| `33` | `RD`/`DeviceID` | keine | `0x41cff82` |
| `95` | `STR`/`PowerState` | keine | `0x41d0063` |
| `24` / `E4` | `RD`/`Key`, `WR`/`Key` | keine / `01` | `0x41d3098`, `0x41d32d8` |

BeoControl verwendet davon `F1` (als „INIT"), `A7`, `E7`, `EA`, `E5`, `E3`, `EB` mit denselben Konstanten. Die Bedeutung der einzelnen Werte (z. B. `EA FF` = Lautsprecher ein, `E5 04 …` = Ton vom Master Link) stammt aus BeoControl und ist im Original noch nicht nachvollzogen.

Abweichung meines bisherigen Ablaufs vom Original: `WR`/`Debug` beim Verbinden habe ich nie gesendet.

### Stand „alles aus dem Original" (Vorgabe des Besitzers, 2026-11-29)

Die Klang- und Lautsprecher-Befehle gehören im Original zur Klasse `TBOaudio` (ab `0x41e695f`; Registry-Werte `DefaultVolume`, `DefaultBalance`, `DefaultBass`, `DefaultTreble`, `DefaultLoudness`, `MixerMuteTime`, `MixerPriority`).

| Befehl im Nachbau | Im Original belegt | Noch offen |
|---|---|---|
| `EA FF` / `EA 00` | ja: Funktion mit Text „We now set FfPowerLinkPower", wahr → `FF`, falsch → `00` (`0x41e7efc`) | – |
| `EA 80` / `EA 81` | Konstanten und Richtung (wahr → `80`, falsch → `81`) in zwei Funktionen (`0x41e7fe8`, `0x41e8038`) | Name und Bedeutung (Mute?) |
| `E7 00` / `E7 01` | Konstanten und Richtung (wahr → `00`, falsch → `01`) (`0x41e80a8`) | Name und Bedeutung |
| `E5 04 00 00 00`, `E5 00 00 00 01` | ja, siehe unten | Name der Zustände, aus denen Byte 0 und 1 entstehen |
| `E3 vol bass höhen balance` | ja, siehe unten | Balance nur durch Ausschluss zugeordnet |

`WR`/`Sound` (`E3`), Funktion `0x41e7904`, aus Rohbytes:

- Byte 0: Lautstärke, begrenzt auf den Bereich der Felder +0x65…+0x66, sonst Standardwert (+0x60). Ist Feld +0x77 gleich 0, wird das unterste Bit gelöscht (nur gerade Werte). Ist der Loudness-Parameter gesetzt, kommt Bit 7 (`0x80`) dazu.
- Byte 1: Bass, begrenzt auf +0x69…+0x6A, sonst Standard (+0x62).
- Byte 2: Höhen, begrenzt auf +0x6B…+0x6C, sonst Standard (+0x63).
- Byte 3: vierter Parameter ohne Begrenzung an dieser Stelle; nach Ausschluss die Balance (Standardfeld +0x61, Registry-Reihenfolge `DefaultVolume`, `DefaultBalance`, `DefaultBass`, `DefaultTreble`).

`WR`/`SoundSW` (`E5`), Funktion `0x41e7bf8` (Methodentabelle `0x41e68c4`, Slot `0x7C`), Bytes werden unverändert aus vier Parametern gesendet und in den Feldern +0x6E…+0x71 gemerkt; Anfangszustand `00 00 00 01`. Berechnet werden sie in der Funktion um `0x42122b0`:

- Byte 0: `04`, wenn ein bestimmter Zustand gesetzt ist; sonst `01`, wenn einer von zwei anderen gesetzt ist; sonst `00`. Nach BeoControl: `04` = Ton vom Master Link, `01` = lokaler Ton des PCs.
- Byte 1: ein weiterer Zustand (nach BeoControl: Verteilen auf den Master Link).
- Byte 2: bleibt, wie es zuletzt war (anfangs `00`).
- Byte 3: `00` beim Einschalten, `01` beim Ausschalten.

An der Anlage geprüft (2026-11-29): Mit dem Ausschalten nur über `E5 00 00 00 01` und `E7 01` fällt das Lautsprecher-Relais der Box ab; `EA 80` und `EA 00` sind dafür nicht nötig.

Reihenfolge im Original beim Einschalten: `E7 00` (nur wenn der Ton noch aus war), danach ein Aufruf über Slot `0x78` (nicht untersucht, vermutlich die Klangwerte), `E5 …`, `EA FF`, `EA 81`. Beim Ausschalten an dieser Stelle: `E5 00 00 00 01`, dann `E7 01`; `EA 80` und `EA 00` sendet das Original dort nicht, sie kommen in `TBOaudio.Initialize` vor.
| HardStandby `… 02 01 00` | ja: erstes Byte Audio-, zweites Video-Verbindung | – |
| Zustand `05` in LINK_CONNECT_STATUS, Quelle/Programm in `0x82` | ja, siehe „Auswertung der Status-Telegramme im Original" | Verhalten des Originals bei Quellenwechsel am Master (zentrale Routine `0x41d9e30`, `TMLlistenInDevice`) |
| `F1` beim Verbinden | ja, Original sendet es (`0x41cbd1d`) | im Nachbau noch nicht eingebaut |
| Knotenadresse | Original liest `LastLegalAdr` aus der Registry, Standard `0x29` | Nachbau nutzt fest `0x29`; plattformunabhängige Ablage offen |

## 4b. Kommunikation zwischen den Original-Programmen (BeoIpc)

Stand: nur Namen und Importe gesichtet (Texte in `BeoIpcML.exe` und `BeoPlayer.exe`), kein Code dekompiliert.

- Gemeinsame Quelldatei `D:\Source\Trunk\SharedIpc\BeoIpc\BeoIPC.pas`, in beide Programme einkompiliert. Klassen: `TBeoIpc`, `TBeoIpcClient`, `TBeoIpcClientParameter(s)`, `TBeoIpcCommands`, `TBeoIpcCommandItem` (mit `CommandName`), `TBeoIpcNameItem`, `TBeoIpcDispatchEvent`.
- Transport: zwei registrierte Fensternachrichten `WM_BEOIPC_CALL` und `WM_BEOIPC_NOTIFY` (`RegisterWindowMessageA`, `SendMessageTimeoutA`, `PostMessageA`) und gemeinsamer Speicher (`CreateFileMappingA`, `MapViewOfFile`) mit Namen der Form `BeoIpc.a.…`, `BeoIpc.e.…`, auch `Global\BeoIpc.a.…`. Nachrichtentyp `PBeoIpcMessage`.
- Registry `\Software\Bang & Olufsen\BeoIpc\…`, Mutex `MutexBeoIpcMLRunning`.
- Darauf aufbauend in `BeoIpcML.exe`: `TIpcSystem`, `TIpcSource`, `TIpcSourceProxy`, `TIpcSourceControlProxy`, `TIpcCommandHookProxy`; in `BeoPlayer.exe`: `TIpcSystem`, `TIpcSystemProxy`, `TIpcPcSystem`, `TIpcSourceProxy`, `TIpcSourceControl`.
- `BeoIpcML.exe` exportiert selbst nur Fehlerprotokoll-Funktionen (EurekaLog); die Programmschnittstelle ist allein diese Befehls-Kommunikation.
- `BeoMediaCommunication.bpl` ist ein allgemeines Hilfspaket (Netzwerk, Registry, `TBeoMessageWindow`, `TBeoMutex`), nicht die Schnittstellendefinition.

Veröffentlichte Eigenschaften laut Typinformation: `TBeoIpcClient` hat `ClientName`, `ClientTypes`, `Commands`, `Ipc`, `OnDispatch`, `OnOpen`, `OnClose`; `TBeoIpcCommandItem` hat `CommandName` und `OnDispatch`. Die Befehle stehen nicht in Formular-Ressourcen, sondern werden im Code als Namen angelegt.

Wortschatz der Schnittstelle: 193 verschiedene Bezeichner-Konstanten im IPC-Teil von `BeoIpcML.exe` (`0x41ea000`–`0x4206000`). Die Gruppierung unten ist nach dem Namen vorgenommen, nicht aus dem Code belegt; welcher Befehl zu welchem Teilnehmer gehört und welche Parameter er hat, ist offen.

| Gruppe | Namen |
|---|---|
| Teilnehmer | `System`, `Sound`, `Audio`, `Video`, `Picture`, `Display`, `Source`, `SourceProxy`, `SourceControl`, `SourceControlProxy`, `PcCommandHook`, `Timer`, `Debug`, `Application` |
| Master-Link-Quellen | `MlRadio`, `MlCd`, `MlAtape`, `MlAaux`, `MlTv`, `MlSat`, `MlDvd`, `MlVaux`, `MlVTape`, `MlVTape2`, `MlDoorcam`, `MlTvLinkFrequency` |
| PC-Quellen | `PcCd`, `PcNetMusic`, `PcNetRadio`, `PcPc`, `PcPhoto`, `PcTv`, `PcVideo`, `PcWeb`, `PcNavigator` |
| Ein/Aus | `Activate`, `Deactivate`, `Reactivate`, `Standby`, `AllStandby`, `ShutDown`, `Release`, `ListenIn`, `MuteListenIn`, `Open`, `Close`, `ReOpen`, `SourceOpen` |
| Bedienung | `Play`, `Stop`, `Pause`, `Wind`, `Rewind`, `StepUp`, `StepDown`, `Digit`, `ShiftDigit`, `Record`, `Random`, `Repeat`, `Menu`, `Exit`, `ControlRed`, `ControlGreen`, `ControlYellow`, `ControlBlue`, `PlayFile`, `Position`, `Track`, `DeviceIRCommand` |
| Klang | `VolumeUp`, `VolumeDown`, `VolumeDn`, `VolumeChange`, `LastVolume`, `BassUp`, `BassDown`, `BassChange`, `TrebleUp`, `TrebelDown`, `TrebleChange`, `BalanceLeft`, `BalanceRight`, `BalanceChange`, `Loudness`, `LoudnessChange`, `MuteSpeaker`, `MuteHeadphone`, `SaveSound`, `RestoreSound`, `DeactivateSound` |
| System | `Option`, `Language`, `Version`, `MLServerIsRunning`, `AMExist`, `DebugMasterLink`, `DebugMasterLinkReceive`, `DebugMasterLinkTransmit`, `PrepareForFlash`, `RunFlash`, `ActivateNewFlash`, `RequestOnScreenCapabilities`, `AudioVideoSourceSystemStatus` |
| Zustände/Meldungen | `Active`, `Distributing`, `LocallySelected`, `Focused`, `Status`, `StatusTag`, `OnStatus`, `OnStatusTag`, `OnSound`, `OnAudio`, `OnVideo`, `OnPicture`, `OnDisplay`, `OnOption`, `OnActivator`, `OnDistributing`, `OnLocallySelected`, `OnMLServerIsRunning`, `OnVideoSource`, `OnSpeakerMode`, `OnSoundReset`, `OnTimer`, `OnDied`, `OnAttach`, `OnDetach`, `OnCall`, `OnNotify`, `OnResult`, `OnProperty`, `OnOpen`, `OnClose`, `OnBeforeOpen`, `OnBeforeClose` |

Zustandsnamen des Geräte-Automaten (Typinformation bei `0x41c5400`), in dieser Reihenfolge:

- Zustände: `Idle`, `SourceSelect`, `SourceUnselect`, `ListenIn`, `SourceControl`, `RealHardStandby`, `HardStandby`, `SoftStandby`, `AllStandby`, `ShutDown`.
- Unterzustände: `Idle`, `KeyTransfer`, `MasterExist`, `LinkLogQuery`, `ActiveSourceLogQuery`, `WaitLCSresult`, `WaitUpdSrcUsers`, `DisconnectListeners`.
- Ereignisse: `Begin`, `KeyGrant`, `KeyDenied`, `MasterExist`, `MasterNoExist`, `LinkLogReady`, `LinkLogFail`, `ActiveSourceLogReady`, `ActiveSourceLogFail`, … `DisconnectNext`, `DisconnectFail`, `RecordLock`.

Das passt zu den dekompilierten Automaten: Die Quellenwahl ist Zustand 1 (`SourceSelect`), ihr Unterzustand 5 (`WaitLCSresult`) wartet auf das LINK_CONNECT_STATUS.

Anmeldung der Teilnehmer, auf dem Rechner des Besitzers vorgefunden (2026-11-29, nur gelesen): `HKCU\Software\Bang & Olufsen\BeoIpc\BeoLinkPC\<Teilnehmer>` mit den Werten `Application` (Pfad des Programms) und `Parameters`.

| Teilnehmer | Programm |
|---|---|
| `MlAaux`, `MlAtape`, `MlCd`, `MlDoorcam`, `MlDvd`, `MlRadio`, `MlSat`, `MlTv`, `MlVaux`, `MlVTape`, `MlVTape2`, `PcPc`, `PcTv` | `BEOIPCML.EXE` |
| `SourceControl`, `Tobler` | `BEOPLAYER.EXE` |
| `PcCd` / `PcCdConfig` | `BEOPCCD.EXE` / `BEOPCCDCONFIG.EXE` |
| `PcNetMusic`, `PcNetRadio`, `PcPhoto` | `BEONETMUSIC.EXE`, `BEONETRADIO.EXE`, `BEOPHOTO.EXE` |
| `SystemConfig`, `Tray`, `Video` | `BEOIPCCONFIG.EXE`, `BEOTRAY.EXE`, `BEOIPCVIDEO.EXE` |
| `System` | (Wert nicht ausgelesen) |

Die Pfade zeigen auf `C:\Program Files (x86)\Bang & Olufsen\BeoPort - Copy\`; dort und in `…\BeoPort` liegt eine Installation vom 05.03.2026. Die Originale sind auf diesem Rechner also schon gelaufen und haben sich angemeldet. Die Registry ist damit der Namensdienst: Teilnehmername → Programm, das ihn bedient.

Selbstanmeldung im Original (`FUN_041ec160`, dekompiliert): Jedes Programm legt beim Start unter `HKCU\Software\Bang & Olufsen\BeoIpc\<Ipc-Name>\<Teilnehmertyp>` die Werte `Application` (eigener Programmpfad) und `Parameters` an; die Parameter werden als `Name=Wert`-Paare mit `;` getrennt und kodiert (`BeoStrEncode`). Der Ipc-Name ist hier `BeoLinkPC`.

Beobachtung des Besitzers (2026-11-29): `BeoPlayer.exe` startet auf dem ARM-Rechner, fragt nach Produkt und Registrierung, läuft dann, hat aber keine Verbindung zur PC2 – erwartbar, weil `beopcusb.sys` dort nicht geladen werden kann.

Beobachtung am laufenden System (2026-11-29, `BeoPlayer.exe` und `BeoTray.exe` aus dem analysierten Ordner gestartet, `BeoIpcML.exe` lief nicht; nur gelesen):

- Benannte Objekte in der Sitzung: Speicherbereiche `BeoIpc.BEOLINKPC.Head` (4096 Byte) und `BeoIpc.BEOLINKPC.Body.2` (36864 Byte), Mutexe `BeoIpc.BEOLINKPC.Mutex`, `…Mutex.170`, `…Mutex.95`. Global: je ein Mutex `BeoIpc.a.<Programmpfad mit Schrägstrichen>` pro laufendem Programm.
- `Head` beginnt mit fünf 32-Bit-Werten (`0x138`, `0x138`, `0x120`, `0x128`, `0x10C`) und dem Namen `BEOLINKPC`; bei `0x114` stehen weitere Werte (`0xCF`, `2`, `0x8048`).
- `Body.2` ist eine verkettete Datenbank im Klartext. Wiederkehrender Eintrag: 32-Bit-Länge, 32-Bit-Verweis (Offset eines anderen Eintrags), 32-Bit-Nummer, dann der Name mit Nullen aufgefüllt. Beispiele mit Nummer: `OnDied` 2, `OnAttach` 3, `OnDetach` 4, `Debug` 5, `OnNotify` 6, `OnCall` 7, `OnResult` 8, `OnProperty` 9, `Tobler` 0x0A, `Create` 0x0B, `Destroy` 0x0C, `Open` 0x0D, `Close` 0x0E, `KeyDown` 0x0F, `Version` 0x1D, `Active` 0x20, `SourceControl` 0x21, `Activate` 0x23, `StepUp` 0x25, `StepDown` 0x26, `Wind` 0x27, `Rewind` 0x28, `Go` 0x29. Teilnehmer mit höheren Nummern: `BeoGuide` 0x65, `SystemConfig` 0x66, `PcCdConfig` 0x67, `PcNetMusicProxy:…` 0x68, `SourceProxy` 0x69.
- Fenster von `BeoPlayer.exe`: Hauptfenster `TBeoLinkApplication` („BeoPlayer Tobler"), mehrere unsichtbare `TPUtilWindow` und `BeoMessageWindow`.

Stand der Entschlüsselung von `Body.2` (2026-11-29, nur lesend, noch unvollständig):

- Kopf: 21 32-Bit-Werte ab Offset 0; zwischen zwei Lesungen änderten sich mehrere (Zähler, Offsets). An Index 17 steht `0xA0044` – das ist das Handle eines der `BeoMessageWindow`-Fenster von `BeoPlayer.exe`.
- Blöcke beginnen bei `0x54`. Ein Block trägt vorn seine Nutzlänge; belegt werden `aufrunden16(Länge + 4)` Byte (geprüft an Längen `0x0C`, `0x13`, `0x1C`, `0x20`, `0x23`).
- Namens-Block: Länge = 13 + Namenslänge; danach Verweis auf den vorigen Namens-Block (Offset), Nummer, Name als nullterminierter Text.
- Weitere Blockarten: Länge `0x0C` mit Anzahl und Nummer(n) (Nummernliste); Länge `0x14` mit Anzahl 3 und drei Nummern; Länge `0x1C` mit Verweis, Namensnummer und vier weiteren Werten (z. B. `Tobler`: `1b54, Tobler, 34, 1, 174, 2304`; `Version`: `0, Version, c, 0, 0, 0`).
- Ein einfaches Durchlaufen Block für Block bricht bei `0x564` ab; dort gilt eine andere Regel (freie Blöcke oder Text). Vollständig lässt sich die Datenbank nur über die Verweise ab dem Kopf verfolgen.

Zweiter Durchgang (Suche nach Mustern statt blockweisem Durchlaufen):

- Namenstabelle: 176 Namen mit Nummern `0x02`–`0xBF`, lückenlos gelesen. Darin die komplette Befehls- und Meldungsliste der laufenden Programme, u. a. `SourceControl` `0x21`, `Activate` `0x23`, `Play` `0x2A`, `Stop` `0x2C`, `Standby` `0x37`, `OnMLServerIsRunning` `0x38`, `AllStandby` `0x39`, `System` `0x3F`, `Source` `0x40`, `Sound` `0x4E`, `VolumeDown` `0x4F`, `VolumeUp` `0x50`, `MuteSpeaker` `0x58`, `OnStatus` `0x6C`, `OnStatusTag` `0x6D`, `PcNetMusic` `0x72`, `PcCd` `0x76`, `PcNetRadio` `0x7C`, `Reactivate` `0x85`, `LocallySelected` `0x9A`, `DeactivateSound` `0x99`, `MlRadio` `0xB6`, `MlCd` `0xB7`, `MlDvd` `0xB8`, `MlTv` `0xB9`.
- Instanznamen haben die Form `<Klasse>Proxy:<32 Hex-Ziffern>`, z. B. `SystemProxy:00001FCC00000C7C0F32D6400091225B`. Die ersten acht Ziffern sind die Prozessnummer (`0x1FCC` = 8140 = `BeoPlayer.exe`), die weiteren vermutlich Thread, Objektadresse und Zeitstempel.
- Prozess-Einträge (Länge `0x14`): Verweis auf den nächsten Prozess-Eintrag, Nummer, Wert `2`, Fenster-Handle. Gefunden: bei `0x34` Nummer `0xAA` mit Handle `0xA0044` (`BeoPlayer.exe`), bei `0x1B24` Nummer `0x5F` mit Handle `0x5089E` (`BeoTray.exe`). Über diese Handles erreichen sich die Programme.
- Die Nummern werden fortlaufend vergeben; die Reihenfolge spiegelt, in welcher Reihenfolge die Programme Namen angemeldet haben.

Lage der BeoIpc-Funktionen in `BeoIpcML.exe` (Einheit `BeoIPC.pas`, Bereich `0x41e9b00`–`0x41ed000`, 21 Funktionsanfänge; Zuordnung über die Texte, die sie verwenden):

| Anfang | Verwendet | Vermutete Aufgabe |
|---|---|---|
| `0x41e9d30`, `0x41e9ff8` | `BeoIpc.` + `.Body.` | Body-Bereich öffnen bzw. nachladen/vergrößern |
| `0x41ea2e8` | `WM_BEOIPC_NOTIFY`, `WM_BEOIPC_CALL`, `OnDied` … `OnProperty` | Fensternachrichten registrieren und die Standardnamen (Nummern 2–9) anlegen |
| `0x41ea678` | `BeoIpc.` + `.Mutex`, `.Head`, `.Body.`, `.Mutex.` | Datenbank öffnen oder neu anlegen |
| `0x41eb5c8` | `BeoIpc.` + `.Mutex.` | Sperre je Eintrag (Mutex mit Nummer) |
| `0x41ebcd8` | `Global\BeoIpc.a.` | Programm-Mutex (läuft das Programm schon?) |
| `0x41ebe94` | Registry `Application`, `Parameters` lesen | Programm eines Teilnehmers nachschlagen |
| `0x41ec160` | Registry schreiben | Selbstanmeldung (dekompiliert, siehe oben) |
| `0x41ec4e8`, `0x41ec774` | `BeoIpc.e.`, `BeoIpc.a.` | Programm eines Teilnehmers starten und auf dessen Bereitschaft warten |
| `0x41ec9c4` | `BeoIpc.` + `.Client.` | benanntes Objekt je Teilnehmer |

Ghidra erkennt `0x41ea678` und weitere dieser Funktionen nicht als Funktion (Methoden, die nur über Tabellen aufgerufen werden). Sie müssen aus den Maschinenbytes gelesen werden; das ist noch nicht geschehen.

#### Öffnen der Datenbank im Original (`0x41ea678`, mit capstone disassembliert, belegt)

Ablauf:

1. Name der Datenbank in Großbuchstaben (`AnsiUpperCase`), hier `BEOLINKPC`.
2. Haupt-Mutex `BeoIpc.<NAME>.Mutex` öffnen (bei Fehler 1 s warten und wiederholen) und sperren.
3. Speicherbereich `BeoIpc.<NAME>.Head` mit Nutzgröße `0x10C` öffnen. Aufbau der Nutzdaten:

   | Offset | Inhalt |
   |---|---|
   | `0x000` | Name, nullterminiert, höchstens `0x100` Byte |
   | `0x100` | Kennung `0xCF`; ist sie 0, gilt die Datenbank als neu |
   | `0x104` | Generation des Body-Bereichs (anfangs 1) |
   | `0x108` | Größe des Body-Bereichs (anfangs `0x4000`) |

4. Neu: Name eintragen, Kennung `0xCF`, Generation 1, Größe `0x4000` setzen. Vorhanden: Kennung und Name prüfen, sonst Abbruch.
5. Speicherbereich `BeoIpc.<NAME>.Body.<Generation>` mit der Größe aus dem Kopf öffnen (Mindestgröße `0x1C`). Erstes Feld des Body ist die Generation: neu → eintragen; vorhanden → muss mit dem Kopf übereinstimmen.
6. Zweites Feld des Body (`+4`) um eins erhöhen; der neue Wert ist die Nummer des eigenen Prozesses.
7. Prozess-Mutex `BeoIpc.<NAME>.Mutex.<Prozessnummer>` öffnen und sperren. Gab es ihn schon, bricht das Öffnen ab. Er bleibt gesperrt, solange das Programm läuft (so erkennen die anderen ein beendetes Programm).
8. Eigenes Nachrichtenfenster öffnen (`TBeoMessageWindow.Open`).
9. Prozess-Eintrag anlegen (`0x41ecbdc`, noch nicht gelesen) und acht Standardnamen über `0x41eb100` anlegen bzw. nachschlagen (`OnDied` … `OnProperty`).
10. Alle eigenen Teilnehmer öffnen (`0x41ee0f4`, noch nicht gelesen), Haupt-Mutex wieder freigeben.

Abgleich mit der Beobachtung: Generation 2 (`Body.2`), Größe `0x8048`, Kennung `0xCF`; Prozess-Mutexe `…Mutex.170` (= `0xAA`, `BeoPlayer.exe`) und `…Mutex.95` (= `0x5F`, `BeoTray.exe`) – das sind genau die Nummern aus den Prozess-Einträgen.

Wichtig für alle Offsets: Jeder Speicherbereich hat vor den Nutzdaten einen eigenen Vorspann von `0x14` Byte (fünf 32-Bit-Werte der Speicherklasse; der letzte ist die Nutzgröße, bei `Head` `0x10C`). Die weiter oben genannten Offsets aus der Beobachtung sind Roh-Offsets des Bereichs, also Nutzdaten-Offset + `0x14`. Der Body-Kopf hat `0x1C` Byte Nutzdaten (sieben 32-Bit-Werte): Generation, Prozesszähler und fünf weitere, noch nicht zugeordnete Werte.

#### Namen nachschlagen oder anlegen (`0x41eb100`, belegt)

1. Leerer Name, `*` oder nicht geöffnete Datenbank → Nummer 0.
2. Zuerst im eigenen Zwischenspeicher des Programms suchen (Liste, Schlüssel in Großbuchstaben).
3. Sonst Haupt-Mutex sperren, Body-Zuordnung auffrischen (`0x41e9d30`) und die Namensliste durchlaufen. Ihr Anfang steht im Body-Kopf bei Nutzdaten-Offset `0x18`. Ein Namens-Eintrag besteht aus: Verweis auf den nächsten Eintrag, Nummer, nullterminierter Name. Vergleich ohne Beachtung der Groß-/Kleinschreibung (`AnsiStrIComp`).
4. Nicht gefunden: Block der Größe Namenslänge + 13 anfordern, Zähler im Body-Kopf (`+4`) erhöhen und als Nummer eintragen, Name kopieren, den Eintrag vorn in die Liste hängen (Verweis = bisheriger Listenanfang, Listenanfang = neuer Eintrag).
5. Haupt-Mutex freigeben, Name und Nummer in den eigenen Zwischenspeicher übernehmen.

Namen und Prozesse teilen sich denselben Zähler; deshalb liegen Prozessnummern (`0x5F`, `0xAA`) mitten zwischen den Namensnummern.

Verweise sind Roh-Offsets auf den Blockanfang (das Längenfeld); die Nutzdaten des Blocks beginnen 4 Byte dahinter.

#### Block anfordern und Datenteil vergrößern (`0x41e9ff8`, belegt)

- Voraussetzung (per Assertion geprüft): Haupt-Mutex ist gesperrt, und die Generation im Kopf stimmt mit der im Body überein.
- Die eigentliche Vergabe macht eine eigene Speicherklasse (`0x41e8ff0`, dahinter ein weiteres Objekt mit eigener Sperre) – deren Regeln sind noch nicht gelesen.
- Ist kein Platz mehr: Generation im Kopf erhöhen, neue Größe = alte Größe + auf `0x4000` aufgerundeter Bedarf, neuen Bereich `BeoIpc.<NAME>.Body.<neue Generation>` anlegen, Generation in dessen erstes Feld schreiben, erneut anfordern. Andere Programme erkennen den Wechsel daran, dass die Generation im Kopf nicht mehr zu ihrer Body-Zuordnung passt.

#### Speicherschichten (belegt, `0x41e8540`–`0x41e8c40`)

Unterste Schicht, benannter Speicherbereich (`0x41e89e4`): `CreateFileMappingA` (Lesen/Schreiben, Größe = verlangte Größe + 4) und `MapViewOfFile`. Das erste 32-Bit-Wort des Bereichs ist die Größe: neu angelegt → wird eingetragen; schon vorhanden (`GetLastError` = 183) → muss übereinstimmen, sonst Fehler. Alles Weitere beginnt 4 Byte dahinter; diese Stelle heißt unten H.

Heap-Schicht ab H:

| H+ | Inhalt |
|---|---|
| `0x00` | Gesamtgröße des Heaps |
| `0x04` | Verweis auf den ersten freien Block (0 = keiner) |
| `0x08` | belegte Bytes |
| `0x0C` | Größe des festen Nutzbereichs (`Head`: `0x10C`, `Body`: `0x1C`) |
| `0x10` | Beginn des festen Nutzbereichs |

Alle Verweise in der Datenbank sind Abstände zu H (Umrechnung `0x41e89cc`/`0x41e89d4`: Zeiger = H + Verweis). Ein Verweis zeigt auf die Nutzdaten eines Blocks; dessen Längenwort steht 4 Byte davor (`0x41e89dc`).

Vergabe (Ende der Funktion bei `0x41e8540`): Die freien Blöcke bilden eine einfach verkettete Liste, jeder freie Block beginnt mit Größe und Verweis auf den nächsten. Genommen wird der erste Block, der groß genug ist. Passt er genau, wird er ausgehängt; sonst wird vorn abgeschnitten und der Rest bleibt mit verkleinerter Größe in der Liste. Der belegte Zähler wächst um die Blockgröße; in den vergebenen Block kommen die verlangte Länge und ein auf 0 gesetztes zweites Wort, zurückgegeben wird die Stelle hinter der Länge.

Freigabe (`0x41e85cc`): Blockgröße aus der Länge berechnen (`0x41e82ac`, nicht gelesen; beobachtet: `aufrunden16(Länge + 4)`), Block mit Nullen füllen, belegten Zähler verringern, Block nach Adresse sortiert in die Freiliste einhängen und mit direkt angrenzenden freien Blöcken verschmelzen.

Abgleich: Roh-Kopf von `Head` = `138 138 120 128 10C` (Bereichsgröße, Heap-Größe, erster freier Block, belegt, Nutzbereich); von `Body.2` = `8088 8088 620 1e38 1c`.

Nachgelesen am 2026-11-29 (`0x41e84f4` Vergabe, `0x41e85cc` Freigabe, `0x41e83da` Erweitern): Verweise der Freiliste zeigen auf den Blockanfang (Größe, nächster), nicht auf die Nutzdaten. Der nutzbare Bereich endet 8 Byte vor der Gesamtgröße (beim Erweitern beginnt der neue freie Block bei alter Größe − 8). Beim Einhängen in der Listenmitte vergleicht das Original für das Verschmelzen mit dem Nachfolger die Blockgröße statt des Blockendes mit dessen Verweis – vermutlich ein Fehler im Original; der Nachbau (`BeoIpcDatabase.Free`) vergleicht das Blockende.

Rundungsregel (`0x41e82ac`, belegt): Blockgröße = (Länge + `0x13`) und `0xFFFFFFF0`, also Länge + 4 auf das nächste Vielfache von 16 aufgerundet.

#### Fester Nutzbereich des Body (sieben 32-Bit-Werte)

| Offset | Inhalt | Beleg |
|---|---|---|
| `0x00` | Generation | `0x41ea678` |
| `0x04` | Zähler für Namens- und Prozessnummern | `0x41ea678`, `0x41eb100` |
| `0x08` | noch nicht zugeordnet | – |
| `0x0C` | Verweis auf den Teilnehmer mit dem Namen `Debug` | `0x41ee0f4` |
| `0x10` | Anfang der Prozessliste | `0x41ecbdc` |
| `0x14` | noch nicht zugeordnet | – |
| `0x18` | Anfang der Namensliste | `0x41eb100` |

#### Prozess-Eintrag (`0x41ecbdc` anlegen, `0x41ecca4` entfernen; belegt)

Block mit Länge `0x14`: Verweis auf den nächsten Prozess-Eintrag, Prozessnummer, Generation des Body zum Zeitpunkt des Anlegens, Fenster-Handle des eigenen Nachrichtenfensters. Der neue Eintrag wird vorn in die Prozessliste gehängt. Beim Entfernen wird er aus der Liste ausgehängt und freigegeben. Voraussetzung wieder: Haupt-Mutex gesperrt, Generation geprüft. (Der früher als „Wert 2" notierte Eintrag ist die Generation.)

#### Teilnehmer öffnen (`TBeoIpcClient.Open`, `0x41ee0f4`, belegt)

1. Haupt-Mutex sperren, Body-Zuordnung auffrischen, Aufräumfunktion `0x41eb888` aufrufen (nicht gelesen).
2. Nummer für den Teilnehmernamen holen (`ClientName`). Gibt es schon einen Teilnehmer mit dieser Nummer (`0x41eb934`), bricht das Öffnen ab.
3. `ClientTypes` an `;` trennen, für jeden Typ die Namensnummer holen und daraus eine Liste (Anzahl, Nummern) bilden.
4. Teilnehmer-Eintrag anlegen (`0x41ecd7c`, nicht gelesen) und die Teilnehmernummer in dessen zweites Feld schreiben.
5. Heißt der Teilnehmer `Debug`, seinen Verweis in den Body-Kopf (`+0x0C`) schreiben.
6. Für jeden Befehl des Teilnehmers (`Commands`) die Namensnummer holen.
7. Meldung `OnAttach` für diesen Teilnehmer versenden (`0x41ed550`, nicht gelesen).
8. Ereignis-Objekt `BeoIpc.<NAME>.Client.<Teilnehmernummer>` öffnen und signalisieren – damit weckt der Teilnehmer Programme, die auf sein Erscheinen warten.
9. Haupt-Mutex freigeben.

Reihenfolge der acht Standardnamen im Programmobjekt: `OnDied`, `OnAttach`, `OnDetach`, `Debug`, `OnNotify`, `OnCall`, `OnResult`, `OnProperty`.

#### Teilnehmer-Eintrag (`0x41ecd7c` anlegen, `0x41eb934` suchen; belegt)

Block mit Länge `0x1C`:

| Offset | Inhalt | Beleg |
|---|---|---|
| `0x00` | Verweis auf den nächsten Teilnehmer-Eintrag | `0x41ecd7c` |
| `0x04` | Nummer des Teilnehmernamens | `0x41ee0f4` |
| `0x08` | Verweis auf den Prozess-Eintrag des Besitzers | `0x41ecd7c` |
| `0x0C` | nicht zugeordnet (beobachtet: `1`) | – |
| `0x10` | Verweis auf die Typenliste (eigener Block: Anzahl, dann Namensnummern), 0 wenn leer | `0x41ecd7c` |
| `0x14`, `0x18` | nicht zugeordnet (vermutlich Warteschlange der Nachrichten) | – |

Der Eintrag wird vorn in die Teilnehmerliste gehängt; deren Anfang steht im Body-Kopf bei `+0x14`. Die Suche läuft diese Liste durch und vergleicht die Nummer bei `+0x04`. Abgleich mit der Beobachtung (`Tobler`): Besitzer `0x34` ist der Prozess-Eintrag von `BeoPlayer.exe`, Typenliste bei `0x174` enthält eine Nummer, `0x0A` (= `Tobler`).

Damit ist der Body-Kopf fast vollständig: `+0x08` ist die laufende Nummer der Nachrichten (siehe unten), `+0x14` der Anfang der Teilnehmerliste.

#### Nachricht versenden (`0x41ed550` mit `0x41ed484` und `0x41ed350`; belegt)

Aufruf: Absender-Teilnehmer, Ziel-Teilnehmer (0 = an alle), Namensnummer der Nachricht (z. B. `OnAttach`), Datenzeiger und Datenlänge.

1. Haupt-Mutex sperren, Body-Zuordnung auffrischen.
2. Ziel angegeben: Teilnehmer suchen und prüfen, ob sein Programm noch lebt (`0x41eb86c`). Ziel 0: erst aufräumen (`0x41eb888`), dann alle Teilnehmer der Liste der Reihe nach bedienen.
3. Die Nachrichtennummer im Body-Kopf (`+0x08`) wird einmal pro Versand erhöht; bei „an alle" tragen alle Kopien dieselbe Nummer.
4. Je Empfänger wird ein Nachrichten-Block im gemeinsamen Speicher angelegt und an den Teilnehmer gehängt (`0x41ed130`, nicht gelesen). Gesetzte Felder: `+0x08` Nummer des Empfängers, `+0x0C` Namensnummer der Nachricht, `+0x10` Nummer des Absenders, `+0x14` Nachrichtennummer, ab `+0x20` die Daten.
5. Danach wird das Programm des Empfängers benachrichtigt (`0x41eb514`, nicht gelesen – hier wird die Fensternachricht gesendet).
6. Gibt es einen Teilnehmer `Debug` und ist er weder Absender noch Empfänger, bekommt er eine Kopie: Empfänger `Debug`, Nachrichtenname `OnNotify`, die Originalnachricht samt Kopf als Daten.
7. Haupt-Mutex freigeben.

Folgerung: Die eigentliche Nachricht liegt im gemeinsamen Speicher in einer Warteschlange des Empfängers; die Fensternachricht dient nur als Weckruf.

#### Warteschlange, Weckruf, Empfang (belegt)

Nachrichtenblock (Länge Daten + 0x24): `[next][?][Ziel-Teilnehmernummer][Namensnummer der Nachricht][Absendernummer][laufende Nummer][GetTickCount][Datenlänge][Daten ab +0x20]`.

- Einhängen (`0x41ed130`): Block ans Ende der Warteschlange des Ziel-Teilnehmers (Teilnehmersatz +0x14).
- Weckruf (`0x41eb514`): nur wenn Teilnehmersatz +0xC == 0: Merker setzen, im Prozesssatz den Zähler (+0x10) erhöhen, dann `PostMessageA(hwnd des Prozesses, WM_BEOIPC_NOTIFY, wParam = Prozessnummer, lParam = Teilnehmernummer)`. Die beiden Nachrichtennummern stammen aus `RegisterWindowMessage` und liegen im IPC-Objekt bei +0x24 (`WM_BEOIPC_NOTIFY`) und +0x28 (`WM_BEOIPC_CALL`).
- Empfang (`0x41eb320`, vom Nachrichtenfenster gerufen): nur wenn wParam == eigene Prozessnummer.
  - `WM_BEOIPC_NOTIFY`: Ergebnis = wParam. Den eigenen Teilnehmer mit Nummer lParam suchen und dessen Warteschlange leeren (`0x41ee514`); ohne passenden Teilnehmer nur den Prozesszähler vermindern.
  - `WM_BEOIPC_CALL`: lParam ist der Verweis auf einen Nachrichtenblock, dessen erstes Feld auf sich selbst zeigt; Block kopieren und direkt zustellen (ohne Warteschlange).
- Warteschlange leeren (`0x41ee514`): unter Sperre beim ersten Durchlauf Prozesszähler und Weckmerker vermindern; dann je Durchlauf den ersten Block in lokalen Speicher kopieren, aus der Datenbank aushängen und freigeben (`0x41ed264`), Sperre lösen, zustellen; wiederholen bis leer.
- Zustellen (`0x41ee648`): Behandler zur Namensnummer der Nachricht suchen (`0x41ee708`) und aufrufen, sonst das allgemeine Ereignis des Teilnehmers (Objekt +0x58).
- Lebendprüfung (`0x41eb86c` → `0x41eb5c8`): eigener Prozess gilt als lebend. Sonst wird der Mutex `BeoIpc.<NAME>.Mutex.<Prozessnummer dezimal>` geöffnet; lässt er sich nicht belegen, lebt der Besitzer. Lässt er sich belegen, ist das Programm beendet: seine Teilnehmer samt Warteschlangen und Typlisten werden entfernt, der Prozesssatz gelöscht und je entferntem Teilnehmer eine Nachricht an alle geschickt (Namensnummer aus IPC-Objekt +0x64, vermutlich `OnDetach` – Name noch nicht belegt).

Folge für einen Adapter: Er braucht ein eigenes Fenster, muss den Prozess-Mutex die ganze Laufzeit halten (sonst räumt ihn das nächste Programm ab) und beide registrierten Fensternachrichten bedienen.

#### Was BeoPlayer von BeoIpcML erwartet (teils belegt)

- Zuordnung Teilnehmer → Programm steht fest in BeoPlayer (Datei 0x3d468 ff.): `System` = `BeoIpcML.exe`, `Tray` = `BeoTray.exe`, `SystemConfig` = `BeoConfig.exe`, `PcCd`, `PcNetMusic`, `PcNetRadio`, `PcPhoto`. BeoPlayer selbst ist Teilnehmer mit den Typen `Tobler;SourceControl`.
- BeoIpcML meldet sich am Ende von `DisplayTobler` (um `0x4205230`) fertig: Eigenschaft `MLServerIsRunning` = 1 (ein Byte) am eigenen Teilnehmer (`System`), dazu die Nachricht `OnMLServerIsRunning` (über `0x41ef08c`), Debug-Text „Tell ipcSourceControl that we are running!". BeoPlayer (`TIpcSourceControl`) prüft `MLServerIsRunning` an `System`; fehlt es, wird das Aktivieren nur vorgemerkt („System not running, cache activate") und bei `IpcMLServerReady` nachgeholt.
- Die ML-Quellen sind eigene Teilnehmer, die BeoIpcML anlegt. `MlRadio` (Konstruktor `0x4201190`, Klasse `TMlRadio`): Name `MlRadio`, Typen `Source;MlSource;MlRadio`. Basis `0x41efe3c` (Typ `Source`) meldet die Befehle an: Picture, Display, Video, Audio, Reactivate, Hide, StepUp, StepDown, Wind, Rewind, Play, Pause, Stop, Digit, ControlYellow/Green/Blue/Red, Track, Repeat, Menu, Exit, Language, Random, Record. Zwischenklasse `0x42016a8` ergänzt den Typ `MlSource`. Ebenso `MlCd`, `MlTv`, `MlDvd`, `MlSat`, `MlVtape`, `MlVtape2`, `MlAtape`.
- BeoPlayer nennt `MlRadio`, `MlCd`, `MlDvd`, `MlTv` nur in der Quellensteuerung (`0x41d312c`, gegenseitiges Ablösen der Quellen); das Menü selbst verweist nicht auf diese Namen. Annahme (noch nicht belegt): das Menü entsteht aus den vorhandenen Teilnehmern vom Typ `Source`.

#### Mitschnitt als Teilnehmer `Debug` (2026-11-29, `BeoIpc.Cli`, BeoPlayer mit Produkt „None of the above", BeoTray; `BeoIpcML.exe` lief nicht)

- Der Nachbau hat sich in die echte Datenbank eingetragen (Prozess 231, Teilnehmer `Debug` = Nummer 5) und Nachrichten empfangen; BeoPlayer und BeoTray liefen weiter.
- Je Empfänger kommt eine Kopie an `Debug` (`OnNotify` mit der Originalnachricht samt Kopf) – Aufbau wie angenommen.
- Anmeldefolge jedes Teilnehmers: `OnAttach` (ohne Daten, an alle), Eigenschaft `Version`, `OnCreate`, weitere Eigenschaften, Eigenschaft `Active` = 1, `OnOpen`.
- Eigenschaft setzen erzeugt zwei Dinge: an `Debug` eine Nachricht `OnProperty`, deren Absenderfeld die Namensnummer der Eigenschaft ist; und an alle eine Nachricht `On<Eigenschaft>` mit dem Wert als Daten (gesehen: `OnGUI`, `OnFocused`, `OnOption`, `OnSound`, `OnTimer`, `OnDebugMasterLink`).
- **BeoPlayer legt den Teilnehmer `System` selbst an**, wenn `BeoIpcML.exe` nicht läuft (vermutlich Klasse `TIpcPcSystem`), dazu `SystemProxy:<Hex>`. Werte ohne Box: `Option` = 16 × `FF` + 0, `Sound` = `13 00 00 00`, dann `FF`…, `Timer` = −1, `DebugMasterLink` = −1.
- Folge für den Adapter: `System` ist dann schon vergeben. Der Adapter muss vor BeoPlayer laufen und `System` besitzen; ob BeoPlayer dann auf das eigene `System` verzichtet, ist im Code noch nicht geprüft.

#### Wann BeoPlayer `System` selbst anlegt (BeoPlayer `0x4202722`–`0x42027da`, belegt bis auf die markierten Punkte)

1. Namensnummer von `System` holen und prüfen (`0x41c99dc`, vermutlich „Teilnehmer vorhanden"; Routine selbst nicht gelesen). Vorhanden → `0x4203a88` (nicht gelesen; liest Werte aus dem System-Stellvertreter, evtl. Versionsvergleich), kein eigenes `System`.
2. Sonst `IsBeoLinkPcHardwarePresent` (Unit `BeoLinkPcHardwareCheck` aus `BeoMediaCommunication.bpl`). Wahr → Programm des Teilnehmers `System` starten und warten (`0x41d2ed8`, also `BeoIpcML.exe` über die Registry). Gelingt das, kein eigenes `System`.
3. Sonst Debug-Text „BeoPlayer Freeware": eigenes `TIpcPcSystem` anlegen und zwei Elemente über `0x41ff638` mit 0 abschalten (nicht gelesen).

Folge: Läuft der Adapter mit Teilnehmer `System` schon, bevor BeoPlayer startet, nimmt BeoPlayer Zweig 1 und weder Hardware-Prüfung noch Registry spielen eine Rolle. Der Mitschnitt oben war Zweig 3.

#### Eigenschaft `Option` von `System` steuert das Menü (belegt)

- BeoIpcML (`UpdateOption`, `0x41f244c`): sendet `Option`/`OnOption` mit 0x24 Byte (neun 32-Bit-Werte ab Objekt +0x12C) nur, wenn der erste Wert nicht −1 ist („data IS valid"). BeoPlayers eigenes `System` schreibt nur 20 Byte (vier × −1, dann 0).
- BeoPlayer (`0x4203a88`, liest über `0x41d4ab4` 0x24 Byte): Debug-Text „Option ProxyActive:%d LinkAudio:%d LinkVideo:%d Video:%d Dvd:%d". Felder des Werts: +0x0C Video, +0x10 Dvd, +0x18 LinkAudio, +0x1C LinkVideo, +0x20 weiterer Schalter. Ist ein Feld 1, werden Menügruppen eingeblendet: LinkAudio → Einträge 2, 3, 5, 0x10; LinkVideo → 4, 0xB, 9, 0xA, 0xC, 1; Video → 7; Dvd → 0x12. Immer: 0x11, 6, 0x14, 0x13 (die vier PC-Quellen).
- Folge: RADIO erscheint vermutlich erst mit LinkAudio = 1. Bedeutung des ersten Werts (Options-Nummer?) und der Felder +4, +8, +0x14 ist offen.
- Weitere Belege: Teilnehmer `System` hat Name und Typ `System` (`0x41f1eff`) und meldet die Befehle BeforeOpen, BeforeClose, AllStandby, Timer, Option, Sound, VolumeDown/Up, BassDown/Up, TrebelDown, TrebleUp, BalanceLeft/Right, Loudness, MuteSpeaker, MuteHeadphone, SaveSound, RestoreSound, DebugMasterLinkReceive/Transmit an. Basisklasse (`0x41eeb10`): Befehle Create, Destroy, Open, Close, KeyDown, KeyUp, KeyPress, KeyDeadPress, OnCreate, OnDestroy, OnDied, OnOpen, OnClose; `Version` ist 12 Byte (drei Werte, `0x41eef24`). Eigenschaftssatz: Block Länge + 0x10, vorn in die Liste am Teilnehmersatz +0x18 (`0x41ecf74`).

#### Versuch mit dem Nachbau `BeoIpcML` (2026-11-29, ohne Box)

- `BeoIpcML` (Nachbau) vor BeoPlayer gestartet, mit `System` (Option: LinkAudio = 1) und `MlRadio`: BeoPlayer nimmt das fremde `System` an und zeigt RADIO, CD usw. im Menü. Damit bestätigt: Zweig 1 beim Start und die Menüsteuerung über `Option`.
- Wahl von RADIO: `SourceControl → System: BeforeOpen` (36 Byte, erster Wert = Namensnummer der Quelle, hier `MlRadio`), dann `SourceControl → MlRadio: Create` (ohne Daten) und `SourceControl → MlRadio: Open` (25 Byte: 17 × 0, 8 × `FF`). Dazu `Tobler → alle: OnGUI`.
- Wahl von CD ohne Teilnehmer `MlCd`: BeoPlayer beendet sich (Grund nicht gelesen).
- Offen: Mit gleichzeitig laufendem `Debug`-Mitschnitt stürzte BeoPlayer im Weckruf ab (`0x41c8269`, Prozessverweis eines Teilnehmersatzes ungültig); ohne `Debug` nicht. Ursache noch nicht gefunden.
- Abweichung gefunden: Die Typenliste des Originals hat die Länge 8 + 4 × Anzahl (Tray: `0xC`), der Nachbau schreibt 4 + 4 × Anzahl.

#### PoC bestanden (2026-11-29, an der Anlage)

Originales `BeoPlayer.exe` + Nachbau `BeoIpcML` (Teilnehmer `System` und `MlRadio`, Box über WinUSB): Wahl von RADIO im BeoPlayer schaltet den Master auf Radio und die Box ein (Bestätigung des Besitzers). Der alte Treiber `beopcusb.sys` und das originale `BeoIpcML.exe` werden dafür nicht gebraucht.

Aufräumen im Nachbau (`BeoIpcDatabase.Cleanup`, nach `0x41eb888`/`0x41eb5c8`): nötig, weil sonst der `System`-Satz einer beendeten Instanz stehen bleibt („Den Teilnehmer System gibt es schon"), solange ein anderes Programm (BeoTray) die Datenbank hält. Die Meldung je entferntem Teilnehmer ist `OnDied` (IPC-Objekt +0x64 = erster Standardname; +0x7C = `Debug`, +0x9C = `OnProperty` passen dazu), nicht `OnDetach` wie zuvor vermutet. Annahme: der `Debug`-Verweis im Body-Kopf wird beim Entfernen gelöscht.

Noch offen für den Adapter: Standby/Schließen aus BeoPlayer, die übrigen Quellen (`MlCd` …), Rückmeldungen an BeoPlayer (Status, Anzeige), Lautstärke über `System`, Body vergrößern, Absturz mit parallelem `Debug`-Mitschnitt.

#### Behandler der IPC-Befehle im originalen BeoIpcML (Stand 2026-11-29, erst teilweise gelesen)

- Die Behandler sind virtuelle Methoden; Plätze in der Methodentabelle: `Create` +0x4C, `Destroy` +0x50, `Open` +0x54, `Close` +0x58; bei `System` zusätzlich `BeforeOpen` +0x90, `BeforeClose` +0x94, `AllStandby` +0x98.
- `TMlRadio`/`TMlSource` (Tabelle `0x4201030`/`0x4201548`): `Open` = `0x4201950`, `Close` = `0x4201b30`. `TIpcSource`: `Open` = `0x41f0c20`, `Close` = `0x41f0d44`. `TIpcSystem` (Tabelle `0x41f1dcc`): `BeforeOpen` = `0x41f2954`, `BeforeClose` = `0x41f2a00`, `AllStandby` = `0x41f2aac`.
- `TMlSource.Open` (`0x4201950`): setzt Objekt +0x304 = 1, ruft die Basis `TIpcSource.Open`; ist Objekt +0x17C gesetzt, folgt „ReOpen" mit weiteren virtuellen Aufrufen (+0xCC, +0xF4, +0xB8) und `0x4203cfc`. Für `MlDvd`, `MlVaux`, `MlSat`, `MlTv`, `PcTv` vorher ein Rückruf mit Wert `0x7F`.
- `TMlSource.Close` (`0x4201b30`, Debug-Text „IpcCLose 2"): ruft `TIpcSource.Close`, außer Objekt +0x4A8 ist gesetzt.
- Bedienbefehle (`0x4201b80`): `StepUp` → Geräteaufruf (Methode +0x40) mit `0xC0`, `0xC1`, Code `0x1E`; `StepDown` → Code `0x1F`.
- Noch nicht gelesen: `TIpcSource.Open`, der Geräte-Aufruf hinter `AllStandby` und was BeoPlayer beim Druck auf Standby sendet.

#### Ausschalten: Weg vom IPC-Befehl `Close` bis zum Box-Telegramm (2026-12-01, aus den Bytes, belegt)

1. Befehl `Close` an eine ML-Quelle → `TMlSource.Close` (`0x4201b30`, Text „IpcCLose 2") → `TIpcSource.Close` (`0x41f0d44`): merkt sich die ersten 8 Datenbytes (Objekt +`0x19C`), ruft über `0x41ef4cc` die virtuelle Schließ-Methode (+`0x48`), meldet `OnClose` an den Absender und gibt 4 Byte Ergebnis zurück (`0x41ee8b4`).
2. Schließ-Methode der ML-Quellen (`0x4202a6c`): fragt das Gerät, ob es aktiv ist (+`0xD4` = `0x4201344`, Gerätefeld +`0x66`), setzt damit die Eigenschaft `Active`, sendet `PictureBlank` an `Video`. Gerät aktiv → `SetDeviceActive(0)` (+`0xE4` = `0x42013cc`, Text „TMlRadio.SetDeviceActive(0)"). Gerät nicht aktiv → `OnClose` an alle (4 Byte, Wert 1) und Ereignis des Objekts.
3. `SetDeviceActive(0)` ruft am Geräteobjekt (`TMLradioDevice`, Klasse `TMLgenericDevice`) die Methode +`0xA0` = `0x41d7f5c` mit drei Einsen. `SetDeviceActive(1)` ruft +`0x9C` = `0x41d7e48` („TMLgenericDevice.Activate(") mit Wert 3.
4. Diese Methoden legen ein Element auf den Zustandsstapel; Byte 4 ist der Zustand: `0x41d7e48` → 1 (`SourceSelect`, nur wenn das Gerät nicht aktiv ist), `0x41d7f5c` → 6 (`HardStandby`, nur wenn aktiv, Parameter in +`0xE`/+`0xF`/+`0x10`), `0x41d7fb0` (Methode +`0xA4`) → 7 (`SoftStandby`, ohne Parameter).
5. Auslöser `0x41d7138`: Zustand 6 übernimmt die drei Parameter nach +`0xD1`/+`0xD2`/+`0xD3`. Sprungtabelle bei `0x41d7249`: Zustand 1 → `0x41d7454` (Quellenwahl), 6 → `0x41d7708` (`prStateMachineHardStandby`), 7 → `0x41d79d4`, 2, 3 und 5 → „Illegal State".

Folgen:

- **`Close` an eine laufende ML-Quelle = HardStandby**: Master-Abfrage, Schlüssel, Telegramm Payload-Typ `0x11` (`02 a b`), Schlüssel frei – mit +`0xD2` = +`0xD3` = 1, also `a`/`b` nur nach den Verbindungszuständen (Radio: `01 00`). Das ist das Telegramm, das im Test auch den Master ausschaltete; das Original macht es beim Schließen genauso.
- HardStandby im Einzelnen (`0x41d7708`, belegt): Master-Abfrage → bei „Master vorhanden" Schlüssel anfordern → bei Gewährung Telegramm aus `0x41d84a0` an `0xC1`, wenn Gerätefeld +`0x59` gesetzt ist, sonst an `0xC0`; `a` = 1 nur wenn +`0x61` und +`0xD2`, `b` = 1 nur wenn +`0x62` und +`0xD3`; danach Schlüssel frei und die freigegebenen Zustände +`0x61`/+`0x62` löschen. Ohne Master: Text „Master to send Standby to does not exist", nur lokal abmelden. Das Original prüft dabei nicht, ob am Master selbst jemand zuhört; ob er ausgeht, entscheidet der Master. Der Nachbau sendet dasselbe Telegramm (`C1 … 11 02 02 01 00`); am 2026-12-01 ging damit die ganze Anlage aus (Beobachtung des Besitzers).
- **Zustand 7 (`SoftStandby`) ist das Telegramm mit Payload-Typ `0x10`** (`0x41d79d4` enthält den Aufrufer `0x41d79eb`); der bisherige „Kandidat-Standby" ist damit als SoftStandby belegt. Wer Methode +`0xA4` aufruft, ist noch nicht gelesen (Vermutung: Ablösen durch eine andere Quelle).
- `AllStandby` an `System` (`0x41f2aac`): Ereignis des Objekts, danach `Close` an alle Teilnehmer vom Typ `Source`. Der Ereignis-Behandler im Hauptteil (`0x4206dc0`, Text „AllStandby") ruft ein Objekt über Methode +`0x70`; das passt zu Klasse `TStandby` (Methodentabelle `0x41d1aa4`, +`0x70` = `0x41d4c68`, legt Zustand 8 = `AllStandby` auf den Stapel) – Zuordnung des Objekts über die Tabelle erschlossen, nicht über die Erzeugung belegt.
- `TStandby` (`0x41d48f4`, belegt): Master-Abfrage je nach `SystemConfiguration` → Schlüssel anfordern → bei Gewährung Telegramm aus `0x41d4b80` → Schlüssel frei. Ohne Master: „Standby failed (Master doesn't exist)". Telegramm: Ziel **`0x80`** (an alle), Absender nach `SystemConfiguration` wie beim HardStandby, dann `01 0A 00 00 00 11 00 01` + Prüfsumme + `00` – Payload-Typ `0x11` ohne Nutzdaten.
- Damit gibt es im Original zwei Stufen mit Payload-Typ `0x11`: an den Master mit `02 02 a b` (eine Quelle schließen, „HardStandby" des Geräts) und an alle ohne Nutzdaten (`AllStandby`).
- Beobachtet am 2026-12-01: • im BeoPlayer 2 s halten → `SourceControl → System: AllStandby` (ohne Daten). Der Nachbau sendet darauf den Rundruf und danach das HardStandby der laufenden Quelle; an der Anlage geht damit alles aus (Bestätigung des Besitzers).
- Aufrufer des SoftStandby (Methode +`0xA4`): nur zwei Schleifen über die Geräteliste (`0x41da06c`, `0x421211e`: „wenn Gerät aktiv, dann SoftStandby"), keine aus einem IPC-Befehl. Zweite Sendestelle des `0x10`-Telegramms: `0x41d8759` in der Auswertung des LINK_CONNECT_STATUS.
- `Close` an `System` (`0x4206a28`, Text „System IpcClose"): tut nichts, wenn gerade heruntergefahren wird (Objekt +`0x260`), sonst die Schließ-Methode.
- Beobachtet am 2026-12-01 beim Beenden des BeoPlayers: `SourceControl → MlRadio: Close`, dann `Destroy`; ebenso an `System`. Der Nachbau reagiert auf `Close` bisher nicht.

#### Geräte der ML-Quellen (2026-12-01, aus den Konstruktoren, belegt)

Die Geräteobjekte legt `TMLcentralSources` an (um `0x41d97c2`); jede Quellen-Klasse `TMl…` (alle von `TMlSource` abgeleitet) spricht ihr Gerät über ein festes Feld an. Kennwerte aus den Geräte-Konstruktoren: +`0x54` Quellennummer, +`0x59` = 1 für Audio (Telegramme an `0xC1`), 0 für Video (an `0xC0`), +`0x50` Anzeigename.

| Teilnehmer | Gerätefeld | Konstruktor | Quelle | Audio | Name |
|---|---|---|---|---|---|
| `MlRadio` | +`0xB4` | `0x41d6334` | `0x6F` | ja | A.TUNER |
| `MlCd` | +`0xB8` | `0x41d63c0` | `0x8D` | ja | A.CD |
| `MlAtape` | +`0xBC` | `0x41d646c` | `0x79` | ja | A.TAPE |
| `MlAaux` | +`0xE0` | `0x41d6a2c` | `0x97` | ja | A.AUX |
| `MlTv` | +`0xC0` | `0x41d6518` | `0x0B` | nein | TV |
| `MlVtape` | +`0xC4` | `0x41d65a0` | `0x15` | nein | V.TAPE |
| `MlVtape2` | +`0xC8` | `0x41d664c` | `0x16` | nein | V.DVD |
| `MlVaux` | +`0xCC` | `0x41d66f8` | `0x33` | nein | V.AUX |
| `MlSat` | +`0xD0` | `0x41d67a4` | `0x1F` | nein | SAT |
| `MlDvd` | +`0xDC` | `0x41d6984` | `0x29` | nein | DVD |
| `MlDoorcam` | +`0xE4` | `0x41d6ad8` | `0x3E` | nein | V.DOORCAM |
| (ohne `TMl…`-Klasse) | +`0xD4` / +`0xD8` | `0x41d682c` / `0x41d68d8` | `0xA1` / `0x7A` | ja | N.RADIO / N.MUSIC |

- Die Video-Geräte entstehen nur bei `SystemConfiguration` 1 oder 3 bis 8.
- Alle `TMl…`-Klassen schließen gleich: `SetDeviceActive(0)` → Methode +`0xA0` mit drei Einsen (zwölf gleichartige Aufrufstellen).
- `TMlTv` hat zusätzliche Texte (`MlTvLinkFrequency`, `AdvancedConfigIpc`, `ListenIn`, `SetDevicePosition`); der Video-Weg ist noch nicht gelesen.
- Nachbau: `System` und die vier Audio-Quellen sind angemeldet; `Open` wählt die Quelle am Audio-Master, `Close` gibt sie frei. Video-Quellen fehlen. An der Anlage bestätigt am 2026-12-01: CD wählen und Umschalten Radio → CD funktionieren (Bestätigung des Besitzers).

#### Aufbau des Nachbaus (Stand 2026-12-01, vom Besitzer freigegeben)

Ziel sind zwei Ausgabedateien: `BeoIpcML.exe` (Teilnehmer-Schicht und BeoIPC, nur Windows) und `MLsrv.dll` (Geräte-Schicht, plattformunabhängig, für BeoControl). Je Original-Unit eine Quelldatei, Klassen- und Elternnamen aus der Typinformation von `BeoIpcML.exe`.

Ordner in `BeoPortNet`: `src\BeoIpcML`, `src\MLsrv`, `src\BeoPort.Cli` (Entwicklungswerkzeug, bedient die Box ohne BeoPlayer), `test\BeoIpcML.Tests`, `test\MLsrv.Tests`.

| Nachbau | Original-Unit → Klasse |
|---|---|
| `src\BeoIpcML\BeoIPC.cs` | `BeoIPC` → `TBeoIpc`, `TBeoIpcClient`; `TBeoIpcMessage` (aus `PBeoIpcMessage` abgeleitet) |
| `src\BeoIpcML\BeoMessageWindow.cs` | `TBeoMessageWindow` (im Original aus `BeoMediaCommunication.bpl`) |
| `src\BeoIpcML\CustomNode.cs` | `CustomNode` → `TCustomNode` |
| `src\BeoIpcML\IpcSource.cs`, `IpcSystem.cs` | `IpcSource` → `TIpcSource`, `IpcSystem` → `TIpcSystem` (beide von `TCustomNode`) |
| `src\BeoIpcML\MlSource.cs`, `MlRadio.cs`, `MlCd.cs`, `MlAtape.cs`, `MlAaux.cs` | `TMlSource` (`TIpcSource`), `TMlRadio`, `TMlCd`, `TMlAtape`, `TMlAaux` (`TMlSource`) |
| `src\BeoIpcML\MlipcSystem.cs` | `MlipcSystem` → `TSystem` (`TIpcSystem`) |
| `src\MLsrv\MLsrvAdm.cs` | `MLsrvAdm` → `TMLserverAdmin`; hier liegt der Thread der Box mit der Befehlswarteschlange |
| `src\MLsrv\MLsystem.cs` | `MLsystem` → `TMLsystem`, `TFunctionKey`, `TMasterExistQuery`, `TStandby` |
| `src\MLsrv\MLgenDev.cs`, `MLsysDev.cs`, `MLctrSrc.cs` | `TMLgenericDevice`; `TMLradioDevice`, `TMLcdDevice`, `TMLatapeDevice`, `TMLaauxDevice`; `TMLcentralSources` |
| `src\MLsrv\BOaudio.cs` | `BOaudio` → `TBOaudio` |

- Im Original belegte Methodennamen sind übernommen (`CreateInit`, `Activate`, `prStateMachineSourceSelect`, `prStateMachineHardStandby`, `prStateMachineSourceControl`, `prStateMachineTrigger`, `ReleaseKey`, `TGIRprocess`, `DoOpen`, `SetDeviceActive`); alle anderen sind im Code als „Name nicht im Original belegt" gekennzeichnet.
- Abweichung: Das Original arbeitet mit einem Zustandsstapel (`TMLserverStateStack`); der Nachbau führt dieselben Abläufe nacheinander und wartend im Thread der Box aus.
- Entfallen sind die Projekte `BeoIpc`, `BeoPort.Protocol`, `BeoPort.Usb` (Inhalt verteilt) und das Mithör-Werkzeug `BeoIpc.Cli` (gelöscht auf Wunsch des Besitzers).
- Unit-Liste des Originals: Die Ressource `PACKAGEINFO` von `BeoIpcML.exe` nennt alle 82 Units, darunter `HWpstOfc`, `usbdvtp`, `L2typ`, `L2prc`, `MLsrvTyp`, `MLsrvDiv`, `MLsrvDbg`, `MLsrvObj`, `MLsrvWDM`, `RS232ML`, `MLsrvBas`, `MLsrvSSK`, `MLsrvLog`, `BOtyp`, `DIVtyp`, `DIVprc`, `TypesAndConstants`, `BeoPlayerIpc`, `RegistryReadWrite`, `BeoMemory`, `UsbCheck`. Die Initialisierungstabelle (`0x4217dd4`, 159 Einträge) gibt je Unit das Ende ihres Codes; daraus: `THWpostOffice` (`0x41caf54`), `TUSBMLproxy` (`0x41caff4`) und `TBLactiveFlash` (`0x41cb098`) liegen samt Rahmen-Code (`0x41cb0ec`, `0x41cec54`) in einer Unit (`0x41cab48`–`0x41d0fb0`), dem Namen nach `HWpstOfc`.
- Seit 2026-12-01 in `src\MLsrv`: `HWpstOfc.cs` (`TUSBMLproxy`, früher `BeoPortDevice`; `TBLActiveTG`, früher `UsbTelegram`, Typname aus dem Debug-Text „TransmitBLActiveTGasText" abgeleitet), `usbdvtp.cs` (Service- und Objekt-Codes; Unit nach dem Namen vermutet), `MLsrvTyp.cs` (Knoten, Telegrammtypen, Quellen, ML-Telegramm; Unit nach dem Namen vermutet). `MasterLinkCommands` ist aufgelöst: Jedes Telegramm baut die Klasse, die es im Original baut (`TMasterExistQuery`, `TStandby`, `TMLgenericDevice`). Die Namen der Aufzählungen stehen nicht im Original.
- Noch offen: Der Mutex heißt im Original `TBeoMutex`, im Nachbau wird er direkt benutzt.

#### Konfigurationsdialog `BeoIpcConfig.exe` (2026-12-01, Analyse begonnen)

- Der Dialog „BeoPlayer Configuration" ist das Formular `TPCCDCONFIGFORM` in `BeoIpcConfig.exe` (Reiter CD Copying, Portable devices, N.Radio, Photo, N.Music, BeoMaster 5, General, About) – belegt aus den Formular-Ressourcen.
- Dasselbe Programm enthält ein zweites Formular `TCONFIGFORM` („BeoPort Configuration") mit den Reitern Tune, Adjust, DVD, Advanced. `TADJUSTFORM` hat Regler für Volume, Bass, Treble, Balance, Loudness sowie Brightness, Color, Contrast; `TADVANCEDFORM` hat BeoLink Option 0/2/4/6, Link frequency, Mix Sound, Play Timer, Default source, Main PC und „BeoPort USB box" mit Firmware-Update – belegt.
- `BeoIpcConfig.exe` importiert `IsBeoLinkPcHardwarePresent` aus `BeoMediaCommunication.bpl`; einzige Aufrufstelle `0x41d28a3`: Ergebnis wahr → `0x41d26dc` mit dem Wert 3, sonst mit 0 (in der Nähe die Texte „HWInfo", „Registered") – belegt. Was `0x41d26dc` tut und welche Stelle über die Anzeige des BeoPort-Formulars entscheidet, ist noch nicht gelesen.
- `IsBeoLinkPcHardwarePresent` (`BeoMediaCommunication.bpl`, `0x42ae18`, belegt): zählt über `SetupDiGetClassDevsA`/`SetupDiEnumDeviceInterfaces` die vorhandenen Geräte mit der Schnittstellen-GUID `0d3cb1c9-9cc6-46e2-9210-78e802c65e8e` auf (`0x42acf4`) und meldet wahr, wenn ein Gerätepfad zurückkommt. Das ist die Schnittstelle des alten Treibers; am WinUSB-Treiber gibt es sie nicht, die Prüfung fällt beim Besitzer also negativ aus.
- Die Aufrufstelle `0x41d28a3` in `BeoIpcConfig.exe` gehört zur Produkt-Registrierung, nicht zu den Reitern (belegt): `0x41d26dc` lädt `BeoReg1.dll`, prüft deren Prüfsumme und ruft `_ValidateRegistration@8` mit dem Wert 3 (Hardware vorhanden) oder 0; dazu die Registry-Merker „HWInfo" und „Registered". Aufrufer: `0x4220360`, noch nicht gelesen.
- **Wer welchen Dialog öffnet (BeoPlayer `0x41d44b8`, belegt):** Ist noch kein Konfigurationsdialog offen, prüft BeoPlayer den Teilnehmer `PcPc` über `0x41c99dc` (dieselbe Routine wie bei `System`; vermutlich „Teilnehmer vorhanden"). Gibt es `PcPc`, startet er den Teilnehmer `SystemConfig` und schickt ihm `Open`; sonst startet er `PcCdConfig`. Laut Registry des Besitzers ist `SystemConfig` = `BEOIPCCONFIG.EXE` und `PcCdConfig` = `BEOPCCDCONFIG.EXE`.
- `BeoIpcConfig.exe` (Programmtitel „System Configuration") erzeugt `TConfigForm` als erstes Formular, also immer; die Hardware-Prüfung entscheidet darüber nicht. `BeoPcCdConfig.exe` enthält nur den BeoPlayer-Dialog.
- Folgerung: Die BeoPort-Einstellungen (Klang auf „Adjust", Optionen auf „Advanced") fehlen beim Besitzer, weil der Nachbau keinen Teilnehmer `PcPc` anmeldet. Im Original gehört `PcPc` zu `BeoIpcML.exe` (Unit `PcPc`, Klasse `TPcPc`, Elternklasse `TMlSource`).
- `TPcPc` im Original (Methodentabelle `0x41fcc98`, belegt): Name `PcPc`; überschreibt gegenüber `TMlSource` die Behandler `Open`/`Close` (+`0x54`/+`0x58`) und die Geräte-Methoden +`0xCC` bis +`0xF0`. `GetDeviceActive` (`0x41fd148`) fragt das PC-Gerät von `TPCsources` (Verwaltungsobjekt +`0x50` → +`0x94`, Merker +`0x45`/+`0x46`); `SetDeviceActive` (`0x41fcff0`, Text „SetDeviceActive: ") schaltet den lokalen Eingang von `TBOaudio` (`0x41e7bdc`) und das PC-Gerät. Weitere Texte: „MixSound", „Beolink PC".
- Nachbau seit 2026-12-01: `src\BeoIpcML\PcPc.cs` meldet `PcPc` an (Typen `Source;MlSource;PcPc`), damit BeoPlayer die BeoPort-Konfiguration öffnet. Das PC-Gerät ist nicht nachgebaut, `Open` bleibt an der Box ohne Wirkung. Noch nicht an der Anlage geprüft.
- Der Reiter „Adjust" hat Regler mit den Namen `Adjust_VolumeChange`, `Adjust_BassChange`, `Adjust_TrebleChange`, `Adjust_BalanceChange`, `Adjust_LoudnessClick`; die gleichnamigen Befehle an `System` behandelt der Nachbau schon. Was `BeoIpcConfig.exe` sonst von `System` erwartet (Teilnehmer `AdvancedConfigIpc`, Optionen), ist nicht gelesen.
- **Warum die Reiter Tune/Adjust/DVD/Advanced fehlen (`BeoIpcConfig.exe`, `TConfigForm.FormCreate` `0x4237970`, belegt, 2026-12-01):** Alle vier Reiter werden zuerst unsichtbar gesetzt (`0x42379cb`–`0x42379fa`). Dann ruft `0x4237bab` die Routine `0x42287a0` mit der GUID bei `0x423e328` = `0d3cb1c9-9cc6-46e2-9210-78e802c65e8e` auf: `SetupDiGetClassDevsA` (Schalter 0x12 = vorhanden + Geräteschnittstelle), `SetupDiEnumDeviceInterfaces`, `SetupDiGetDeviceInterfaceDetailA`; Ergebnis ist der Gerätepfad. Ist er leer, springt `0x4237c28` nach `0x4237dd0` und überspringt alles: Zuordnung `Video` → „BeoIpcVideo.exe", `Launch("Video", 30000)` mit Registry `LocalTVavailable` (Reiter Tune), Zuordnung `System` → „BeoIpcML.exe", `Launch("System", 30000)` (Reiter Advanced `+0x2e0` und Adjust `+0x2d8`). Die Aussage weiter oben, die Hardware-Prüfung entscheide nicht über die Reiter, gilt nur für die Aufrufstelle `0x41d28a3`; `FormCreate` hat eine eigene Prüfung.
- Am Rechner des Besitzers geprüft (nur gelesen, 2026-12-01): `HKLM\SYSTEM\CurrentControlSet\Control\DeviceClasses\{0d3cb1c9-…}` gibt es nicht; die Box hängt als „WinUsb Device" `USB\VID_0CD4&PID_0101` am Dienst `WINUSB`. Die Prüfung liefert also einen leeren Pfad – das ist die Ursache, nicht `Launch`.
- `Launch` selbst (Unit BeoIPC, in `BeoIpcML.exe` `0x41ec4e8`, belegt): Ist die Datenbank offen und der Teilnehmer vorhanden und sein Prozess lebt (`0x41ec9c4` mit Zeitgrenze 0: Teilnehmer über die Namensnummer suchen `0x41eb934`, Prozess über den Mutex `BeoIpc.<Name>.Mutex.<Prozessnr>` prüfen `0x41eb5c8`), ist das Ergebnis wahr. Sonst: Programm aus der Registry (`0x41ebe94`), im Pfad „\" durch „/" ersetzen, Mutex `BeoIpc.e.<Pfad>` 1 s sperren, dann `BeoIpc.a.<Pfad>` 1 s sperren; gelingt das, `TBeoProcess.Execute`; danach bei offener Datenbank `0x41ec9c4` mit der Zeitgrenze warten (Ereignis `BeoIpc.<Name>.Client.<Namensnummer>`). Läuft der Nachbau mit angemeldetem `System`, ist `Launch("System")` nach dieser Lesart sofort wahr (an der Anlage nicht geprüft, weil die Stelle nie erreicht wird).
- **Registrierungsfenster (`BeoReg1.dll`, Basis `0x10000000`, belegt, 2026-12-01):** `_ValidateRegistration@8(a, b)` (`0x10001200`) prüft zuerst „schon registriert" (`0x100016d0`): `HKCU\Software\Bang & Olufsen\BeoReg`, Binärwert `UniqueKey` (länger als 8 Byte, `0x100019c0`) muss gleich dem frisch berechneten Schlüssel sein (`0x10001720`: Hardware-IDs aller Geräte der Klasse System `4d36e97d-…` mit Enumerator „PCI", verwürfelt mit `InstallDate` bzw. `FirstInstallDateTime` aus `HKLM\…\CurrentVersion`). Nicht registriert → eigene Hardware-Prüfung `0x100010d0`/`0x100010f0`: Geräte der Klasse USB `36fc9e60-c465-11cf-8056-444553540000`, Enumerator „USB", Hardware-ID beginnt mit `USB\VID_0CD4&PID_0101` oder `USB\VID_0C37&PID_0090` (erst nur vorhandene, dann alle). In beiden Fällen wird danach `BeoRegister` aus `BeoReg2.dll` aufgerufen (`0x100014d0`, Prüfsumme der DLL muss `0x2c493` sein) – mit Hardware mit dem Merker 1, ohne mit `a == 2`; `UniqueKey` wird erst nach Erfolg geschrieben (`0x10001aa0`). `a` wählt außerdem den Produktnamen: 0 BeoPlayer, 1 BeoLinkPc2, 2 BeoSound2, 3 BeoPort.
- `BeoReg2.dll` (Delphi, Export `BeoRegister` `0x41a1e4c`) enthält die Fenster aus den Bildschirmfotos des Besitzers (`TfrmSelectProduct` „Please select the product…", `TCheckInternetDlgForm` „Internet connection not available") und registriert online (`https://www.beoplayer.com/register.asp…`, `http://beoportal.bang-olufsen.com/…/RegistrationWebService.asmx`) – Texte belegt, Ablauf nicht gelesen.
- Am Rechner des Besitzers (nur gelesen, 2026-12-01): unter `HKCU\Software\Bang & Olufsen\BeoReg` steht nur `BeoPlayer` = `05-0400`, kein `UniqueKey` → gilt als nicht registriert, das Fenster kommt bei jedem Start. Die Box hat am WinUSB-Treiber die Klasse `USBDevice` `88bae032-…`, nicht USB; die Hardware-Prüfung von `BeoReg1.dll` findet sie deshalb nicht. Ein Eintrag der alten Schnittstellen-GUID in `DeviceInterfaceGUIDs` ändert daran nichts.
- **An der Anlage bestätigt (2026-12-01):** Mit `DeviceInterfaceGUIDs` = `{0d3cb1c9-9cc6-46e2-9210-78e802c65e8e}` unter `Enum\USB\VID_0CD4&PID_0101\<Instanz>\Device Parameters` und Neueinstecken der Box zeigt „BeoPort Configuration" die Reiter Adjust und Advanced. Der Wert gilt nur für diesen USB-Anschluss; dauerhaft gehört er in die Treiber-Einrichtung (INF). Das Registrierungsfenster von BeoPlayer bleibt, wie oben beschrieben.
- **Regler Volume auf „Adjust" (`BeoIpcConfig.exe`, `Adjust_VolumeChange` `0x423153c`, belegt):** synchroner Aufruf `LastVolume` an `System` (Zeitgrenze 1000 ms, `0x41cb744`); ohne Antwort passiert nichts. Mit Antwort (4 Byte, Zahl): Ist sie kleiner als die Reglerstellung, `(Regler − Antwort) / 2 + 1`-mal `VolumeUp` an `System`, je 15 ms Abstand; ist sie größer, ebenso oft `VolumeDn`. `Adjust_LoudnessClick` (`0x4231a8c`) schickt `LoudnessChange` mit 4 Byte.
- **`LastVolume` im Original (`BeoIpcML.exe`, `TSystem`, `0x4207794`, belegt):** Hat die Nachricht einen Antwortmerker (`0x41ee8dc`: Feld +4 ≠ 0), antwortet `0x41ee8b4` mit 4 Byte aus dem Feld `TSystem`+0x238. Das Feld wird beim Start aus der Registry `DefaultVolume` gelesen (`0x4204ec6`) und bei jeder Klang-Meldung auf das Byte +0x60 von `TBOaudio` gesetzt (`0x4206cc0`) – der rohe Wert der Box, nicht der auf 0–255 umgerechnete (Deutung „Lautstärke" ist Annahme, zum Rechenweg des Reglers passend).
- **Ergebnis eines synchronen Aufrufs (`0x41eddb4`, belegt):** nur bei offener Datenbank und Antwortmerker ≠ 0; Merker der Nachricht auf 0; unter der Sperre neuen Block anlegen: +0 = Feld +0 der Nachricht, +8 = deren Absender (+0x10), +0x0C = deren Name, +0x10 = eigener Teilnehmer, +0x14 = deren Feld +0x14, +0x1C = Länge, +0x20 = Daten; dann im Block, auf den Feld +0 der Nachricht zeigt, +4 = 0 und +0 = Verweis auf den neuen Block. Im Nachbau seit 2026-12-01: `TBeoIpc.Result`, `TCustomNode.Result`, `TSystem.LastVolume`; an der Anlage bestätigt, der Volume-Regler stellt die Lautstärke. Bass und Treble an der Anlage bestätigt (2026-12-01).
- **Regler auf „Adjust" (Formular `TAdjustForm`, belegt):** Volume Min 12, Max 62, Schritt 2, Startstellung 20; Balance −7…7; Treble und Bass −6…6.
- **Drosselung von VolumeUp/VolumeDn im Original (`TBOaudio` `0x41e7c64`/`0x41e7cec`, belegt):** nur wenn Merker +0x76 gesetzt; liegt der letzte Schritt (+0x8c, `GetTickCount`) weniger als +0x90 = 20 ms zurück, wird der Schritt verworfen. Innerhalb von +0x94 = 150 ms und mit Merker +0x77 = 1 geht der schnelle Schritt `0x82` statt `0x80` an die Box (Werte gesetzt bei `0x41e69ed`/`0x41e69f7`). Der Nachbau drosselt nicht; die Konfiguration schickt die Schritte im 15-ms-Takt, beim Ziehen mit der Maus überschießt der Nachbau deshalb (Besitzer: „mit mouse move sehr unregelmäßig"; Ursache Vermutung, nicht gemessen).
- **Absturz beim Speichern in „BeoPort Configuration" (2026-12-01, an der Anlage):** BeoIpcConfig meldet um 16:35:30 eine Zugriffsverletzung (Schreiben, in `Vcl50.bpl`); unmittelbar davor bricht der Nachbau in `TBeoIpc.MapBody` mit „Die Generation im Body passt nicht zum Head" ab, danach hängt BeoPlayer. Lesart (Vermutung, aus dem Original abgeleitet): Ein anderes Programm vergrößert gerade den Body und stürzt dabei ab. Das Vergrößern im Original (`0x41e9ff8`, belegt) zählt zuerst die Generation im Head hoch und setzt die neue Größe (alte Größe + Bedarf auf `0x4000` aufgerundet), legt dann `Body.<neue Generation>` an (`0x41e8e8c`: Bereich öffnen/anlegen `0x41e89e4`; neu angelegt → Methoden +0x14 und +0xC des Heap-Objekts, sonst +0x10 – Umkopieren vermutlich dort, nicht gelesen) und schreibt erst danach die Generation in den neuen Body. Bricht es dazwischen ab, gibt der `finally`-Block den Haupt-Mutex frei, und die anderen sehen Head-Generation ≠ Body-Generation.
- Das Original behandelt diesen Fall beim Auffrischen (`0x41e9d30`, belegt) ohne Absturz: Stimmen Datengröße (`0x1c`) oder Generation des neu zugeordneten Body nicht, schließt es die Datenbank (Merker +0x2c, Nachrichtenfenster und Mutexe schließen, offen-Merker +0xa4 = 0, Ereignis +0xb8). Der Nachbau wirft stattdessen eine Ausnahme. Warum das Vergrößern in BeoIpcConfig abstürzt (z. B. wegen der vom Nachbau angelegten Body-Kopfwerte), ist offen.
- **Quellenwechsel am Master (2026-12-02, an der Anlage):** BeoPlayer zeigt weiter die alte Quelle. Mitschnitt: nach CD über BeoPlayer wählt der Besitzer am Master Radio; die Box meldet `LINK_CONNECT_STATUS` (0x44) mit Zustand 7 und Quelle 0x8D (CD), danach `PRI_SYSTEM_STATUS` (0x82) mit Quelle 0x6F. Der Nachbau wertet 0x44 nur beim eigenen Wählen aus (Zustand 5) und 0x82 nur für die eigene, laufende Quelle; MlCd bleibt deshalb offen.
- **Verteiler im Original (`TMLgenericDevice`, `0x41d7a84`, belegt):** Typ 0x14 mit Payload 0x44 → `0x41d8588`, 0x82 → `0x41d88e0`, 0x87 mit Unterart 4 → `0x41d8a34`; Typ 0x0A mit 0x10 → Methode +0x88. Zählung ab dem Ziel-Byte des ML-Telegramms (USB-Rahmen − 3).
- **0x44 im Original (`0x41d8588`, belegt):** Zustand (Byte 9) 5: nur wenn das Gerät gerade selbst wählt (+0x30 = 1, +0x31 = 5) oder der Merker +0x4e des Systems gesetzt ist, und nur für die eigene Quelle (Byte 11): Gerät läuft (+0x66 = 1), Activator, Ereignisse +0x88 und +0x78, Methoden +0x84 und +0x58(9). Zustand 7, eigene Quelle, Gerät läuft: Ereignisse +0x90 und +0x88 mit 1, bei Merker +0x6c Kennwerte merken und SoftStandby-Telegramm (`0x41d8324`), danach – außer +0x61 und +0x62 sind beide gesetzt – Methode +0x88 mit 1. Zustand 9: je nach Wert aus Byte 14/15 Methode +0x58 mit 0x0B oder 0x10. 
- Methode +0x88 von `TMLgenericDevice` (`0x41d6ffc`, belegt): setzt das Gerät zurück – läuft nicht mehr (+0x66 = 0), Wählzustand +0x30/+0x31, Activator, Status- und Kennfelder auf 0, Zeitgeber aus; mit Merker 1: Ereignis +0x78 (wenn es lief), Ereignis +0x38 (wenn es gerade wählte), bei geänderten Feldern Methode +0x84 = Ereignis +0x80 (Status-Behandler der Quelle). Folge im Nachbau-Bild: `MlCd` bekommt „läuft nicht" und schließt (`DoClose`, `OnClose` an alle).
- Merker +0x4e: `TMLcentralSources` setzt ihn bei 0x44 Zustand 7, wenn das ML-Telegramm mindestens 22 Byte lang ist (`0x41d9f4c`–`0x41d9f6f`, belegt); das Gerät löscht ihn, wenn es danach mit Zustand 5 als gewählt gilt. Damit öffnet das Original eine am Master gewählte Quelle nur, wenn danach Zustand 5 für sie kommt. Im Mitschnitt des Besitzers ist das Telegramm mit Zustand 7 nur 18 Byte lang und es folgt kein Zustand 5 für Radio; nach dieser Lesart schließt das Original dort nur CD und öffnet Radio nicht (Vermutung, nicht am Original-Programm beobachtet).
- Was BeoPlayer nach einer Bass- oder Treble-Änderung anzeigt (beim Besitzer bleibt „Vol"), ist nicht gelesen.
- Idee, nicht ausprobiert: Ein WinUSB-Gerät meldet die Schnittstellen-GUID, die in seinem Registry-Wert `DeviceInterfaceGUIDs` steht. Trüge die Box dort die GUID des alten Treibers, würde die Prüfung sie finden. Das ist ein Eingriff in die Treiber-Einstellung des Rechners und nur nach Freigabe des Besitzers zu versuchen.

#### Bedienbefehle an eine ML-Quelle (2026-12-01, aus den Bytes, belegt)

Verteiler `0x4201b80` (Methode +`0xA8` von `TMlSource`). Bei `SystemConfiguration` 5 (und 7 unter einer Zusatzbedingung) ruft er direkt Methode +`0x40` am Systemobjekt mit Ziel `0xC0`/`0xC1` und dem Tastencode. Sonst – also auch bei Konfiguration 3 – ruft er je Befehl eine virtuelle Methode der Quelle (+`0xF8` bis +`0x12C`). Diese prüfen, dass das Gerät aktiv ist und das zugehörige Ereignis angeschlossen ist, und rufen dann das Tasten-Ereignis (Objekt +`0x490`) mit dem Code. Die Konstruktoren der Quellen schließen die Ereignisse an Methoden des Geräteobjekts an (Radio `0x4201190`: nur Schritt auf/ab und das Tasten-Ereignis; CD, Tape, Aux zusätzlich Play, Stop, Wind, Rewind).

| Befehl | Code | Befehl | Code |
|---|---|---|---|
| `StepUp` | `0x1E` | `ControlYellow` | `0xD4` |
| `StepDown` | `0x1F` | `ControlGreen` | `0xD5` |
| `Play` | `0x35` | `ControlBlue` | `0xD8` |
| `Stop` | `0x36` | `ControlRed` | `0xD9` |
| `Wind` | `0x34` | `Language` | `0x46` |
| `Rewind` | `0x32` | `Random` | `0xC1` |
| `ShiftDigit` | `0xC0` + Ziffer (16 Byte Daten, Ziffer bei +8) | `Digit` | Ziffer 0–9 (so im Zweig für Konfiguration 5; die Methode `0x4202680` für die anderen ist nicht gelesen) |

Gerät (`0x41d7e04`): legt Zustand 4 (`SourceControl`) mit dem Code auf den Stapel, nur wenn das Gerät aktiv ist. Automat `0x41d7340`: Schlüssel anfordern → bei Gewährung Telegramm aus `0x41d824c` → Schlüssel frei; keine Master-Abfrage.

Tasten-Telegramm: `<Ziel> <Absender> 01 0A 00 00 00 0D 02 01 <Quelle> <Code>` + Prüfsumme + `00`; Ziel `0xC1` bei Audio-, `0xC0` bei Video-Geräten, Absender nach `SystemConfiguration`. Beispiel Radio, Schritt auf, Knoten `0x2A`: `C1 2A 01 0A 00 00 00 0D 02 01 6F 1E 93 00`.

Beim Schritt auf/ab sendet die Quelle zusätzlich `PictureBlank` an den Teilnehmer `Video` (`0x4203cfc`, 800 ms); der Nachbau lässt das weg.

Rückmeldungen (Status-Behandler der Quelle `0x4202c38`, angeschlossen an Gerät +`0x80`): umfangreich und stark auf Video ausgelegt, noch nicht gelesen. Der Nachbau meldet dem BeoPlayer deshalb weder Sender- noch Titelnummer.

#### Antworten einer Quelle auf `Create` und `Open` (2026-12-01, aus den Bytes, belegt)

- Hilfsroutine `0x41ee8dc`: wahr, wenn die Nachricht kein synchroner Aufruf ist (Feld +`0x04` = 0). Bei einem synchronen Aufruf antwortet der Behandler über `0x41ee8b4` (Ergebnis), sonst mit einer eigenen Nachricht an den Absender.
- `Create` (`0x41ef338`): Antwort `OnCreate` ohne Daten an den Absender bzw. leeres Ergebnis.
- „Offen" heißt bei einer Quelle (Methode +`0x34` = `0x41f036c`): Objektfeld +`0x17C` = 1; das ist der Wert der Eigenschaft `Active`.
- `Open` (`0x41f0c20`): merkt sich die 25 Datenbytes (Objekt +`0x180`). Schon offen → `OnOpen` mit 12 Byte (erstes Feld 1) an den Absender. Sonst die Öffnen-Methode (`0x41ef41c` → +`0x44`); ist die Quelle danach noch nicht offen, `OnOpen` mit erstem Feld 0 an den Absender. In beiden Fällen 12 Byte Ergebnis.
- Öffnen-Methode `TMlSource.DoOpen` (`0x420285c`): setzt `Active` still auf den Gerätezustand. Gerät läuft → `OnOpen` **an alle** mit 12 Byte `{Activator, 1, Position}` (Debug-Text „Generation OnOpen with Activator=…, Postion=…"); Activator aus Gerätefeld +`0x67` (über `0x4204124` umgesetzt, 1 → 2), Position aus Gerätefeld +`0x5D`. Gerät läuft nicht → `SetDeviceActive(1)`; der Status-Behandler `0x4202c38` ruft `DoOpen` erneut, sobald das Gerät läuft.
- Beobachtet am 2026-12-01 (Log des Nachbaus): BeoPlayer schickt je Quelle `Create` und bei der Wahl `BeforeOpen` an `System` (36 Byte), dann `Create` und `Open` (25 Byte) an die Quelle. Danach kam bei „Sender weiter" **kein** Befehl an; bei • kurz blendete BeoPlayer die Leiste aus (`OnGUI` 0) und meldete sich sofort geordnet ab (`Close`/`Destroy` an alle Quellen und `System`).
- Der Nachbau beantwortete `Create` und `Open` bis dahin nicht und meldete `Active` = 1 und ein leeres `OnOpen` schon beim Anmelden. Vermutung: Deshalb hält BeoPlayer die Quelle nicht für geöffnet und sendet keine Bedienbefehle. Gegenprobe am 2026-12-01 mit dem Stand vor dem Umbau auf die Originalnamen: auch dort kam kein Bedienbefehl an; der Umbau ist nicht die Ursache.
- `Close` (`0x41f0d44`, belegt): Quelle nicht offen → `OnClose` mit 4 Byte, Wert 1, an den Absender. Sonst Schließ-Methode; ist die Quelle danach noch offen (Gerät läuft aus) → `OnClose` mit Wert 0 an den Absender. Schließ-Methode `0x4202a6c`: `Active` still auf den Gerätezustand; Gerät läuft nicht → `OnClose` mit Wert 1 an alle; sonst `SetDeviceActive(0)`. Status-Behandler bei inaktivem Gerät (`0x4203135`): ist die Quelle noch offen, ruft er die Schließ-Methode.
- Aktivator-Umsetzung `0x4204124`: 0 → −1, 1 → 2, 2 → 7, 3 → 0, sonst −1. Gerätefeld +`0x67` wird beim Auslösen der Quellenwahl (`0x41d716d`) und in der Auswertung des LINK_CONNECT_STATUS (`0x41d8675`) geschrieben, +`0x5D` bei `0x41d8054`; welche Werte dort stehen, ist nicht gelesen.
- Nachbau seit 2026-12-01: `Create`, `Open`, `Close` werden wie oben beantwortet; `Active` wird erst gesetzt, wenn die Box die Verbindung zum Master bestätigt, dann `OnOpen` an alle. Annahmen: Aktivator 0, Position 0, unbesetzte Felder der Antworten 0; Ergebnisse synchroner Aufrufe fehlen.
- An der Anlage bestätigt am 2026-12-01 (Log des Nachbaus, 07:05): Nach `OnOpen` `{0, 1, 0}` an alle schickt BeoPlayer `StepUp`/`StepDown` an die laufende Quelle (16 Byte Daten, zweites Feld = Namensnummer der Quelle). Das Tasten-Telegramm wirkt: CD Titel 1 → 2 (`… 82 09 01 04 8D 02 …`), Radio Programm 1 → 2 → 3 (`… 6F 03 …`). Beim Umschalten CD → Radio meldet der Nachbau `OnClose` `{1}` für CD und `OnOpen` für Radio.
- • kurz bei laufender Quelle (Log 07:09:28): BeoPlayer schickt `BeforeClose` an `System` (12 Byte: Namensnummer der Quelle, `FFFFFFFF`, 0) und `Close` an die Quelle (8 Byte `FFFFFFFF 00000000`) und bleibt selbst offen. Der Nachbau sendet das HardStandby der Quelle (`… 11 02 02 01 00`) und schaltet den Ton der Box ab; der Master spielte weiter (Beobachtung des Besitzers). Danach ließ sich RADIO neu wählen. `BeforeOpen`/`BeforeClose` beantwortet der Nachbau noch nicht (Original `0x41f2954`/`0x41f2a00`: Ereignis, `OnBeforeOpen`/`OnBeforeClose` mit 16 Byte an alle, 16 Byte Ergebnis).
- BeoPlayer schickt `Wind` auch an `MlRadio`; im Original ist das beim Radio nicht angeschlossen, der Nachbau ignoriert es ebenso.

#### Rückmeldungen an BeoPlayer: `Status` und `Sound` (2026-12-01, aus den Bytes, belegt)

Eigenschaft `Status` einer Quelle (`UpdateStatus`, `0x41f0684`): `0x120` Byte ab Objekt +`0x1CC`, gesetzt mit Meldung `OnStatus` an alle. Feldnamen aus dem Debug-Text: acht 32-Bit-Werte `Position`, `MediaPosition`, `Activity`, `Blanking`, `Tuning`, `RecordingSource`, `RecordingTarget`, `Random`, danach `0x100` Byte Text `Formatted`. Daneben `StatusTag`/`OnStatusTag` (`0x41f0614`), nicht weiter gelesen.

- Herkunft der Werte (Methode +`0xE0` je Quelle; Radio `0x42012ec`, Tape `0x41fa564`, Aux `0x41f969c`): `Position` = Gerätefeld +`0x5C` (`0xFF` wird −1), `Activity` = Gerätefeld +`0x5B`. CD (`0x4200d84`) zusätzlich `MediaPosition` = Gerätefeld +`0x5E` (16 Bit; `0xFFFF` und 0 werden −1) und weitere, nicht gelesene Felder.
- Die Gerätefelder füllt die Auswertung des PRI_SYSTEM_STATUS (`0x41d88e0`): nur für die eigene Quelle (Byte 11) und nur bei laufendem Gerät; Byte 12 → +`0x5C`, Byte 13 → +`0x5B`, Byte 17/18 → +`0x5E` (sonst `0xFFFF`), ab Byte 20 Text. Danach ruft sie das Status-Ereignis des Geräts.
- Der Status-Behandler der Quelle (`0x4202ce3`–`0x4203043`) holt die Werte, vergleicht die `0x120` Byte mit der zuletzt gemeldeten Fassung und ruft nur bei Änderung `UpdateStatus`.

Eigenschaft `Sound` von `System` (`UpdateSound`, `0x4206ae8`–`0x4206c98`): `0x24` Byte, neun 32-Bit-Werte, gesetzt mit `OnSound`, wenn sich etwas geändert hat. Feldnamen aus dem Debug-Text: `Volume`, `Bass`, `Treble`, `Balance`, `Loudness`, `Speaker`, `Headphone`; der achte ist 0 oder −1 (Klang-Objekt +`0x6D`), der neunte kommt aus Objekt +`0x1AC` („PLConnectVar").

- `Volume`, `Bass`, `Treble`, `Balance` werden über `0x4204340` aus ihrem Wertebereich auf 0 bis 255 umgerechnet: (Wert − Minimum) × 255 / (Maximum − Minimum); Lautstärke 1 ergibt mindestens 1. `Loudness`, `Speaker` (stumm) und `Headphone` sind die Merker +`0x64`, +`0x75`, +`0x73` des Klang-Objekts.
- Wertebereiche (`0x41e6d5c`): ohne Merker +`0x77` Lautstärke 0–72, Balance, Bass, Höhen je −7…7; mit Merker 0–90, ±9, ±6, ±6.
- Die Rohwerte stammen aus `INF`/`Sound` der Box (`0x41e74a7`): Lautstärke (Bit 7 = Loudness), Bass, Höhen, Balance. Beobachtet am 2026-12-01: Die Box meldet das nach jedem Schritt, in Zweierschritten (`22`, `24`, `26` …).
- Beobachtet: Ohne `Sound` zeigt BeoPlayer beim Verstellen nur „Vol__".
- Nachbau seit 2026-12-01: `Status` mit `Position` und `Activity` (CD auch `MediaPosition`), `Formatted` leer; `Sound` mit den ersten sechs Werten. Annahmen: Wertebereich 0–72/±7, `Headphone` 0, achter Wert −1, neunter 0, Rundung nach .NET-Art. An der Anlage bestätigt am 2026-12-01: BeoPlayer zeigt Lautstärke und Sender-/Titelnummer an (Bestätigung des Besitzers).

#### Klang-Befehle an `System` (2026-12-01, aus den Bytes, belegt)

Die Hauptklasse meldet zusätzlich zur Basisklasse eigene Befehle an (ab `0x4204448`, je Befehl Name und Behandler). Die Behandler rufen das Klang-Objekt (`TBOaudio`, Methodentabelle `0x41e68c4`, erreichbar über das Hauptobjekt +`0x410` → +`0x54`); dessen Methoden senden die in Abschnitt 4a genannten Box-Befehle. Alle wirken nur, wenn der Ton der Box aktiv ist (Objekt +`0x76`).

| IPC-Befehl | Behandler | Daten | `TBOaudio` | Box |
|---|---|---|---|---|
| `VolumeUp` | `0x42077c0` | keine | Methode +`0x50` (`0x41e7c64`) | `EB 80`; bei schneller Folge und gesetztem +`0x77` `EB 82` |
| `VolumeDn` | `0x42077f4` | keine | Methode +`0x54` (`0x41e7cec`) | `EB 81` bzw. `EB 83` |
| `VolumeChange` | `0x4207828` | 4 Byte, erstes = Wert | `0x41e77ec` | `EB <Wert>`; nur im erlaubten Bereich (+`0x65`…+`0x66`), ohne +`0x77` auf gerade Werte gerundet |
| `BassChange` | `0x420784c` | 4 Byte, erstes = Wert | `0x41e7860` | `EC <Wert>` |
| `TrebleChange` | `0x4207890` | 4 Byte, erstes = Wert | `0x41e7890` | `ED <Wert>` |
| `BalanceChange` | `0x42078d8` | 4 Byte, erstes = Wert | `0x41e7830` | `EE <Wert>` |
| `LoudnessChange` | `0x4207920` | 4 Byte, ≠ 0 = ein | `0x41e78c0` | `EF FF` / `EF 00` |
| `LastVolume` | `0x4207794` | – | nicht gelesen | – |

- Verteiler von `TSystem` für die Befehle der Basisklasse (ab `0x4206fe0`, belegt). Bei `SystemConfiguration` 5 (und 7 unter Zusatzbedingung) gehen `VolumeUp`, `VolumeDown`, `MuteSpeaker` als Tastencodes `0x60`, `0x64`, `0x0D` an den Master. Sonst (ab `0x4207178`): `VolumeUp`/`VolumeDown` → `TBOaudio` +`0x50`/+`0x54`, danach bei stummen Lautsprechern (+`0x75`) Freigabe über `0x41e7fe8`; `BassUp`/`BassDown` → `0x41e7860`, `TrebleUp`/`TrebleDown` → `0x41e7890`, `BalanceLeft`/`BalanceRight` → `0x41e7830`, `Loudness` → `0x41e78c0`, `MuteSpeaker` → `0x42056ec`, `MuteHeadphone` → `0x41e7e3c`.
- `MuteSpeaker` (`0x42056ec`, Debug-Text „MuteListenIn", belegt): Läuft keine Quelle, startet es „ListenIn". Sonst kehrt es die Stummschaltung der Lautsprecher um (`TBOaudio` +`0x80` = `0x41e8038`: `EA 80` stumm, `EA 81` frei, Merker +`0x75`), trägt den Zustand als sechsten von neun 32-Bit-Werten in die Eigenschaft `Sound` ein (`0x24` Byte) und meldet `OnSound`, wenn sich etwas geändert hat. Bei Kopfhörer-Betrieb (+`0x72`) schaltet es stattdessen die Lautsprecher-Versorgung um (`0x41e7efc`).
- Beobachtet am 2026-12-01: BeoPlayer schickt `MuteSpeaker` mit 8 Byte Nullen, Absender `SystemProxy:…`. Nachbau: kehrt die Stummschaltung um; `Sound`/`OnSound`, ListenIn und Kopfhörer fehlen. Mute an der Anlage bestätigt (Besitzer, 2026-12-01).
- Vor jedem Lautstärke-Schritt hebt `0x41e6e94` eine bestehende Stummschaltung auf.
- **`MuteHeadphone` (BeoPlayer-Taste „MuteHP"; Verteiler von `TSystem` `0x420742d`, belegt):** `TBOaudio.SetHeadphoneMute(nicht +0x73)` (`0x41e7e3c`); ist der Kopfhörer danach nicht stumm, folgt `VolumeChange` mit der rohen Lautstärke +0x60 (`0x41e77ec`). `0x41e7e3c`: nur bei Ton aktiv (+0x76) ein Telegramm `WR`/`HeadPhoneMute` (`F2`; Objekt-Ordinal 7, laut Tabelle oben `F2` bei `0x41e7661` mit denselben Parametern – meine erste Deutung `E6` war falsch, die Ordinale sind nicht Objektnummer + 1): ab Box-Firmware-Wort ≥ 0x27 (Feld +0x4a am Box-Objekt) der Wert selbst (1 stumm, 0 frei), sonst umgekehrt; danach +0x73 = Wert und Ereignis +0x38 (Klang geändert). +0x73 ist der siebte Wert `Headphone` der Eigenschaft `Sound`.
- `TBOaudio.Initialize` (`0x41e760c`, belegt): Kopfhörer stumm (+0x73 = 1), Lautsprecher stumm (+0x75 = 1), Versorgung aus (+0x74 = 0), Ton inaktiv (+0x76 = 0); `WR`/`Device` 01; `RD`/`HeadPhoneSwitch` (`26`) fragt die Kopfhörer-Buchse ab. Beim Quellen-Einschalten (`0x4212375`): steckt ein Kopfhörer (+0x72), wird er freigegeben (`0x41e7e3c` mit 0), sonst Lautsprecher-Versorgung ein und Mute aus. Nicht nachgebaut.
- An der Anlage 2026-12-02: Nachbau schickte `E6 01`/`E6 00` – ohne Wirkung (richtig wäre `F2`). Nach Umstellung auf `F2` und Startwert „stumm" funktioniert „Mute HP" (Besitzer bestätigt, 2026-12-02).
- Beobachtet 2026-12-02: Der Nachbau kennt `MuteHeadphone` nicht; „MuteHP" bleibt ohne Wirkung. Die Box antwortet beim Start auf `RD`/`Versions` mit `49 01 30 01 03`; welches Wort davon +0x4a ist, ist nicht gelesen, jede Paarung ist aber ≥ 0x27 (Annahme: neue Firmware, also Wert selbst).
- Besitzer testet den Quellenwechsel am Master nicht mit dem Original-BeoIpcML (2026-12-02); das Verhalten dort bleibt Lesart.
- Mitschnitt 14:18:23 (Besitzer): Beim Wechsel am Master kommt zuerst `82 … 04 6F` (Master meldet Radio), 70 ms später 0x44 Zustand 7 für CD. Die Folgerung weiter oben, das Original öffne die neue Quelle nicht, ist damit **nicht haltbar**: Im Original gibt es eine eigene Strecke „ActivateSourceInTobler" (Texte ab `0x41f5f50`: „ActivateSourceInTobler 1…7", „Async start/end", „DeviceACTIVATOR=", „…we do not have a source change"), dazu `TMlSourceProxy` und „Timer Activated source triggers a ReactivateFromML-event". Noch nicht gelesen.
- **ActivateSourceInTobler (belegt, 2026-12-02):** Methode `0x41f5478` = virtueller Slot +0xF8 der Klasse `TMlSourceProxy` (Kette `TMlSourceProxy` ← `TIpcSourceProxy` ← `TCustomNode`, VMT `0x41f3fc0`; dieselbe Methode auch in `TPcVideoProxy`, `TPcWebProxy`, `TPcPhotoProxy`, `TPcNavigatorProxy`, `TPCCdProxy`). Die Klasse steht nur in `BeoIpcML.exe`, nicht in BeoPlayer. Kern: Befehl **`Activate` an `SourceControl`** (BeoPlayer) mit 0x25 Byte Daten, darin +8 „Sender" (aus dem Activator über `0x41f76f4`) und +0x1D „Position" (Debug „Generating ipcActivateA/B with Sender=…, Position=…"); in anderen Zweigen `SourceOpen`, `Reactivate` und `DeBlank` an `System`, Sonderfälle für PcNavigator/PcNetMusic/PcNetRadio mit Aufschub-Zeitgeber. Aufgerufen aus der Zustandsmaschine des Proxys (`0x41f4998` ff., Debug „KLU: …"), abhängig von dessen Methoden +0xB8/+0xBC/+0xB4 (Activator). `TMlSource` (MlCd, MlRadio …) hat an Slot +0xF8 eine andere Methode (`0x4202194`).
- Korrektur (belegt): `TMlSourceProxy` selbst wird nirgends angelegt; angelegt werden nur die Unterklassen `TPCCdProxy`, `TPcNavigatorProxy`, `TPcPhotoProxy`, `TPcWebProxy`, `TPcVideoProxy` (`0x4214fef`–`0x42151db`, Klassenverweis jeweils VMT+0x12F). ActivateSourceInTobler gilt also für **PC-Quellen** in anderen Programmen, nicht für MlRadio/MlCd. Die folgende Vermutung ist damit für ML-Quellen hinfällig. Für ML-Quellen bleibt der Weg Gerät läuft → `TMlSource.DoOpen` → `OnOpen` an alle mit Activator; mit den Telegrammen aus dem Mitschnitt (nur 0x82 und 0x44 Zustand 7, kein Zustand 5 für Radio) habe ich im Original keine Stelle gefunden, die das Radio-Gerät auf „läuft" setzt. Nachgelesen (belegt): Die 0x87-Auswertung `0x41d8a34` übernimmt für die eigene Quelle nur Kennwerte (+0x5e, +0x5c, +0x5b, +0x64, +0x63) und meldet den Status (+0x84), setzt das Gerät aber nicht auf „läuft". `TMLlistenInDevice` (`0x41d9504`, `0x41d8f64`) arbeitet nur, wenn der PC selbst ListenIn anstößt (eigener Zustand +0x30 = 1 bzw. 3). Ergebnis: Mit den Telegrammen des Mitschnitts setzt das Original kein ML-Gerät auf „läuft"; BeoPlayer bekäme dann kein `OnOpen` für Radio. Offen bleibt, ob das Original dem Master etwas schickt, wodurch der Master beim Wechsel zusätzlich 0x44 Zustand 5 an den PC meldet (Texte „ActiveSourceLogQuery", „ActiveSourceLogReady/Fail", „SetSource: LinkLog is not Active").
- Nachgelesen (belegt, 2026-12-02): Die LinkLog-Strecke gehört zu `TPCMLmaster` (VMT `0x41dd398`, Zustandsmaschine `0x41e0000`–`0x41e1800`, „Request LinkLog from AM/VM", „Dropped adding to LinkLog and sending LINK_CONNECT_STATUS/CONNECTED") und zu `TAudioLinkLog`/`TAudioLinkLogQuery`/`TAudioLinkLogServe` (`0x41d17xx`, `0x41d3d02`–`0x41d4337`): Das ist der PC **als Quelle** im Master-Link-Netz (Hörer-Liste der PC-Quellen), nicht die Anmeldung als Hörer einer Master-Quelle. Damit sind alle gefundenen Wege gelesen (Gerät 0x44/0x82/0x87, `TMLcentralSources`, ListenIn, PC-Proxys, `TPCMLmaster`); keiner öffnet bei einem Wechsel am Master mit den Telegrammen des Mitschnitts die neue ML-Quelle in BeoPlayer. Sicher klären lässt sich das nur mit einem Vergleich am Original-Programm (läuft auf dem ARM-Rechner des Besitzers nicht).
- **Was das Original bei „abgelöst" (0x44 Zustand 7) zusätzlich tut (belegt, 2026-12-02):** `TMLcentralSources` verdrahtet je Gerät Ereignis +0x88 → eigenes +0x68 und +0x90 → eigenes +0x70 (`0x41d9a07`, `0x41d9a21`); `TMLserverAdmin` (VMT `0x420f288`) hängt sich dort an (`0x420fc46`: +0x68 → `0x42125b0`, +0x70 → `0x42125d0`). Zustand 7 feuert beide mit 1: `0x42125b0` ruft `TMLserverAdmin`-Methode +0x74 (`0x4212e34`) mit 1 = Merker +0x69 setzen, Lautsprecher stumm (`0x41e7fe8`, wenn Versorgung an) und Kopfhörer stumm (`0x41e7e3c`, wenn eingesteckt); `0x42125d0` setzt Merker +0x6a = 1. Das Original schaltet die Box also stumm, wenn der Master die Quelle des PCs ablöst.
- **`BeforeOpen` an `System` (`TSystem.IpcBeforeOpen` `0x4205aa4`, belegt, 2026-12-02):** Daten ≥ 0x1D Byte, erstes Wort = Namensnummer der zu öffnenden Quelle. Ist `SystemConfig` offen: nur `OnBeforeOpen` (0x21 Byte, Merker 0) an alle plus Ergebnis. Sonst: bei Video-Quellen (PcTV, MlTV, MlSat, MlVTape, MlVTape2, MlDvd, MlVAux) bzw. laufendem Video-Gerät `TBOaudio`-Methode `0x41e8120`, dann `PictureBlank` an `Video`; bei offenem `SystemConfig` dessen `ShutDown`; bei PcCd, PcNetMusic, MlRadio, MlCd `Close` an `Video`; **bei `PcPc`: `Open` an `PcPc` und `Close` an alle ML-Quellen** (MlCd, MlRadio, MlVtape, MlVtape2, MlAtape, MlTv, MlSat, MlVaux, MlDvd, MlDoorcam). Am Ende Ereignis +0x90 und `OnBeforeOpen` (0x21 Byte: Quelle + 0x18 Byte aus den Daten, Merker +0x1D = 1, bzw. 0 bei Merker +0x20c) an alle und als Ergebnis an den Aufrufer. Für N.Music (`PcNetMusic`) schaltet `IpcBeforeOpen` die Box also nicht selbst um; das geschieht vermutlich über `PcPc`/`TPCsources` (Text „TPCsources.prLocallySelectedChange-KLU"), noch nicht gelesen.
- **PC-Quellen (N.Music usw.) im Original (belegt, 2026-12-02):** BeoIpcML hält Proxys der PC-Programme (`TPcNetMusicProxy`, `TPCCdProxy` …). `TPcNetMusicProxy.SetDeviceActive` (`0x41feb88`): im System-Modus 7 und wenn das PC-Gerät nicht schon aktiv ist, „IR SimulLow" an den Master (`TMLsystem`-Methode +0x40 mit C0 → C1 und den Gerätefeldern +0x36/+0x35); sonst `TPCmusicDevice` Methode +0x78 mit 3 = `TPCgenericDevice.ActivateLocallySelected` (`0x41da7a8`): in Modus 5/7 ebenfalls das SimulLow-Telegramm, sonst Gerät „lokal gewählt" (+0x46 = 1, Activator +0x47), Ereignisse +0xa0/+0x70 und die Wahl-Zustandsmaschine (+0x54, +0x60). Gerätklassen `TPCgenericDevice` ← `TPCsoundDevice`, `TPCcdDevice`, `TPCtvDevice`, `TPCmusicDevice`, `TPCnavigatorDevice`, `TPCPhotoDevice`, `TPCWebDevice`, `TPCVideoDevice`, `TPCradioDevice`, `TPCdvdDevice`; Verwaltung `TPCsources`, PC als Quelle im Netz `TPCMLmaster` (LinkLog). Kurz: Das Original meldet die PC-Quelle beim Master an, und der Master schaltet auf den PC; der Nachbau hat diesen ganzen Teil nicht.
- **Ton-Weiche der Box (`TMLserverAdmin` `0x4212170`, belegt, 2026-12-02):** Aufgerufen nach Geräte-Ereignissen (`0x42125c7`, `0x421263c`) und Listen-Änderungen (`0x421204f`, `0x4212151`). Tut nichts, wenn ein Video-Gerät läuft (`TMLcentralSources` +0xd8/+0xd4), die Box nicht verbunden ist (`TMLsystem`+0x20) oder der Merker „vom Master stumm" (+0x69) steht. Sonst:
  - `ml` = Quellennummer des laufenden ML-Geräts (`0x41d9cec`); `bits` = ODER aller Geräte über `0x41d8064` (Bit 1 = Gerätefeld +0x62, Bit 2 = +0x61; beide gesetzt bei 0x44 Zustand 5 je nach Byte 10: 1 → +0x62/+0x64, 2 → +0x61).
  - `dist` = ein PC-Gerät verteilt ins Netz (+0x45, `0x41de074`, gesetzt von `SetDistributing` `0x41da588`), mit Sonderfällen über `TPCsources` +0xac/+0xa0/+0xa4; `lokal` = ein PC-Gerät ist „lokal gewählt" (+0x46, `0x41de0a8`, gesetzt von `ActivateLocallySelected`).
  - Weder `lokal` noch `ml`: Lautsprecher stumm (`0x41e7fe8`, wenn nicht schon), Versorgung aus (`0x41e7efc`, wenn an), Kopfhörer stumm (`0x41e7e3c`, wenn nicht schon).
  - `lokal`, `ml` oder `dist`: Ton der Box einschalten, falls aus (`WR`/`Device` über `0x41e80a8`, Methode +0x78); `SoundSw` Byte 0 = **4** bei Bit 2, sonst **1** bei `lokal` oder Bit 1, sonst 0; Byte 1 = `dist`; Byte 2 = Feld +0x70; gesendet nur bei Änderung (`TBOaudio` +0x7c). Danach bei frisch eingeschaltetem Ton und (`ml` oder `lokal`): Kopfhörer frei, wenn eingesteckt (+0x72), sonst Versorgung ein und Lautsprecher frei.
  - Gar nichts aktiv: `SoundSw` 0,0,1,0 und Ton der Box aus (`0x41e80a8` mit 0).
  - `SoundSw`-Bytes (`TBOaudio` +0x7c = `0x41e7bf8`, nur bei Ton aktiv gesendet, gemerkt in +0x6e…+0x71): Byte 0 Quelle, Byte 1 Verteilen, Byte 2 Feld +0x70, Byte 3 Stumm. Aktiv: `E5 04 00 00 00`; nichts aktiv: `E5 00 00 00 01`, dann `E7 01`.
  - **Auslöser (belegt):** `TMLserverAdmin` verdrahtet im Konstruktor (`0x420fb96`–`0x420fd27`): `TBOaudio` +0x30 (Kopfhörer-Buchse geändert) → `0x42123b8`; `TMLcentralSources` +0x50 → `0x4211e68` „Sender has just gone Active/UN-Active": ML-Gerät läuft → in Liste +0x70 aufnehmen und lokal gewählte PC-Geräte abwählen (PC +0x7c mit 0), sonst aus der Liste; danach Weiche. +0x68 → `0x42125b0` (Merker +0x69 über +0x74, bei 0 danach Weiche), +0x70 → Merker +0x6a, +0x90 → Weiche (Geräte-Ereignis +0xb0, wenn sich +0x61/+0x62 ändern, `0x41d789d`). `TPCsources` +0x50 → `0x42120ac`: PC-Gerät lokal gewählt/verteilt → in Liste und **alle laufenden ML-Geräte abmelden** (Methode +0xa4); sonst aus der Liste; danach Weiche. `TMLsystem` Verbindung (+0x48 → `0x421242c`): bei Verbindung Geräte-Status melden, PC-Geräte zurücksetzen; bei Trennung laufende Geräte und PC-Geräte melden.
  - Geräte-Ereignis +0x88 kommt bei 0x44 Zustand 5 (eigene Wahl/Master) mit 0 → Merker +0x69 aus, Weiche; bei Zustand 7 mit 1 → Merker an (stumm).
  - `TBOaudio` Felder (belegt): +0x60 Lautstärke, +0x61 Balance, +0x62 Bass, +0x63 Höhen, +0x64 Loudness (aus INF/Sound `0x41e7467`); +0x72 Kopfhörer eingesteckt, +0x73 Kopfhörer stumm, +0x74 Versorgung, +0x75 Lautsprecher stumm, +0x76 Ton aktiv (`WR`/`Device` 00 = aktiv, 01 = aus, `0x41e80a8`). INF/HeadPhoneSwitch (`0x41e74fc`): +0x72 = Daten ≠ 0; bei Ton aktiv: eingesteckt → +0x73 = 0, +0x74 = 0, +0x75 = 1, sonst +0x73 = 1, +0x74 = 1, +0x75 = 0; Ereignis +0x30. Alle Stell-Methoden senden nur bei Ton aktiv, setzen den Merker aber immer.
  - Folgerung: `SoundSw` 1 = Ton vom PC-Eingang auf die Lautsprecher (lokale PC-Quelle), 4 = Ton vom Master Link.
  - Nachbau seit 2026-12-02 (Stufe 1): `TMLserverAdmin.UpdateAudio` mit Liste aktiver Sender und Merker „vom Master stumm", `TBOaudio` mit den Zuständen +0x72…+0x76 und SoundSw +0x6e…+0x71, `Initialize`, `LoadDefaults` (Startwerte liest BeoIpcML aus `HKCU\Software\Bang & Olufsen\Beolink PC`), INF/HeadPhoneSwitch; `TMLgenericDevice` mit `ListenLocal`/`ListenLink`, `OnActiveChange`, `OnMuteByMaster`. `SpeakersOn`/`SpeakersOff` entfallen. Noch offen: PC-Geräte (lokal gewählt/verteilen), Aufrufstelle von `Initialize` im Original. Nicht an der Anlage geprüft. Der Nachbau setzt bisher fest 4 und kennt `lokal`/`dist` nicht.
- **PC-Geräte (Units `PCgenDev`, `PCsysDev`, `PCsrc`; belegt, 2026-12-02):** `TPCsources` (Konstruktor `0x41dd55c`) legt an: Sound „PC" (+0x94), CD „CD" (+0x98), TV (+0x9c, nur mit Schalter), Music „N.MUSIC" (+0xa0), Radio „N.RADIO" (+0xa4), DVD (+0xa8, nur Modus 4–8), Navigator (+0xac, außer abgeschaltet), Photo/Web/Video (+0xb0/+0xb4/+0xb8, alle mit Namen „PHOTO") in die Liste +0x48, verdrahtet je Gerät +0x68 → `0x41de75c`, +0x70 → `0x41de890` (`prLocallySelectedChange`), +0x80 → `0x41deafc`, +0x88 → `0x41deb10`, +0xa0 → `0x41deb24`, +0xa8 → `0x41deb38`, und je nach `SystemConfiguration` (Registry, beim Besitzer 3) die `TPCMLmaster` für 0xC1/0xC0. Gerätefelder: +0x34 Quellennummer (PC 0x47, CD 0x8D, N.MUSIC 0x7A, N.RADIO 0xA1, DVD 0x29, TV 0x0B, Navigator 0x47, Photo/Web/Video 0x3C), +0x35/+0x36 Kennung für SimulLow (N.MUSIC 1/0x94, N.RADIO 1/0x93 = Registry `NMusicDefaultLSAddress`/`NRadioDefaultLSAddress`), +0x3c Name, +0x39/+0x3a/+0x3b/+0x41/+0x42 Merker; +0x45 verteilt, +0x46 lokal gewählt, +0x47 Activator, +0x48 Zustand (2 aktiv, 6 frei).
  - `ActivateLocallySelected` (+0x78, `0x41da7a8`): außer in Modus 5/7 (dort SimulLow an den Master): Ereignis +0xa0 mit 1, +0x46 = 1, +0x47 = Activator, Ereignis +0x70, bei geänderter Aktivität (+0x45 oder +0x46) Methode +0x54 (Zustand, Ereignis +0x78), Methode +0x60 (Ereignis +0x90), ggf. +0xa0 mit 0. `DeactivateLocallySelected` (+0x7c, `0x41da8e4`): spiegelbildlich, +0x46/+0x47 = 0, Ereignis +0xa0 mit 0 (wenn nicht +0x3b), +0x70, +0x54, +0x60, bei Merker Ereignis +0xa8.
  - `prLocallySelectedChange` (`0x41de890`): wird ein Gerät lokal gewählt, wählt es alle anderen lokal gewählten ab (+0x7c mit 0); verteilende andere (außer Navigator, N.MUSIC↔N.RADIO) werden über `TPCMLmaster` bzw. Methode +0x78 beendet; danach Ereignis +0x50 → `TMLserverAdmin` `0x42120ac`: Gerät aktiv → in Liste +0x70 und **alle laufenden ML-Geräte SoftStandby** (+0xa4 = `0x41d7fb0`), sonst aus der Liste; dann Weiche → `SoundSw` 1 (PC-Eingang).
  - Nachbau seit 2026-12-02 (Stufe 2): `src/MLsrv/PCgenDev.cs`, `PCsysDev.cs`, `PCsrc.cs`; `TMLserverAdmin.PcSenderChange` (`0x42120ac`) und der PC-Teil von `0x4211e68`; Weiche liest „lokal"/„verteilen" aus `TPCsources`. Ohne Auslöser (Proxys, Stufe 3) noch ohne hörbare Wirkung. Dazu `MuteSpeaker` nach `0x42056ec` mit Kopfhörer-Zweig (Versorgung umschalten) und ListenIn-Zweig (nur Hinweis, ListenIn nicht nachgebaut); `TBeoIpc.GetProperty` (`0x41ebabc`) und `TCustomNode.GetProperty` (`0x41eef84`) zum Lesen fremder Eigenschaften.
- **Proxys der PC-Programme (belegt, 2026-12-02):** Beim Start legt BeoIpcML (`0x4214fef` ff.) nach MlRadio/MlCd die Proxys `TPCCdProxy`, `TPcNetMusicProxy`, `TPcNetRadioProxy`, `TPcNavigatorProxy`, `TPcPhotoProxy`, `TPcWebProxy`, `TPcVideoProxy` und `TIpcCommandHookProxy` an (Kette … ← `TMlSourceProxy` ← `TIpcSourceProxy` ← `TCustomNode`). Jeder `TCustomNode` bekommt zuerst den Namen `Format("%.8x%.8x%.8x%.8x", Prozess-Id, Thread-Id, Client-Objekt, GetTickCount)` (`0x41eeb10`); `TIpcSourceProxy` macht daraus „Proxy:<Kennung>" mit Typ „SourceProxy" (`0x41f3464`), `SetTarget("PcNetMusic")` (`0x41f3860`) „PcNetMusicProxy:<Kennung>", dazu die Typen „SourceProxy;PcSourceProxy" (`0x41f39ec`). Methode +0x90 liefert die Namensnummer des Ziels.
  - `TMlSourceProxy.IpcOnBeforeOpen` (+0x100 = `0x41f4340`): Daten ≥ 0x21, Merker +0x1D = 1, Quelle (+0) = Ziel, Activator (+4) nicht 3…7, Eigenschaft „Active" des Ziels = 1 (`0x41f36e8`) → „LocallySelected !!": Methode +0xd8 mit 1, danach Gerätemethode +0x80 (Deblank). `IpcOnBeforeClose` (+0x104 = `0x41f43fc`): nur bei Quelle = Ziel und **ohne Nachfolger** (+8 = 0): +0xcc mit 0 und +0xd8 mit 0.
  - +0xd8 (`0x41fee4c` N.MUSIC, `0x41fdcc4` N.RADIO): Eigenschaft „LocallySelected" des Ziels setzen und `OnLocallySelected` melden (`0x41f780c`), dann bei 1 `ActivateLocallySelected(3)`, bei 0 `DeactivateLocallySelected` (mit Merker). PC-CD und Video ebenso, aber ohne die Eigenschaft; Photo/Web nichts, Navigator nur Merker +0x298.
  - Kette: BeoPlayer `BeforeOpen` an `System` → `TSystem.IpcBeforeOpen` → `OnBeforeOpen` (0x21 Byte, Merker +0x1D = 1) an alle → Proxy → PC-Gerät lokal gewählt → `TMLserverAdmin` → ML-Quelle SoftStandby, `SoundSw` 1.
  - `TSystem.IpcBeforeClose` (`0x42063f0`): Daten ≥ 0xC {Quelle, x, Nachfolger}; Entscheidung über `0x420c750` (ohne Nachfolger) bzw. `0x420b134` (mit Nachfolger, Eigenschaft „Distributing"); `OnBeforeClose` {Quelle, x, Nachfolger, Erfolg} an alle und als Ergebnis. Die beiden Entscheidungsroutinen sind nicht gelesen.
  - `TPCCdProxy` (belegt, 2026-12-02): Ziel „PcCd", Typen „SourceProxy;PcSourceProxy", verbunden mit dem PC-Gerät CD (+0x98). +0xd8 (`0x41ffd2c`): bei 1 `ActivateLocallySelected(3)` (`0x41ffd54`), bei 0 `DeactivateLocallySelected` – wie N.MUSIC, aber ohne Eigenschaft „LocallySelected". Nur SetDeviceActive (+0xcc, `0x41ffcf0`) ist abgeschaltet (Wert fest 0, also immer abwählen); SetDeviceDistributing (+0xc8/+0xdc) leer; +0xd4 Gerätemethode `0x41da9d4`, +0xd0 Deblank. (Korrektur 2026-12-02: Meine erste Lesart „PC-CD wählt nie lokal" war falsch, ich hatte +0xd8 nach dem ersten `ret` nicht weitergelesen.) TPcVideoProxy +0xd8 (`0x41f8454`) arbeitet genauso mit dem Video-Gerät.
  - `TPCMLmaster` (VMT `0x41dd398`, Methoden `0x41dec44`–`0x41e1800`, belegt): der PC als Quelle im Master-Link-Netz. Verteilen beginnt, wenn der Master ein `LINK_CONNECT_COMMAND` schickt („** We administer device to distribute" → SourceSelect mit LinkLog, `LINK_CONNECT_STATUS`, `SOURCE_SYSTEM_STATUS`, `UPDATE_SOURCE_USERS`), oder über „Fake_Link_Connect_Command"; Ende über HardStandby/STANDBY. Also ausgelöst vom Netz (anderer Raum wählt die PC-Quelle), nicht von BeoPlayer. Rund 0x2600 Byte Code plus `TAudioLinkLog*`; nicht weiter gelesen.
  - Nachbau seit 2026-12-02 (Stufe 3): `IpcSourceProxy.cs`, `MlSourceProxy.cs` (`IpcOnBeforeOpen`, `DoOpen` `0x41f44fc` bei `OnOpen` des Ziels), `PcNetMusicProxy.cs`, `PcNetRadioProxy.cs`; `TSystem.IpcBeforeOpen`. An der Anlage bestätigt (2026-12-02): N.Music schaltet die Box mit einem Klick auf den PC-Ton. Offen: `IpcBeforeClose`/`IpcOnBeforeClose`, übrige Proxys (PC-CD …), Deblank, Verteilen (Stufe 4).
- Beobachtet 2026-12-02: BeoPlayer schickt beim Wählen von N.Music `BeforeOpen` mit Quelle 0x69 an `System`; der Nachbau reagiert nicht, die Box bleibt auf dem Ton des Masters. Der Nachbau tut das nicht – daher hört der Besitzer den Ton der neuen Master-Quelle über die Box.
- Folgerung (Vermutung, überholt): Das Original hält in BeoIpcML zu jeder ML-Quelle einen `TMlSourceProxy`; meldet die Quelle, dass sie vom Master (nicht vom PC) aktiviert wurde, schickt der Proxy BeoPlayer `Activate`, und BeoPlayer öffnet die Quelle. Der Nachbau hat keine Proxys. Offen: wer die Proxys anlegt, welche Nachricht der Quelle den Proxy auslöst, Aufbau der 0x25 Byte, und wie die Quelle im Original bei einem Wechsel am Master „läuft" wird.
- `TMLcentralSources` hält unter +0xb0 ein `TMLlistenInDevice` (Elternklasse `TMLgenericDevice`, eigene Methoden +0x54, +0x58, +0x80, +0x88, +0x90) und reicht jedes Telegramm an alle Geräte (+0x90) weiter. Die Telegramm-Auswertung des ListenIn-Geräts (`0x41d8e48`) behandelt nur Typ 0x14 mit Payload 0x30 (Unterart 4 und 6), nicht 0x82 – sie erklärt den Quellenwechsel am Master nicht.
- Weitere Methoden von `TBOaudio`: +`0x58`/+`0x5C` → `EC 80`/`EC 81`, +`0x60`/+`0x64` → `ED 80`/`ED 81`, +`0x68`/+`0x6C` → `EE 80`/`EE 81`. Welche Befehle der Basisklasse (`BassUp`, `BassDown`, `TrebleUp`, `TrebelDown`, `BalanceLeft`, `BalanceRight`, `MuteSpeaker`, `MuteHeadphone`, `SaveSound`, `RestoreSound`) sie auslösen, ist nicht gelesen.
- Nachbau: die sieben Befehle der Tabelle sind verdrahtet, dazu `VolumeDown` wie `VolumeDn` (Annahme). Bereichsprüfung, Rundung und der schnelle Schritt fehlen. Welche Befehle BeoPlayer tatsächlich sendet, ist noch nicht mitgeschnitten. An der Anlage bestätigt am 2026-12-01: Lautstärke aus dem BeoPlayer verstellen funktioniert (Bestätigung des Besitzers).

#### Typen, Befehle, Eigenschaften (belegt)

- Typen (`0x41ee01c`): nur eine Zeichenkette im Teilnehmerobjekt (+0x3C, mit `;` getrennt). Ist der Teilnehmer schon offen, wird er geschlossen und mit den neuen Typen neu geöffnet; in die Datenbank kommen sie beim Öffnen (`0x41ee0f4`, Teilnehmersatz +0x10).
- Befehle (`0x41ee73c`): stehen **nicht** in der Datenbank. Lokale Liste (Objekt +0x40) aus Name, Namensnummer (+0xC) und Behandler (+0x18/+0x1C). Ein Befehl ist eine gewöhnliche Nachricht, deren Namensnummer der Befehlsname ist; die Zustellung (`0x41ee648`) sucht den Behandler über diese Nummer (`0x41ee708`).
- Eigenschaft setzen (`0x41ebb7c`: Teilnehmernummer, Namensnummer, Daten, Länge): Teilnehmer suchen und Lebendprüfung; vorhandene Eigenschaft gleichen Namens suchen (`0x41eb9f0`) und entfernen (`0x41ed044`); neuen Satz anlegen (`0x41ecf74`): `[next][Namensnummer][Länge][Daten ab +0xC]`. Die Liste hängt am Teilnehmersatz +0x18 (aus dem Aufräumen in `0x41eb5c8` abgeleitet). Andere Programme werden dabei nicht benachrichtigt; nur der Teilnehmer `Debug` bekommt eine Kopie. Die Meldung `OnMLServerIsRunning` ist deshalb eine eigene Nachricht.
- `0x41ebcd8`: globaler Mutex `Global\BeoIpc.a.<EXE-Pfad in Großbuchstaben, „\" durch „/" ersetzt>`.

#### Nachtrag 2026-12-01: Lücken geschlossen (aus den Bytes von `BeoIpcML.exe`, capstone; Abgleich nur lesend mit `Head`/`Body.1`)

Programmobjekt `TBeoIpc`, angelegt im Konstruktor `0x41ea2e8` (belegt). Der Konstruktor legt **keine** Namen in der Datenbank an; er merkt sich nur die acht Standardnamen als Texte, die Nummern kommen erst beim Öffnen (`0x41ea678`).

| Objekt+ | Inhalt |
|---|---|
| `0x24` / `0x28` | Nachrichtennummern von `RegisterWindowMessageA("WM_BEOIPC_NOTIFY")` / `("WM_BEOIPC_CALL")` |
| `0x30` / `0x34` | Haupt-Mutex / eigener Prozess-Mutex (`TBeoMutex`) |
| `0x38` / `0x40` | eigene Prozessnummer / Zeiger auf den eigenen Prozess-Eintrag |
| `0x44`, `0x48` / `0x4C`, `0x50` | Speicherbereich und Nutzdaten-Zeiger von `Head` / von `Body` |
| `0x54` / `0x58` | Liste der eigenen Teilnehmer / Namens-Zwischenspeicher |
| `0x5C` | Nachrichtenfenster, Behandler = `0x41eb320` |
| `0x64`–`0xA0` | acht Paare (Nummer, Text): `OnDied`, `OnAttach`, `OnDetach`, `Debug`, `OnNotify`, `OnCall`, `OnResult`, `OnProperty` |
| `0xA4` | Merker „geöffnet" |

Body auffrischen (`0x41e9d30`, Ghidra-Dekompilat, belegt): Voraussetzung Haupt-Mutex gesperrt (Assertion Zeile `0x254`). Stimmt die Generation im Kopf (`Head`+`0x104`) nicht mit dem ersten Feld des Body überein, wird `BeoIpc.<NAME>.Body.<Generation aus dem Kopf>` mit der Größe aus `Head`+`0x108` neu zugeordnet. Ist danach der feste Nutzbereich nicht `0x1C` groß oder die Generation immer noch ungleich, gibt das Programm auf: alle eigenen Teilnehmer als geschlossen markieren, Fenster, beide Speicherbereiche und beide Mutexe schließen, Merker „geöffnet" löschen, Ereignis (Objekt +`0xB8`) aufrufen. Die Zahl `<n>` in `.Body.<n>` ist also die Generation (wächst bei jedem Vergrößern), die Zahl in `.Mutex.<n>` die Prozessnummer.

Abgleich am 2026-12-01 (BeoPlayer und BeoTray liefen, Datenbank frisch): `Head` roh `138 138 120 128 10C`, Kennung `0xCF`, Generation 1, Größe `0x4000`; `Body.1` roh `4048 4048 430 15E8 1C`; fester Bereich `1, 7C, 30, 0, 1B24, 20F4, 2474`. Zwei Prozess-Einträge (Länge `0x14`, fünftes Feld 0), neun Teilnehmer-Einträge (Länge `0x1C`), Freiliste aufsteigend sortiert, letzter freier Block endet bei `0x4040` = Heap-Größe − 8. Alles passt zu den Tabellen oben. Die Namensnummern sind andere als am 2026-11-29 (Zähler jetzt `0x7C`): Nummern gelten nur für die Lebensdauer der Datenbank und müssen immer über den Namen geholt werden.

Ergänzung zu den Eintragsarten (belegt):

- Prozess-Eintrag, fünftes Feld (+`0x10`): Zähler offener Weckrufe (`0x41eb514` erhöht, `0x41eb320`/`0x41ee514` vermindern).
- Teilnehmer-Eintrag: +`0x0C` Weckmerker (`0x41eb514`), +`0x14` Anfang der Nachrichten-Warteschlange (`0x41ed130`), +`0x18` Anfang der Eigenschaftsliste (`0x41eb5c8`, `0x41ecf74`).
- Nachrichtenblock (`0x41ed130`: Länge = Daten + `0x24`; Voraussetzung Haupt-Mutex und Generation, Assertion Zeile `0x89A`): +`0x00` Verweis auf den nächsten Block der Warteschlange, +`0x04` Antwortmerker, +`0x08` Ziel, +`0x0C` Namensnummer, +`0x10` Absender, +`0x14` laufende Nummer, +`0x18` `GetTickCount`, +`0x1C` Datenlänge, +`0x20` Daten. Ein Block kann auch ohne Warteschlange angelegt werden (dann ohne Teilnehmer).

Synchroner Aufruf (`0x41ed964`, belegt; früher irrtümlich als „Eigenschaft lesen" notiert). Das ist der einzige Absender von `WM_BEOIPC_CALL`:

1. Nicht geöffnet → Ausnahme „Call: Not active". Hält der Aufrufer den Haupt-Mutex schon → Ausnahme „Call: Locked".
2. Haupt-Mutex sperren, auffrischen, Ziel-Teilnehmer suchen, Lebendprüfung; aus dessen Prozess-Eintrag Prozessnummer und Fenster-Handle holen.
3. Laufende Nummer (Body-Kopf +`0x08`) erhöhen. Nachrichtenblock **ohne** Warteschlange anlegen: +`0x00` = Verweis auf sich selbst, +`0x04` = `0xFFFFFFFF`, sonst wie oben. Gibt es `Debug` (weder Absender noch Ziel), bekommt er eine Kopie mit dem Namen `OnCall`.
4. Haupt-Mutex freigeben. Dann `BeoSendMessage(Fenster des Ziels, WM_BEOIPC_CALL, wParam = Prozessnummer des Ziels, lParam = Verweis auf den Block, Schalter, Zeitgrenze)` aus `BeoMediaCommunication.bpl` (Innenleben nicht gelesen; Vermutung: `SendMessageTimeoutA`).
5. Haupt-Mutex wieder sperren. Erfolg nur, wenn das Ergebnis der Fensternachricht = Verweis auf den Block ist. Steht dann im Block +`0x04` = 0, zeigt +`0x00` auf einen Antwortblock, dessen +`0x00` auf die Anfrage zurückzeigt; dessen Daten werden kopiert, der Antwortblock freigegeben. Der Anfrageblock wird immer vom Absender freigegeben. `Debug` bekommt `OnResult`.

Antwort des Empfängers (`0x41eddb4`, belegt): nur wenn die empfangene Kopie +`0x04` ≠ 0 hat (also ein Aufruf war), und nur einmal. Haupt-Mutex sperren, Antwortblock ohne Warteschlange anlegen (+`0x00` = Verweis auf die Anfrage, +`0x08` = ursprünglicher Absender, +`0x10` = antwortender Teilnehmer, Namensnummer und laufende Nummer übernommen), im Anfrageblock +`0x04` = 0 und +`0x00` = Verweis auf die Antwort setzen, freigeben, danach `ReplyMessage(Verweis auf die Anfrage)`.

Inhalt der zwei Fensternachrichten (Empfang `0x41eb320`, belegt). Beide werden nur beachtet, wenn die Datenbank geöffnet ist und wParam = eigene Prozessnummer:

| Nachricht | wParam | lParam | Ergebnis | Wirkung |
|---|---|---|---|---|
| `WM_BEOIPC_NOTIFY` (per `PostMessageA`) | Prozessnummer des Empfängers | Teilnehmernummer (Namensnummer des Teilnehmers) | = wParam | Warteschlange dieses Teilnehmers leeren (`0x41ee514`); bei lParam = 0 oder unbekanntem Teilnehmer nur den Weckzähler im Prozess-Eintrag vermindern |
| `WM_BEOIPC_CALL` (per `BeoSendMessage`) | Prozessnummer des Empfängers | Verweis auf den Nachrichtenblock | = lParam | unter Haupt-Mutex prüfen, dass Block +`0x00` = lParam; Block (Datenlänge + `0x24`) lokal kopieren, Mutex freigeben, an den Teilnehmer aus Block +`0x08` zustellen |

`PBeoIpcMessage` ist der Zeiger auf diese lokale Kopie des Nachrichtenblocks (Kopf `0x20` Byte, dann Daten); die Behandler bekommen ihn als Parameter (`0x41ee648`). Als Fensternachrichten-Parameter wird nie ein Zeiger, sondern immer nur Nummer bzw. Verweis übergeben.

Sperr-Reihenfolge (belegt, soweit nicht anders vermerkt):

1. Es gibt genau eine Sperre für die Datenbank: `BeoIpc.<NAME>.Mutex` (`0x41eb2f0` sperren mit unbegrenzter Wartezeit, `0x41eb308` freigeben). Jede Routine, die Blöcke liest oder schreibt, prüft per Assertion, dass er gehalten wird, und frischt direkt danach den Body auf (`0x41e9d30`).
2. Die Mutexe `BeoIpc.<NAME>.Mutex.<Prozessnummer>` sind keine Eintrags-Sperren, sondern Lebenszeichen: Jedes Programm nimmt beim Öffnen seinen eigenen – **nach** dem Haupt-Mutex (`0x41ea678`) – und hält ihn bis zum Ende.
3. Einen fremden Prozess-Mutex fasst nur die Lebendprüfung an (`0x41eb5c8`), ebenfalls **unter** dem Haupt-Mutex (Assertion Zeile `0x537`): öffnen, Ergebnis merken, sofort wieder schließen. Reihenfolge also immer Haupt-Mutex → Prozess-Mutex, nie umgekehrt. Die genaue Bedeutung des Rückgabewerts von `TBeoMutex.Open` steht in `BeoMediaCommunication.bpl` und ist dort nicht gelesen (Vermutung wie oben: „ließ sich belegen" = Besitzer beendet).
4. Während ein Behandler läuft oder ein synchroner Aufruf unterwegs ist, wird der Haupt-Mutex nicht gehalten (`0x41ee514` löst ihn vor dem Zustellen, `0x41ed964` vor `BeoSendMessage`; `0x41ed964` verweigert den Aufruf sogar, wenn der Aufrufer ihn hält).

Einschätzung: Mindestaufwand für einen eigenen Prozess als Teilnehmer `MlRadio`, der `Activate` empfängt

1. Haupt-Mutex sperren, `Head` öffnen (Kennung `0xCF`, Name prüfen) und `Body.<Generation>` zuordnen; fehlt die Datenbank, sie mit Generation 1 und Größe `0x4000` anlegen. Dazu die Heap-Regeln exakt einhalten (Vorspann, Freiliste, Rundung auf 16).
2. Prozessnummer aus dem Zähler ziehen, `Mutex.<Nummer>` anlegen und bis zum Ende halten, ein eigenes Fenster anlegen, Prozess-Eintrag vorn in die Prozessliste hängen.
3. Namen nachschlagen oder anlegen: `MlRadio`, die Typen `Source`, `MlSource`, `MlRadio`, den Befehl `Activate`, die acht Standardnamen.
4. Typenliste und Teilnehmer-Eintrag anlegen, vorn in die Teilnehmerliste hängen, `OnAttach` an alle versenden, Ereignis `BeoIpc.<NAME>.Client.<Teilnehmernummer>` signalisieren, Haupt-Mutex freigeben.
5. Im Fenster `WM_BEOIPC_NOTIFY` bedienen (Ergebnis = wParam, Warteschlange unter Haupt-Mutex leeren, Blöcke aushängen und freigeben, Weckmerker und Zähler zurücksetzen) und `WM_BEOIPC_CALL` (Ergebnis = lParam, Block kopieren; bei +`0x04` ≠ 0 Antwortblock schreiben und `ReplyMessage`). `Activate` ist dann eine Nachricht, deren Feld +`0x0C` die Namensnummer von `Activate` trägt.
6. Vor jedem Zugriff Generation prüfen und bei Bedarf neu zuordnen; beim Beenden Teilnehmer (`OnDetach`) und Prozess-Eintrag entfernen, Mutex freigeben.

Einschränkung: Im Versuch vom 2026-11-29 schickte BeoPlayer an `MlRadio` die Befehle `Create` und `Open` (und `BeforeOpen` an `System`), kein `Activate`. Ob und wann BeoPlayer `Activate` an eine Quelle sendet, ist nicht belegt; außerdem zeigt er RADIO nur, wenn ein Teilnehmer `System` mit passender `Option` existiert.

Noch nicht gelesen: Aufbau der Befehlsdaten, Innenleben von `BeoSendMessage` und `TBeoMutex.Open` (beide in `BeoMediaCommunication.bpl`), und wie BeoPlayer das Menü aus den Teilnehmern bildet.

Folgerung: BeoIpc ist eine gemeinsame, von allen Programmen beschriebene Datenbank (Namen, Teilnehmer, Eigenschaften) plus Fensternachrichten, die auf Nummern daraus verweisen. Ein Adapter müsste in diese Datenbank schreiben; dafür müssen Speicherverwaltung und Sperren (die Mutexe) exakt stimmen, sonst beschädigt er den Zustand der laufenden Programme.

Einstellungen der Original-Installation auf dem Rechner des Besitzers (2026-11-29, nur gelesen, `HKCU\Software\Bang & Olufsen\…`):

| Schlüssel | Wert |
|---|---|
| `BeoLink PC\SystemConfiguration` | `3` |
| `BeoLink PC\LastLegalAdr` | `41` (= `0x29`) |
| `BeoLink PC\UseUSB` | `1` |
| `BeoLink PC\UseGrayBox` | `1` |
| `BeoLink PC\OptionsProgramming` | `0` |
| `BeoLink PC\ForceType2connections` | `0` |
| `BeoLink PC\TimeoutInitialiseUSB` | `12000` |
| `BeoLink PC\TimeoutBLactiveTxBufFreeUSB` | `6000` |
| `BeoLink PC\TimeoutTGinterByteUSB` | `600` |
| `BeoPlayer\Behaviour\BeoProductName` | `BeoMaster 5` |
| `BeoLinkMedia\VideoMasterOption` | `2` |

- Die Werte liegen unter `HKCU`, nicht unter `HKLM`.
- `SystemConfiguration` ist hier `3`. Der Nachbau sendet bisher die Telegramme für Konfiguration 1 (Options-Variante 1, Master-Abfrage mit Byte `03`). Zu Konfiguration 3 gehören laut Original die Options-Variante 3 (`00 82 80 83`) und in der Master-Abfrage das Byte `0A`.
- `BeoProductName` ist `BeoMaster 5`, nicht BeoPort. Das dürfte erklären, warum `BeoPlayer.exe` keine Master-Link-Quellen (Radio usw.) im Menü zeigt (Vermutung, nicht geprüft).

Startkette im Original (aus Texten in `BLPC2det.exe`, nicht dekompiliert): `BLPC2det.exe` („Bang & Olufsen device detector", unsichtbares Fenster `BLActiveUSBDetectorWinClassNew`, Mutex `mutex-BLActive-USBdetectorRunningNew`) erkennt die Box am USB und startet daraufhin `BeoIPCml.exe -a`. Erst der laufende Dienst stellt die Master-Link-Quellen bereit (Meldung `OnMLServerIsRunning`). Auf dem Rechner des Besitzers ist die Box an den Windows-Treiber „WinUsb-Gerät" gebunden; die Geräteschnittstelle des alten Treibers (`0d3cb1c9-…`) gibt es dort nicht, der Detektor kann die Box also nicht finden. Folge: `BeoIpcML.exe` läuft nicht, und `BeoPlayer.exe` zeigt keine Master-Link-Quellen wie Radio (Beobachtung des Besitzers; in der Produktauswahl beim Start wird kein BeoPort angeboten).

Im analysierten Ordner fehlt `INDY50.BPL`, die `BeoIpcML.exe` und `BeoPlayer.exe` importieren; sie wurde auch in den Systemordnern nicht gefunden.

Die Original-Programme müssen dafür keine .NET-Assemblies laden: Ein .NET-Prozess könnte unter Windows dieselben Fensternachrichten und denselben gemeinsamen Speicher bedienen. Offen: Aufbau von `PBeoIpcMessage`, genaue Speichernamen, Anmeldung über die Registry, Liste der Befehle und ihrer Parameter.

## 4c. Units von BeoIpcML.exe und Stand des Nachbaus (2026-12-02)

Klassen je Unit aus der Typinformation (TypeInfo → UnitName), belegt. Stand: **voll** = alle Methoden nachgebaut, **teil** = nur einzelne Methoden, **fehlt**. Ziel ab 2026-12-02: Unit für Unit vollständig nachbauen statt einzelner Fehler.

| Unit | Klassen (VMT) | Nachbau | Stand |
|---|---|---|---|
| BeoIPC | TBeoIpc 0x41e94c4, TBeoIpcCommands, TBeoIpcCommandItem, TBeoIpcClient 0x41e9994 (+ Heap-Klassen) | BeoIPC.cs, BeoMemory.cs, BeoMediaCommunication.cs | voll |
| CustomNode | TCustomNode 0x41eea4c | CustomNode.cs | voll |
| IpcSource | TIpcSource 0x41efd3c | IpcSource.cs | voll |
| IpcSystem | TIpcSystem 0x41f1dcc | IpcSystem.cs | voll |
| MlipcSystem | TSystem 0x42041d8 | MlipcSystem.cs | voll außer Flashen (TBLactiveFlash bewusst ausgelassen) |
| MlSource | TMlSource 0x4201548 | MlSource.cs | voll |
| MlRadio, MlCd, MlAtape, MlAaux | je eine Klasse | MlRadio.cs … | voll |
| MlTv, MlSat, MlDvd, MlVTape, MlVTape2, MlVAux, MlDoorcam | je eine Klasse | MlTv.cs … | voll |
| PcPc, PcTv | TPcPc 0x41fcc98, TPcTv 0x41fbc5c | PcPc.cs, PcTv.cs | voll |
| IpcSourceProxy, MlSourceProxy | TIpcSourceProxy 0x41f3378, TMlSourceProxy 0x41f3fc0 | IpcSourceProxy.cs, MlSourceProxy.cs, BeoTaggedArray.cs | voll |
| PcNetMusic/PcNetRadio/PcCd/PcNavigator/PcPhoto/PcWeb/PcVideoProxy | je eine Klasse | Pc*Proxy.cs | voll (ProductName fest 1, siehe Bericht) |
| IpcSourceControlProxy, CommandHookProxy | TIpcSourceControlProxy 0x41f1934, TIpcCommandHookProxy 0x41f7988 | IpcSourceControlProxy.cs, CommandHookProxy.cs | voll |
| MLsrvAdm | TMLserverAdmin 0x420f288 | MLsrv/MLsrvAdm.cs (+ TMLserverSettings) | voll |
| MLsystem | alle 12 Klassen | MLsystem.cs | voll (FatalError-Dialog nur als Debug-Ausgabe) |
| MLsrvBas, MLsrvSSK | Basisklassen, TMLserverStateStack 0x420ea30 | MLsrvBas.cs, MLsrvSSK.cs, ExtCtrls.cs | voll |
| MLgenDev, MLsysDev, MLctrSrc | TMLgenericDevice, TMLlistenInDevice, 13 Geräte, TMLcentralSources | MLgenDev.cs, MLsysDev.cs, MLctrSrc.cs | voll |
| BOaudio, PLmsgCtr | TBOaudio 0x41e68c4, TPLmsgCtr 0x420e054 | BOaudio.cs, PLmsgCtr.cs | voll |
| PCgenDev, PCsysDev, PCsrc | TPCgenericDevice, 10 Geräte, TPCsources, TPCMLmaster, TPCSLhandler | PCgenDev.cs, PCsysDev.cs, PCsrc.cs | voll |
| Postamt (HWpstOfc u. a.) | THWpostOffice, TUSBMLproxy, TMLServerWDM, TBLActiveTG | HWpstOfc.cs | voll außer TBLactiveFlash (Flashen bewusst ausgelassen), TRS232MLproxy (VXD), TOnMixerSystem |
| MasterLink | TMasterLinkForm 0x4213e50 | Program.cs (Programmstart) | Debug-Fenster selbst nicht nachgebaut |

Stand 2026-12-02 nach dem Komplett-Umbau: Spezifikationen und Berichte im Notizordner der Sitzung (`spec-*.md`). Alles übersetzt ohne Warnungen; Tests MLsrv 103/103, BeoIpcML 105/105. **An der Anlage noch nicht geprüft.**

## 5. Nebenbefunde

- `BeoIpcML.exe` enthält einen zweiten Transportweg über RS-232 mit eigenem Start-/Stoppzeichen; er unterstützt nicht alle Objekte und Services.
- Weitere Nutzer der Interface-GUID: `BeoMediaCommunication.bpl`, `BeoIpcConfig.exe`, `BLPC2det.exe`.
- `BLA_USB2.hex`: Firmware im Intel-HEX-Format, Kopfzeile `V0130`, 987 Zeilen. Nicht analysiert.

## 6. Master-Link-Telegramm (Nutzdaten von Objekt `ML`)

Quelle: Debug-Formatierer `FUN_041c9f44` mit Hilfsfunktionen `FUN_041c9748` (Knotennamen) und `FUN_041c9938` (Quellennamen).

| Offset | Inhalt |
|---|---|
| 0 | Knotenadresse (im Log zuerst ausgegeben) |
| 1 | Knotenadresse (im Log als zweite ausgegeben) |
| 2 | muss `0x01` sein, sonst wird das Telegramm nur als Hex ausgegeben |
| 3 | Telegrammtyp |
| 4 | Quelle (bei Typ `0x0A`, `0x0B`, `0x14`, `0x2C`, `0x5E`) |
| 5 | Quelle (zweite) |
| 6–7 | Payload-Typ, 16 Bit, Byte 6 ist das höherwertige |
| 8 | PCnt: Payload-Länge; ausgegeben werden PCnt + 1 Bytes ab Offset 9 |
| 9 … | Payload (bei `SOURCE_STATUS` ist Offset 9 der Untertyp) |

Welches der Bytes 0/1 Absender und welches Empfänger ist, zeigt der Formatierer nicht.

### Knotenadressen

| Code | Name |
|---|---|
| `0x01`–`0x7F` | `NODE_ADR_<n>` |
| `0x80` | ALL |
| `0x81` | AUDIO |
| `0x83` | ALL_SOURCE_USERS |
| `0xC0` | VM |
| `0xC1` | AM |
| `0xFD` | PRODUCTION_TEST |
| `0xFE` | IOS_TEST |
| `0xFF` | ML_TOOL |

### Telegrammtypen (Offset 3)

| Code | Behandlung |
|---|---|
| `0x0A` | Kommando-Gruppe A (Payload-Typen unten) |
| `0x0B` | Kommando-Gruppe B |
| `0x14` | Status |
| `0x2C` | mit zwei Quellen, Name im Binary vermutlich `INF_STA` |
| `0x5E` | mit zwei Quellen, Name im Binary vermutlich `CONF3` |
| `0x28` | REQ_MENU |
| `0x2A` | INF_MENU |
| `0x2E` | RES_DR |
| `0x2F` | RES_DS |
| `0x40` | TEST |

Die Namen für `0x0A`/`0x0B`/`0x14` gehen im Dekompilat verloren; im Binary stehen an der Stelle `CMD_1` und `CMD_`. Die Zuordnung von `INF_STA` und `CONF3` ist aus der String-Reihenfolge geschlossen, nicht belegt.

### Payload-Typen (Offset 6–7)

| Typ `0x0A` | | Typ `0x0B` | | Typ `0x14` | |
|---|---|---|---|---|---|
| `0x04` | LINK_INFO_COMMAND_0 | `0x04` | LINK_INFO_COMMAND_0 | `0x04` | LINK_INFO_STATUS |
| `0x0D` | SOURCE_CONTROL_1 | `0x44` | LINK_CONNECT_COMMAND_0 | `0x20` | IR_SIMUL_LOW |
| `0x10` | STANDBY_0 | `0x45` | LINK_CONNECT_COMMAND_1 | `0x40` | PROGRAMMING_STATUS |
| `0x11` | STANDBY_1 | `0x46` | LINK_CONNECT_COMMAND_2 | `0x44` | LINK_CONNECT_STATUS |
| `0x12` | STANDBY_2 | `0x5C` | LOCK_MANAGER_COMMAND_0 | `0x48` | SL_CONFIG_STATUS |
| `0x20` | IR_SIMUL_LOW_0 | `0x6C` | SOURCE_CONNECT_COMMAND_0 | `0x50` | UNKNOWN_TELEGRAM |
| `0x2C` | STATUS_REQUEST_0 | | | `0x5C` | LOCK_MANAGER_STATUS |
| `0x2E` | STATUS_REQUEST_2 | | | `0x6C` | SOURCE_CONNECT_STATUS |
| `0x5C` | LOCK_MANAGER_COMMAND_0 | | | `0x82` | PRI_SYSTEM_STATUS |
| | | | | `0x87` | SOURCE_STATUS |

Untertyp bei `SOURCE_STATUS` (Offset 9): `1` STATIC, `2` DYNAMIC, `3` ASCII, `4` SOURCE_SYSTEM_STATUS.

### Quellen (Offset 4/5)

| Code | Name | Code | Name | Code | Name |
|---|---|---|---|---|---|
| `0x00` | MA | `0x28` | V_CD | `0x6E` | A_TUNER |
| `0x01` | NON_CONF_SUB | `0x29` | V_CD1 | `0x6F` | A_TUNER1 |
| `0x0A` | V_TUNER | `0x2A` | V_CD2 | `0x78` | A_TAPE |
| `0x0B` | V_TUNER1 | `0x32` | V_AUX | `0x79` | A_TAPE1 |
| `0x14` | V_TAPE | `0x33` | V_AUX1 | `0x7A` | N_MUSIC |
| `0x15` | V_TAPE1 | `0x3C` | V_CAMERA | `0x8C` | A_CD |
| `0x16` | V_TAPE2 | `0x3D` | V_CAMCORDER | `0x8D` | A_CD1 |
| `0x1E` | V_SAT | `0x3E` | V_DOORCAMERA | `0x96` | A_AUX |
| `0x1F` | V_SAT1 | `0x46` | V_PC | `0x97` | A_AUX1 |
| | | `0x47` | V_PC1 | `0xA0` | A_PHONO |
| | | | | `0xA1` | N_RADIO |
| | | | | `0xFF` | SUB_ALL |

### Senden eines Master-Link-Telegramms (aus dem Original)

Quelle: Sendestellen `0x41d2487` (Rohbytes) und `FUN_041d2648` (Dekompilat). Das Original baut das Telegramm komplett selbst und übergibt es als `WR`/`ML`:

| Offset | Inhalt |
|---|---|
| 0 | Ziel |
| 1 | Absender |
| 2 | `0x01` |
| 3 | Telegrammtyp |
| 4, 5 | Quellen |
| 6 | `0x00` |
| 7 | Payload-Typ |
| 8 | PCnt |
| 9 … | PCnt + 1 Bytes (erstes davon sieht wie eine Versionsnummer aus) |
| danach | Prüfsumme: Summe aller vorherigen Bytes modulo 256 |
| letztes | `0x00` |

Beim Empfang liefert die Box Prüfsumme und Schluss-`00` nicht mit; beim Senden muss der PC beide anhängen.

Master-Abfrage aus `FUN_041d2648` (Typ `0x0B`, Payload-Typ `0x04`, PCnt 3, dann `04 tt nn 00`):

- Absender je nach `SystemConfiguration`: 1, 3, 7 → eigene Knotenadresse; 2 → `0xC0`; 4, 5, 6, 8 → `0xC1`. Bei 2 und 4–8 tritt der PC also selbst als Video- bzw. Audio-Master auf.
- `tt` je nach `SystemConfiguration`: 1 → `03`, 2 → `02`, 3/7/8 → `0A`, 4/5/6 → `01`.
- `nn` ist `01`, bei `SystemConfiguration` 5 `02`.

Das alle 6 s von Knoten `0x0C` empfangene Telegramm `C1 0C 01 0B 00 00 00 04 03 04 09 01 00` hat genau diesen Aufbau (`tt` = `09`): Knoten `0x0C` sucht einen Audio-Master.

Feste Abfrage an den Video-Master (`0x41d2487`, Log-Text „PRODUCT_INFO_COMMAND"): `C0 <eigene Adresse> 01 0B 00 00 00 04 01 17 01 <Prüfsumme> 00`.

Quellenwahl aus `FUN_041d8144(self, modus)` (Typ `0x0B`, Payload-Typ `0x45`, PCnt 7):

| Offset | Inhalt |
|---|---|
| 0 | Ziel: `0xC1` (AM) oder `0xC0` (VM), je nach Objektfeld +0x59 |
| 1 | Absender wie bei der Master-Abfrage (`SystemConfiguration` 3/7 → eigene Adresse, 2 → `0xC0`, 4/5/6/8 → `0xC1`) |
| 2–8 | `01 0B 00 00 00 45 07` |
| 9 | `01` |
| 10 | `02`, bei Modus 1 `01` |
| 11 | Quelle |
| 12 | `00` |
| 13 | `02` |
| 14 | `01`, bei Modus 1 `00` |
| 15 | `00`, bei Modus 1 `01` |
| 16 | `00` |
| 17, 18 | Prüfsumme, `00` |

BeoControl sendet dieselben Bytes wie Modus ≠ 1 (dort zusätzlich eine Track-Nummer an Offset 12, die das Original immer auf `00` lässt). Was Modus 1 bedeutet, ist offen.

Ablauf der Quellenwahl im Original (`FUN_041d7454`, Debug-Text „TMLgenericDevice.prStateMachineSourceSelect"):

| Zustand | Schritt |
|---|---|
| 0 | Schlüssel anfordern („Function Key", Unterzustand „KeyTransfer") |
| 1 | Schlüssel gewährt → Master-Abfrage (an AM oder VM) |
| 2 | Master vorhanden → Quellenwahl-Telegramm (`FUN_041d8144`); sonst Meldung „Master does not exist" |
| 5 | auf die Antworten warten, danach Schlüssel wieder freigeben |

Der Schlüssel läuft über das USB-Objekt `Key` der Box, nicht über ein eigenes ML-Telegramm:

| Zweck | USB-Telegramm | Quelle im Original |
|---|---|---|
| Schlüssel anfordern | `60 01 24 61` (`RD`/`Key`, keine Daten) | `0x41d3089` |
| Schlüssel freigeben | `60 02 E4 01 61` (`WR`/`Key`, Daten `01`) | `0x41d32bc` |

Das Original wartet auf die Gewährung und kennt dafür eine Zeitüberschreitung („Timeout on Function Key Request"). BeoControl nennt dieselben Bytes LOCK (`24`) und UNLOCK (`E4`).

Standby im Original (`FUN_041d7708`, Debug-Text „TMLgenericDevice.prStateMachineHardStandby", Telegramm aus `FUN_041d84a0`):

Reihenfolge: Master-Abfrage → Schlüssel anfordern → Standby-Telegramm → Schlüssel freigeben. (Bei der Quellenwahl kommt der Schlüssel vor der Master-Abfrage.)

`<Ziel> <Absender> 01 0A 00 00 00 11 02 02 <a> <b>` + Prüfsumme + `00`

- Ziel `0xC1` oder `0xC0` wie bei der Quellenwahl, Absender nach `SystemConfiguration`.
- Typ `0x0A`, Payload-Typ `0x11`, PCnt 2, dann `02 a b`.
- `a` und `b` sind je `01` oder `00`: zwei Zustandspaare des Geräts (Objektfelder +0x61/+0xD2 und +0x62/+0xD3). Vermutlich „diese Verbindung freigeben" für zwei getrennte Verbindungen; welche welche ist, ist nicht belegt.
- BeoControl sendet `a b` = `01 00` und nennt den Payload-Typ „Release".

**Korrektur nach Test an der Anlage (2026-11-29):** Dieses Telegramm mit `a b` = `01 00` schaltet auch den Audio-Master aus. Es ist das „HardStandby" des Originals und damit nicht das Richtige, um nur die PC2 auszuschalten. Das Original kennt fünf Arten (Namen aus den Typinformationen bei `0x41c546c`): `SourceUnselect`, `RealHardStandby`, `HardStandby`, `SoftStandby`, `AllStandby`. Die Auslöser-Funktion `0x41d7138` übernimmt für Standby drei Parameter in die Objektfelder +0xD1, +0xD2, +0xD3; +0xD2 und +0xD3 steuern `a` und `b`. Welche Werte zu `SoftStandby` und `SourceUnselect` gehören, ist noch nicht hergeleitet (die Funktion wird nur indirekt über Methodentabellen aufgerufen).

Die rund 25 s beim Start aus dem Standby sind laut Beobachtung des Besitzers die Einschaltzeit des Audio-Masters; läuft er schon, startet Radio sofort. Meine Tests haben ihn mit dem HardStandby jedes Mal ausgeschaltet.

Weiteres Standby-Telegramm derselben Klasse (`FUN_041d8324(self, ziel, flag, arg)`, aus Rohbytes gelesen): Typ `0x0A`, Payload-Typ `0x10`, PCnt 3, dann `03 a b c`.

| Fall | `a b c` |
|---|---|
| `arg` ≠ 0 | Objektfelder +0x4C, +0x4D, +0x4E (bei Quelle `0x7A`/`0xA1`: +0x4C, +0x4D, `01`) |
| `flag` ≠ 0, Ziel AM | `01 00 02` |
| `flag` ≠ 0, Ziel VM | `00 01 03` |
| sonst | `a` = 1, wenn Zustand +0x61 aktiv; `b` = 1, wenn Zustand +0x62 aktiv; `c` = `01` |

Der Aufrufer bei `0x41d79eb` nutzt den letzten Fall (Ziel `0xC1`/`0xC0`, `flag` 0, `arg` 0) und sendet ohne Schlüssel und ohne Master-Abfrage. Ob das der „SoftStandby" ist, ist nicht belegt. Kandidat für „nur PC2 aus" bei laufender Audio-Quelle: `C1 <eigene Adresse> 01 0A 00 00 00 10 03 03 01 00 01`.

Zweite Variante an anderer Stelle (`0x41d4bf7`, nahe dem Text „Standby failed (Master doesn't exist)"): `… 01 0A 00 00 00 11 00 01`, also PCnt 0. Zusammenhang nicht untersucht.

### Erster Sendeversuch an der Anlage (2026-11-29)

| Zeit | Richtung | Bytes | Bedeutung |
|---|---|---|---|
| 4108 ms | TX | `60 10 E0 C1 2A 01 0B 00 00 00 04 03 04 03 01 00 06 00 61` | Master-Abfrage: Knoten `0x2A` an AM |
| 4151 ms | RX | `60 04 01 01 01 2A 61` | `INF`/`MLstatus` `01 01 2A`, 43 ms nach dem Senden (vermutlich Sendebestätigung) |
| 4199 ms | RX | `60 0D 00 2A C1 01 14 00 00 00 04 02 04 01 01 61` | AM (`0xC1`) an Knoten `0x2A`: Typ `0x14` (Status), Payload-Typ `0x04`, PCnt 2, Bytes `04 01 01` |

- Senden über die Box funktioniert, Prüfsumme und Aufbau stimmen.
- Am Bus gibt es einen Audio-Master, er antwortet innerhalb von 91 ms.
- Antworten an Knoten `0x0C` sind an `0x0C` adressiert und deshalb im Log nicht sichtbar; dass `0x0C` keine Antwort bekommt, war ein Fehlschluss.

### Quellenwahl Radio an der Anlage (2026-11-29)

Filter Variante 5, eigener Knoten `0x2A`. Zeiten in ms ab Programmstart.

| Zeit | Von → An | Telegramm (ohne Prüfsumme) | Bedeutung |
|---|---|---|---|
| 7171 | `2A` → AM | `C1 2A 01 0B 00 00 00 45 07 01 02 6F 00 02 01 00 00` | TX: Quellenwahl Radio (`0x6F`) |
| 7213 | Box | MLstatus `01 01 2A` | Sendebestätigung |
| 7269 | AM → VM | `C0 C1 01 0B 00 00 00 04 03 04 01 01 00` | Master-Abfrage an den Video-Master |
| 7293 | VM → AM | `C1 C0 01 14 00 00 00 04 03 04 02 01 01` | Antwort des Video-Masters |
| 7309 | AM → VM | `C0 C1 01 0B 00 00 00 08 00 01` | Anfrage Payload-Typ `0x08` |
| 7333 | VM → AM | `C1 C0 01 14 00 00 00 08 05 06 02 01 00 00 00` | Antwort Payload-Typ `0x08` |
| 7365 | AM → VM | `C0 C1 01 0B 00 00 00 44 08 03 02 00 00 02 01 00 02 00` | LINK_CONNECT_COMMAND_0 |
| 32973 | AM → `2A` | `2A C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00` | LINK_CONNECT_STATUS mit Quelle `0x6F` |
| 33245 | AM → `2A` | `2A C1 01 14 00 00 00 82 09 01 04 6F FF 02 01 00 01 FF FF` | PRI_SYSTEM_STATUS, Quelle `0x6F` |
| 34053 | AM → `2A` | `2A C1 01 14 00 00 00 82 09 01 04 6F 01 02 00 00 01 FF FF` | PRI_SYSTEM_STATUS, Quelle `0x6F`, Byte danach `01` (vermutlich Programmnummer) |

- Der Audio-Master nimmt die Quellenwahl an und meldet etwa 26 s später die Verbindung und den Status der Quelle.
- Am Bus hängen ein Audio-Master (`0xC1`) und ein Video-Master (`0xC0`), dazu Knoten `0x0C`.
- Der Filter lässt Telegramme durch, bei denen `0xC1` Ziel oder Absender ist (AM → VM kam an, obwohl `0xC0` nicht in der Liste steht).
- Nicht gesendet: Lautsprecher-/Mixer-Befehle der Box und ein Standby; die Quelle läuft nach dem Test weiter.

### Quellenwechsel auf CD mit Schlüssel (2026-11-29)

Ausgangslage: Radio lief bereits. Zeiten in ms ab Programmstart.

| Zeit | Richtung | Telegramm | Bedeutung |
|---|---|---|---|
| 3076 | TX | `60 01 24 61` | Schlüssel anfordern |
| 3132 | RX | `60 02 44 01 61` | `RDS`/`Key`, Daten `01`: gewährt nach 47 ms |
| 3136 | TX | Master-Abfrage | wie zuvor |
| 3228 | RX | AM → `2A`, Status `0x04` | Antwort nach 71 ms |
| 3228 | TX | `C1 2A 01 0B 00 00 00 45 07 01 02 8D 00 02 01 00 00` | Quellenwahl CD (`0x8D`) |
| 3340 | RX | `2A C1 01 14 00 00 00 44 08 07 02 6F 00 02 01 00 02 00` | LINK_CONNECT_STATUS, erstes Byte `07`, noch Quelle `0x6F` |
| 3340 | TX | `60 02 E4 01 61` | Schlüssel freigeben |
| 5412 | RX | `2A C1 01 14 00 00 00 44 07 05 02 8D 00 02 01 00 00` | LINK_CONNECT_STATUS, erstes Byte `05`, Quelle `0x8D` |
| 5652–6700 | RX | `2A C1 01 14 00 00 00 82 09 01 04 8D …` (3×) | PRI_SYSTEM_STATUS, Quelle `0x8D` |

- Von der Quellenwahl bis zur Bestätigung mit der neuen Quelle vergingen 2,2 s (ohne Schlüssel, aus dem Standby: rund 26 s).
- Der Vergleich ist nicht sauber: Diesmal lief schon eine Quelle, und der Audio-Master hat den Video-Master nicht befragt. Ob der Schlüssel oder die Ausgangslage den Unterschied macht, ist offen.
- Im LINK_CONNECT_STATUS scheint das erste Byte den Zustand zu tragen (`07` zuerst mit alter Quelle, dann `05` mit neuer); Bedeutung nicht im Original nachgesehen.

### Standby und Radio aus dem Standby, beides mit Schlüssel (2026-11-29)

| Zeit | Richtung | Telegramm | Bedeutung |
|---|---|---|---|
| 3051–3135 | TX/RX | Master-Abfrage → Antwort | 63 ms |
| 3135–3159 | TX/RX | Schlüssel → gewährt | 15 ms |
| 3159 | TX | `C1 2A 01 0A 00 00 00 11 02 02 01 00` | Standby; keine Rückmeldung außer MLstatus |
| 3168 | TX | `60 02 E4 01 61` | Schlüssel frei |
| 13185–13303 | TX/RX | Schlüssel, Master-Abfrage | 19 ms, 71 ms |
| 13303 | TX | Quellenwahl Radio (`0x6F`) | |
| 13407–13551 | RX | AM ↔ VM: Master-Abfrage, `0x08`, dann AM → VM `C0 C1 01 0B 00 00 00 44 08 03 02 00 00 02 01 00 02 00` | wie beim ersten Versuch |
| 39175 | RX | AM → `2A`: LINK_CONNECT_STATUS `05`, Quelle `0x6F` | 25,9 s nach der Quellenwahl |
| 39447, 40255 | RX | PRI_SYSTEM_STATUS, Quelle `0x6F` | |

- Der Schlüssel ist nicht die Ursache der Pause: Aus dem Standby dauert es auch mit Schlüssel 25,9 s.
- Die Pause liegt zwischen dem LINK_CONNECT_COMMAND des Audio-Masters an den Video-Master (13551 ms) und der Bestätigung an den PC (39175 ms). In dieser Zeit ist im Log keine Antwort des Video-Masters zu sehen, obwohl er die zwei Anfragen davor in je rund 25 ms beantwortet hat.
- Beim Wechsel Radio → CD (Quelle lief schon) gab es diese Rückfrage an den Video-Master nicht, und es dauerte 2,2 s.

### Radio aus dem Standby mit Lautsprechern der Box (2026-11-29)

| Zeit | Richtung | Telegramm | Bedeutung |
|---|---|---|---|
| 13453 | TX | Quellenwahl Radio | |
| 13470–13502 | TX | `E3 14 00 00 00`, `E7 00`, `E5 04 00 00 00`, `EA FF`, `EA 81` | Lautstärke 20, nicht stumm, Ton vom Master Link, Lautsprecher ein, Mute aus |
| 14045 | RX | `60 05 03 14 00 00 00 61` | `INF`/`Sound`: Box meldet die Klangwerte zurück |
| 13557–13717 | RX | AM ↔ VM wie zuvor | |
| 39301 | RX | LINK_CONNECT_STATUS `05`, Quelle `0x6F` | 25,8 s nach der Quellenwahl |
| 47342–47366 | TX | `EA 80`, `EA 00`, `E7 01`, `E5 00 00 00 01` | Lautsprecher aus |
| 47485 | TX | Standby | |

Die Box nimmt alle Ton-Befehle ohne Fehler an. Ab wann Ton zu hören war, muss am Gerät beobachtet werden.

### Radio bei laufendem Master und Kandidat-Standby (2026-11-29)

| Zeit | Richtung | Telegramm | Bedeutung |
|---|---|---|---|
| 3269 | TX | Quellenwahl Radio | Master lief bereits |
| 5421 | RX | LINK_CONNECT_STATUS `05`, Quelle `0x6F` | 2,1 s nach der Quellenwahl |
| 20461 | TX | `C1 2A 01 0A 00 00 00 10 03 03 01 00 01` | Kandidat-Standby (Payload-Typ `0x10`), ohne Schlüssel |
| 20524 | RX | MLstatus `01 01 2A` | Sendebestätigung; in den folgenden 8 s kein ML-Telegramm |

Bei laufendem Master steht die Verbindung nach rund 2 s; das bestätigt, dass die 25 s die Einschaltzeit des Masters sind.

Beobachtung des Besitzers: Der Master blieb nach dem Kandidat-Standby an. Damit ist Payload-Typ `0x10` mit `03 01 00 01` das Telegramm für „nur PC2 aus", Payload-Typ `0x11` mit `02 01 00` schaltet den Master mit aus. Nicht geprüft ist, ob der Master die PC2 danach wirklich als abgemeldet führt (er hat kein Telegramm dazu gesendet).

### Quellenwechsel am Master, während die PC2 verbunden ist (2026-11-29)

PC2 hörte Radio (`0x6F`), dann wurde am Master selbst auf CD gewechselt:

| Zeit | Telegramm (AM → `2A`) | Bedeutung |
|---|---|---|
| 13019 | `… 14 00 00 00 82 09 01 04 8D FF 02 00 00 01 FF FF` | PRI_SYSTEM_STATUS: neue Quelle `0x8D`, Programm noch unbekannt (`FF`) |
| 13091 | `… 14 00 00 00 44 08 07 02 6F 00 02 01 00 02 00` | LINK_CONNECT_STATUS, Zustand `07`, alte Quelle `0x6F` |
| 14123 | `… 14 00 00 00 82 09 01 04 8D 01 02 00 00 01 FF FF` | PRI_SYSTEM_STATUS: Quelle `0x8D`, Programm `01` |

Der Master meldet Wechsel also von sich aus an einen verbundenen Knoten. In PRI_SYSTEM_STATUS stehen nach `82 09 01 04` die Quelle und danach die Programm- bzw. Titelnummer (`FF` = keine). `BeoPortSession` wertet das aus (`CurrentSource`, `CurrentProgram`, Ereignis `SourceChanged`).

### Auswertung der Status-Telegramme im Original

Verteiler `FUN_041d7a84` (Klasse TMLgenericDevice): Bei Typ `0x14` geht Payload-Typ `0x44` an `FUN_041d8588`, `0x82` an `FUN_041d88e0`, `0x87` (nur mit Byte 9 = `04`) an `FUN_041d8a34`. Offsets unten zählen im ML-Telegramm ab dem Ziel-Byte. Die Zuordnung der Bytes ist aus dem Dekompilat abgeleitet, in dem Ghidra die Stapelvariablen nicht sauber auflöst.

LINK_CONNECT_STATUS (`0x44`): Byte 9 ist der Zustand, Byte 11 die Quelle; ausgewertet wird nur, wenn die Quelle die selbst gewählte ist.

| Byte 9 | Wirkung im Original |
|---|---|
| `05` | verbunden. Byte 10 = `02` setzt den Zustand +0x61, Byte 10 = `01` den Zustand +0x62; danach gilt das Gerät als verbunden (+0x66) und die Quellenwahl ist abgeschlossen. |
| `07` | die eigene Quelle wurde beendet: Sind danach nicht beide Zustände +0x61 und +0x62 gesetzt, schaltet sich das Gerät aus. |
| `09` | Ablehnung bzw. Sonderfall mit Untercode in Byte 10–11 (`0x10`, `0x17`, `0x20`; `0x30`, `0x40`, `0x50`, `0x60` mit einem weiteren Wert). |

Da bei Audio-Quellen Byte 10 = `02` beobachtet wurde, ist +0x61 die Audio- und +0x62 die Video-Verbindung. Damit sind auch die zwei Bytes der Standby-Telegramme zugeordnet: erstes Byte Audio, zweites Video.

PRI_SYSTEM_STATUS (`0x82`): Mindestlänge 11, Byte 11 ist die Quelle; ausgewertet wird nur bei bestehender Verbindung und nur, wenn die Quelle die eigene ist. Byte 12 und Byte 13 werden gemerkt (Byte 12 ist die beobachtete Programm-/Titelnummer), ab Länge 17 zusätzlich ein 16-Bit-Wert (sonst `FFFF`); ist PCnt größer als 11, folgt Text.

**Korrektur (2026-11-29, nach Einwand des Besitzers):** Die zuerst hier notierte Aussage, das Original schalte die PC2 bei einem Quellenwechsel am Master aus und ignoriere die neue Quelle, ist nicht belegt und so vermutlich falsch.

- Ein TMLgenericDevice-Objekt steht für genau eine Quelle (Feld +0x54). „Nur die eigene Quelle auswerten" und „bei Zustand `07` deaktivieren" gilt je Quellen-Objekt, nicht für die PC2 als Ganzes.
- Über den Geräten sitzt eine zentrale Empfangsroutine (`0x41d9e30`, aus Rohbytes gelesen), die jedes Telegramm erst selbst prüft und dann an alle Geräte-Objekte weiterreicht. Sie setzt bei `0x44` mit Zustand `07` (Telegrammlänge ≥ 22) ein Merkflag (+0x4E).
- Ist dieses Flag gesetzt, nimmt ein Quellen-Objekt ein `0x44` mit Zustand `05` für seine Quelle auch dann an, wenn es die Quelle nicht selbst angefordert hat. Das ist ein Mechanismus, um einer vom Master gewechselten Quelle zu folgen.
- Zusätzlich gibt es eine Klasse `TMLlistenInDevice` („ListenIn LinkLog request failed") – nicht untersucht.

Offen: Ob dieser Mechanismus beim beobachteten Audio-Wechsel greift (das beobachtete `07`-Telegramm war nur 18 Byte lang, und ein `05` für die neue Quelle kam nicht) und was das Original dann mit den Lautsprechern macht. Der Nachbau lässt die Lautsprecher an und meldet die neue Quelle über `SourceChanged`; ob das dem Original entspricht, ist nicht belegt.

## 7. MLstatus (nur teilweise)

Der Handler `FUN_041ce864` ließ sich nicht dekompilieren (Ghidra verwirft den Rumpf als toten Code). Aus den Strings des Handlers:

- Das Telegramm enthält die Knotenadresse der Box; ungültige Adressen werden gemeldet („Illegal Node address", „BAD NODE ADR: USING 0x…").
- Fehlercodes: `ADR_CONFIG_IMPOSS`, `LINK_TIED_DOWN`, `LINK_TIED_UP`, `CD_32`.
- Nach einem gültigen MLstatus folgt in der Initialisierung „GET VERSION".

Byte-Aufbau und Zahlenwerte der Fehlercodes sind offen.

## 8. Unsicherheiten und offene Punkte

- Die Sende-Stellen (Rahmenaufbau bei `0x41cf8fa`, Schreibroutine ab `0x41c7554`, Timer-Handler bei `0x41cd9c8`) hat Ghidra nicht als Funktionen erkannt; sie sind aus den Maschinenbytes von Hand gelesen.
- Bedeutung von `xx`/`yy` in Schritt 2 und der Options-Bytes ist unbekannt.
- Byte-Aufbau von `MLstatus` und die Flusskontrolle der ML-Sende-Warteschlange („Telegram timed out (Space = …") nicht analysiert.
- Payload-Inhalte der einzelnen Master-Link-Telegramme (z. B. `SOURCE_STATUS`, `LINK_CONNECT_COMMAND`) nicht analysiert.
- Flash-Vorgang (`Flash`, `FlashExtended`) nicht analysiert.
- Die Annahme, dass der alte Treiber unter Windows 11 x64 nicht läuft, ist nicht geprüft (er ist 32-Bit).
