// C++ port of PCgenDev.cs.
// Original: unit PCgenDev. All methods run in the box thread. Received telegrams (tg) count from the destination byte,
// without checksum. Without sufficient length checks the original also reads past the end (stack contents); the
// rebuild reads 0 there (At). Sending is always PostOffice.Transmit(WR, ML) (THWpostOffice +0x18, dl = 5, cl = 0).
#pragma once

#include "MLsrvBas.h"
#include "MLsrvTyp.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mlsrv {

class TMLsystem;
class TMLserverSettings;

/// <summary>
/// Original: unit PCgenDev, class TPCgenericDevice (method table 0x41da394, parent TMLServerBaseComponent, size 0xB0)
/// – a source of the PC (PC, CD, N.MUSIC, N.RADIO …) as seen by the Master Link: locally selected (audio from the PC
/// input to the box's speakers) and/or distributed into the network (via TPCMLmaster or TPCSLhandler). In the original
/// the events are method pointers (one receiver, sender = device). Names not confirmed in the original, except
/// ActivateLocallySelected ("TPCgenericDevice.ActivateLocallySelected") and SetDistributing ("SetDistributing").
/// </summary>
class MLSRV_CPP_API TPCgenericDevice : public TMLServerBaseComponent
{
protected:
    /// <summary>
    /// VMT +0x5c, 0x41da478 (Create(AOwner, System)). TComponent.Create is not called in the original, the owner stays
    /// unused. <paramref name="registry"/> is rebuild-specific (0x41c7db4 in GetMenuName).
    /// In the original the parameters are set by the constructors of unit PCsysDev after the call.
    /// </summary>
    TPCgenericDevice(TMLsystem* system, TMLserverSettings& registry, uint8_t source, uint8_t linkId, uint8_t linkKey,
        bool irAlways, const std::string& name, bool audio, bool sendTextStatus, bool autoDeblank, bool positionFromConnect);

public:
    /// <summary>Destructor 0x41da4d0 (also of the PCsysDev classes): only the inherited TComponent.Destroy.</summary>
    virtual void Destroy();

    // ---- Fields ----

    /// <summary>ML source number (field +0x34); the admin sets it for N.MUSIC/N.RADIO from the registry, TPCsources for CD.</summary>
    uint8_t Source() const { return FSource; }
    void Source(uint8_t value) { FSource = value; }

    /// <summary>Beo4 address for SimulLow and IR: 0 video, 1 audio, 0xFF none (field +0x35).</summary>
    uint8_t LinkId() const { return FLinkId; }

    /// <summary>Beo4 key code of the source (field +0x36); the admin sets it for N.MUSIC/N.RADIO, TPCsources for CD.</summary>
    uint8_t LinkKey() const { return FLinkKey; }
    void LinkKey(uint8_t value) { FLinkKey = value; }

    /// <summary>Comparison value IR byte 0 &amp; 0x7F (field +0x37, 0 everywhere).</summary>
    uint8_t IrByte0() const { return FIrByte0; }

    /// <summary>Comparison value IR byte 2 (field +0x38, 0 everywhere).</summary>
    uint8_t IrByte2() const { return FIrByte2; }

    /// <summary>Evaluate IR also outside SystemConfiguration 1/2/6 (field +0x39).</summary>
    bool IrAlways() const { return FIrAlways; }

    /// <summary>Send text status (0x2C/0x06) when setting the display text (field +0x3a).</summary>
    bool SendTextStatus() const { return FSendTextStatus; }

    /// <summary>On Activate/Deactivate report event +0xa0 with 0 itself (field +0x3b; Assumption: "Deblank" without proxy).</summary>
    bool AutoDeblank() const { return FAutoDeblank; }

    /// <summary>Own sender in telegrams = node of the master/SL (0xC0, 0xC1, 0xC2), otherwise 0 (field +0x40).</summary>
    uint8_t MasterNode() const { return FMasterNode; }

    /// <summary>Audio device (field +0x41): 0x82 byte 9 = 1, otherwise 2; standby address 1.</summary>
    bool Audio() const { return FAudio; }

    /// <summary>Take the position from the connect telegram (field +0x42).</summary>
    bool PositionFromConnect() const { return FPositionFromConnect; }

    /// <summary>Send status only to Requester (SL), otherwise to the listeners of the link log (field +0x43).</summary>
    bool StatusToRequesterOnly() const { return FStatusToRequesterOnly; }

    /// <summary>Destination node for status, for the SL the requester (field +0x44).</summary>
    uint8_t Requester() const { return FRequester; }

    /// <summary>The device distributes its audio into the network (field +0x45).</summary>
    bool Distributing() const { return FDistributing; }

    /// <summary>The device is locally selected (field +0x46).</summary>
    bool LocallySelected() const { return FLocallySelected; }

    /// <summary>Who selected the device: 0 Unknown, 1 IR, 2 Timer, 3 Application (field +0x47).</summary>
    uint8_t Activator() const { return FActivator; }

    /// <summary>State for status: 2 active, 6 free (field +0x48).</summary>
    uint8_t State() const { return FState; }

    /// <summary>Position or track (field +0x49).</summary>
    uint8_t Position() const { return FPosition; }

    /// <summary>Previous position, "PositionStore" (field +0x4a); on timer play the admin sets the program number here.</summary>
    uint8_t PositionStore() const { return FPositionStore; }
    void PositionStore(uint8_t value) { FPositionStore = value; }

    /// <summary>Time value for status (field +0x4c, only ever set to 0 in these units).</summary>
    uint16_t TimeValue() const { return FTimeValue; }

    /// <summary>Display text (field +0x50).</summary>
    const std::string& DisplayText() const { return FDisplayText; }

    /// <summary>Fixed text length, 0 = free, at most 32 (field +0x54).</summary>
    uint8_t TextLength() const { return FTextLength; }
    void TextLength(uint8_t value) { FTextLength = value; }

    /// <summary>Send text twice, the second with byte 11 = 2 (field +0x55).</summary>
    bool TextTwice() const { return FTextTwice; }
    void TextTwice(bool value) { FTextTwice = value; }

    /// <summary>Navigator state 0–3 (field +0x58, DWord).</summary>
    int NavigatorState() const { return FNavigatorState; }

    /// <summary>SL: navigator value from the connect telegram, byte 16 (field +0x5c).</summary>
    uint8_t SlNavigatorValue() const { return FSlNavigatorValue; }

    /// <summary>SL: ScreenFormat (field +0x5d).</summary>
    uint8_t ScreenFormat() const { return FScreenFormat; }

    /// <summary>SL: WantedSignalType (field +0x5e).</summary>
    uint8_t WantedSignal() const { return FWantedSignal; }

    /// <summary>SL: WantedSignalType changed (field +0x5f).</summary>
    uint8_t WantedSignalChanged() const { return FWantedSignalChanged; }

    /// <summary>Node that sent LINK_CONNECT_COMMAND (field +0x61); N.MUSIC/N.RADIO proxy V+0x108 reads and clears it.</summary>
    uint8_t LinkConnectSender() const { return FLinkConnectSender; }
    void LinkConnectSender(uint8_t value) { FLinkConnectSender = value; }

    /// <summary>Field +0x64, read by GetMenuName; set by the N.MUSIC/N.RADIO proxies (0x41ff084 ff.).</summary>
    const std::string& MenuNameKey() const { return FMenuNameKey; }
    void MenuNameKey(const std::string& value) { FMenuNameKey = value; }

    /// <summary>Locally selected or distributed (0x41da568).</summary>
    bool IsActive() const { return FDistributing || FLocallySelected; }

    // ---- Events ----

    /// <summary>Distributing changed (event +0x68; TPCsources 0x41de75c).</summary>
    TEvent<TPCgenericDevice*> OnDistributingChange;

    /// <summary>Locally selected changed (event +0x70; TPCsources 0x41de890).</summary>
    TEvent<TPCgenericDevice*> OnLocallySelectedChange;

    /// <summary>New state (event +0x78, from UpdateState; receiver not found).</summary>
    TEvent<TPCgenericDevice*> OnStateChange;

    /// <summary>Source key while the device is already locally selected (event +0x80; TPCsources 0x41deafc).</summary>
    TEvent<TPCgenericDevice*> OnReselect;

    /// <summary>Navigator active again (event +0x88; TPCsources 0x41deb10).</summary>
    TEvent<TPCgenericDevice*> OnNavigatorActivate;

    /// <summary>Status (event +0x90, from DoStatus; Assumption: proxy 0x41f48d8).</summary>
    TEvent<TPCgenericDevice*> OnStatus;

    /// <summary>Control key (event +0x98: sender, cl, P4 key, P5, P6; Assumption: proxy 0x41f678c).</summary>
    TEvent<TPCgenericDevice*, uint8_t, uint8_t, uint8_t, uint8_t> OnKey;

    /// <summary>Audio muted during selection (true) or released (false) (event +0xa0; TPCsources 0x41deb24).</summary>
    TEvent<TPCgenericDevice*, bool> OnSelect;

    /// <summary>Deselected by standby (event +0xa8; TPCsources 0x41deb38).</summary>
    TEvent<TPCgenericDevice*> OnDeactivatedByStandby;

    // ---- Virtual methods ----

    /// <summary>
    /// VMT +0x54, 0x41da4f8 (name not confirmed in the original): active → state 2, time 0, text = name; otherwise state 6,
    /// position, time, text and requester cleared; then event +0x78.
    /// </summary>
    void UpdateState();

    /// <summary>
    /// VMT +0x58, 0x41db998 (name not confirmed in the original): only while distributing, source status (kind
    /// <paramref name="kind"/>, 0, 1, 1, 0) and system status to the requester (SL) or to all listeners of the own link log.
    /// </summary>
    void BroadcastStatus(uint8_t kind);

    /// <summary>VMT +0x60, 0x41da548 (name not confirmed in the original): event +0x90.</summary>
    void DoStatus();

    /// <summary>
    /// VMT +0x64, 0x41daacc (name not confirmed in the original): control keys via the link (0x0D), HARD STANDBY from the
    /// master (0x11), STANDBY-SOFT from the audio master (0x10).
    /// </summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>
    /// VMT +0x68, 0x41dadd8 (name not confirmed in the original): IR code (format, link, unit, key). Only with
    /// SystemConfiguration 1, 2 (video device), 6 (audio device) or IrAlways: source key → select locally
    /// (already selected → event +0x80); locally selected: control key → event +0x98, standby key of own link kind → deselect.
    /// </summary>
    void IRprocess(const std::vector<uint8_t>& ir, bool& handled);

    /// <summary>VMT +0x6c, 0x41daf08 (name not confirmed in the original): system status (0x82) to <paramref name="destination"/>.</summary>
    void SendPriSystemStatus(uint8_t destination);

    /// <summary>
    /// VMT +0x70, 0x41dafc4 (name not confirmed in the original): SOURCE_STATUS (0x87, subtype 4) to ALL_SOURCE_USERS (0x83).
    /// Kind 0: 43 bytes, kind 1: 38 bytes "free", kind 2: 38 bytes with mask 0x0028; other kind: 43 bytes header only, no checksum.
    /// </summary>
    void SendSourceStatus(uint8_t kind, uint8_t a, uint8_t p4, uint8_t p5, uint8_t p6);

    /// <summary>
    /// VMT +0x74, 0x41db520 (name not confirmed in the original): display text (0x2C/0x06) to 0x83; with
    /// TextTwice a second time with byte 11 = 2.
    /// </summary>
    void SendAsciiStatus();

    /// <summary>
    /// VMT +0x78, 0x41da7a8 ("TPCgenericDevice.ActivateLocallySelected"): only if not locally selected. With
    /// SystemConfiguration 5 and 7 nothing is selected, instead IR_SIMUL_LOW is sent to the video master; otherwise event
    /// +0xa0 (muted), locally selected, event +0x70, state, status, with AutoDeblank event +0xa0 (released).
    /// </summary>
    void ActivateLocallySelected(uint8_t activator);

    /// <summary>
    /// VMT +0x7c, 0x41da8e4 (name not confirmed in the original): only if locally selected. Deselect; if the device was
    /// active and without AutoDeblank, event +0xa0 (released), event +0x70, state, status; with
    /// <paramref name="byStandby"/> event +0xa8.
    /// </summary>
    void DeactivateLocallySelected(bool byStandby);

    /// <summary>
    /// VMT +0x80, 0x41da974 (name not confirmed in the original, proxy slot +0xd0): active → event +0xa0 (released);
    /// otherwise warning 0x35 "Unnecessary Deblanking".
    /// </summary>
    void Deblank();

    // ---- Non-virtual methods ----

    /// <summary>0x41da57c (name not confirmed in the original): SetDistributing with the previous trigger.</summary>
    void SetDistributingKeepActivator(bool value);

    /// <summary>
    /// 0x41da588 ("SetDistributing"): only on a change: set value and trigger, event +0x68, state if the activity
    /// changed, status.
    /// </summary>
    void SetDistributing(bool value, uint8_t activator);

    /// <summary>0x41da708 (name not confirmed in the original): set trigger ("Update Activator e.g for TimerPlay: ").</summary>
    void SetActivator(uint8_t activator);

    /// <summary>
    /// 0x41da9d4 (name not confirmed in the original, proxy slot +0xd4): remember old position; on a new position
    /// distribute status (BroadcastStatus kind 2) and event +0x90.
    /// </summary>
    void SetPosition(uint8_t position);

    /// <summary>0x41da9f8 (name not confirmed in the original): set display text; send it with SendTextStatus while distributing.</summary>
    void SetDisplayText(const std::string& text);

    /// <summary>0x41daa60 (name not confirmed in the original): fixed text; turns off sending twice.</summary>
    void SendStaticText(const std::vector<uint8_t>& header, const std::string& text);

    /// <summary>
    /// Telegram of 0x41db7ac (name not confirmed in the original): 0x2C/0x0B to 0x83 with 12-byte header
    /// (<paramref name="header"/>, record with 12 bytes and text) and at most 23 characters. As in the original without
    /// checksum and trailing 00 (Assumption: bug in the original).
    /// </summary>
    std::vector<uint8_t> StaticTextTelegram(const std::vector<uint8_t>& header, const std::string& text);

    /// <summary>0x41db9fc (name not confirmed in the original): navigator state from the connect telegram.</summary>
    void SetNavState(int value);

    /// <summary>0x41dbabc (name not confirmed in the original): navigator event; 0xFF resets; change to 1/3 reports +0x88.</summary>
    void NavStateEvent(int value);

    /// <summary>0x41dbbd8 (name not confirmed in the original).</summary>
    int GetNavState() const { return FNavigatorState; }

    /// <summary>0x41dbbdc (name not confirmed in the original): navigator status (0x10) to the video master, then reset the state.</summary>
    void SendNavigatorStatus();

    /// <summary>0x41dbc64 (name not confirmed in the original): source matches the name ("NAVIGATOR" 0x47, "N.MUSIC" 0x7A, "N.RADIO" 0xA1).</summary>
    static bool IsAlias(const std::string& name, uint8_t source);

    /// <summary>SpeakerMode (field +0x60).</summary>
    uint8_t SpeakerMode() const { return FSpeakerMode; }

    /// <summary>0x41dbd28 (name not confirmed in the original, "NU SKRIVER VI SPEAKERMODE: ").</summary>
    void SetSpeakerMode(uint8_t value);

    /// <summary>0x41dbdb8 (name not confirmed in the original, "NU LÆSER VI SPEAKERMODE: ").</summary>
    uint8_t GetSpeakerMode();

    /// <summary>
    /// 0x41dbe4c (name not confirmed in the original): menu name according to field +0x64 and the registry addresses of
    /// N.MUSIC/N.RADIO (0x41c7db4, missing → write 0). Without +0x64 set the result is " ".
    /// </summary>
    std::string GetMenuName();

    /// <summary>
    /// 0x41dc07c (name not confirmed in the original): byte <paramref name="index"/> of the binary value HKCU\Software\Bang
    /// &amp; Olufsen\BeoLinkMedia "WantedSignalType" (6 bytes); if missing, write the default (0x41dc188) and re-read; else 1.
    /// Rebuild: from <paramref name="registry"/> (MLsrv reads no values itself). An index above 5 is read by the original
    /// past the field (stack); here 1 applies then.
    /// </summary>
    static uint8_t WantedSignalType(TMLserverSettings& registry, uint8_t index);

protected:
    /// <summary>The system (field +0x30).</summary>
    TMLsystem* system;

private:
    // C# internal set: the masters set these values.
    friend class TPCMLmaster;
    friend class TPCSLhandler;
    void MasterNode(uint8_t value) { FMasterNode = value; }
    void StatusToRequesterOnly(bool value) { FStatusToRequesterOnly = value; }
    void Requester(uint8_t value) { FRequester = value; }
    void SlNavigatorValue(uint8_t value) { FSlNavigatorValue = value; }
    void ScreenFormat(uint8_t value) { FScreenFormat = value; }
    void WantedSignal(uint8_t value) { FWantedSignal = value; }
    void WantedSignalChanged(uint8_t value) { FWantedSignalChanged = value; }

    void StatusBody(std::vector<uint8_t>& t);
    static uint8_t At(const std::vector<uint8_t>& d, size_t i);
    static uint8_t Sum(const std::vector<uint8_t>& t, size_t count);

    TMLserverSettings& registry;

    uint8_t FSource = 0;
    uint8_t FLinkId = 0;
    uint8_t FLinkKey = 0;
    uint8_t FIrByte0 = 0;
    uint8_t FIrByte2 = 0;
    bool FIrAlways = false;
    bool FSendTextStatus = false;
    bool FAutoDeblank = false;
    uint8_t FMasterNode = 0;
    bool FAudio = false;
    bool FPositionFromConnect = false;
    bool FStatusToRequesterOnly = false;
    uint8_t FRequester = 0;
    bool FDistributing = false;
    bool FLocallySelected = false;
    uint8_t FActivator = 0;
    uint8_t FState = 0;
    uint8_t FPosition = 0;
    uint8_t FPositionStore = 0;
    uint16_t FTimeValue = 0;
    std::string FDisplayText;
    uint8_t FTextLength = 0;
    bool FTextTwice = false;
    int FNavigatorState = 0;
    uint8_t FSlNavigatorValue = 0;
    uint8_t FScreenFormat = 0;
    uint8_t FWantedSignal = 0;
    uint8_t FWantedSignalChanged = 0;
    uint8_t FLinkConnectSender = 0;
    std::string FMenuNameKey;
    uint8_t FSpeakerMode = 0;
};

} // namespace mlsrv
