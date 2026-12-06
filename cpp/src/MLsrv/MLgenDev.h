// C++ port of MLgenDev.cs.
// Original: unit MLgenDev. All methods run in the box thread. Received telegrams (tg) count from the destination byte,
// without checksum; L = tg.size(). The original often checks the length one too short or not at all and then reads
// past the end (stack contents); the rebuild reads 0 there (At).
#pragma once

#include "ExtCtrls.h"
#include "MLsrvBas.h"
#include "MLsrvSSK.h"
#include "MLsrvTyp.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mlsrv {

class TMLsystem;
class TMLcentralSources;

/// <summary>
/// Original: unit MLgenDev, class TMLgenericDevice (method table 0x41d6bec, parent TMLServerBaseComponentWithState,
/// instance size 0xD4) – a source on the Master Link as seen by the PC. The sequences (states 1 SourceSelect,
/// 4 SourceControl, 6 HardStandby, 7 SoftStandby) run via the state stack; requests come via
/// TMLcentralSources (ActivateParentState → ActivateInternalState).
/// In the original the events are method pointers (one receiver, sender = device); names not confirmed in the original.
/// </summary>
class MLSRV_CPP_API TMLgenericDevice : public TMLServerBaseComponentWithState
{
public:
    /// <summary>Names of the triggers of a selection (field +0x67, table [0x421a8e8] = 0x421a624).</summary>
    static constexpr const char* ActivatorNames[4] = {"Unknown", "IR", "Timer", "Application"};

    /// <summary>VMT +0x80, 0x41d6e28 ("Create"). Owner omitted as TComponent; it must be TMLcentralSources.</summary>
    TMLgenericDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>
    /// Destructor (VMT −4), 0x41d6fc8: free the LCS timer (+0x44), then TComponent.Destroy. C++ port: the Delphi
    /// destructor body (a timer is freed by switching it off); the memory is released by the owner.
    /// </summary>
    virtual void Destroy();

    /// <summary>TComponent.Owner.</summary>
    TMLcentralSources& Owner() { return *FOwner; }

    /// <summary>Display name (field +0x50, confirmed "FriendlyName="). Rebuild: also TComponent.Name for the debug output.</summary>
    const std::string& FriendlyName() const { return friendlyName; }

    /// <summary>Source number (field +0x54); TMLlistenInDevice sets it anew, the admin for N.MUSIC/N.RADIO from the registry.</summary>
    MlSource Source() const { return FSource; }
    void Source(MlSource value) { FSource = value; }

    /// <summary>IR link byte (field +0x55), compared with IR byte 1: 1 audio, 0 video, 5 V.TAPE/V.DVD.</summary>
    uint8_t IrLink() const { return FIrLink; }

    /// <summary>Beo4 source key (field +0x56), compared with IR byte 3; the admin sets it for N.MUSIC/N.RADIO.</summary>
    uint8_t Beo4Key() const { return FBeo4Key; }
    void Beo4Key(uint8_t value) { FBeo4Key = value; }

    /// <summary>Field +0x57, compared with IR byte 0 &amp; 0x7F. Meaning not confirmed (Assumption: device number).</summary>
    uint8_t IrByte0() const { return FIrByte0; }

    /// <summary>Field +0x58, compared with IR byte 2. Meaning not confirmed.</summary>
    uint8_t IrByte2() const { return FIrByte2; }

    /// <summary>Audio source (field +0x59): telegrams to the audio master 0xC1, otherwise to the video master 0xC0.</summary>
    bool Audio() const { return FAudio; }

    /// <summary>Field +0x5a, always 1; only then does the admin send the program number on timer play (0x42111c8).</summary>
    bool AcceptsNumber() const { return FAcceptsNumber; }

    /// <summary>Activity (field +0x5b, 0x82 byte 13 or 0x87 byte 21).</summary>
    uint8_t StatusActivity() const { return FStatusActivity; }

    /// <summary>Program or track number (field +0x5c, 0x82 byte 12 or 0x87 byte 19).</summary>
    uint8_t StatusPosition() const { return FStatusPosition; }

    /// <summary>Digit last sent with SendNumber (field +0x5d); the admin sets the program number here.</summary>
    uint8_t LastDigit() const { return FLastDigit; }
    void LastDigit(uint8_t value) { FLastDigit = value; }

    /// <summary>16-bit value (field +0x5e, byte 17 low, 18 high), 0xFFFF if the 0x82 telegram is too short.</summary>
    uint16_t StatusMediaPosition() const { return FStatusMediaPosition; }

    /// <summary>Type12 mode of the source selection, 1 or 2 (field +0x60).</summary>
    uint8_t Type12() const { return FType12; }

    /// <summary>Connection via the Master Link (field +0x61, 0x44 state 5 with byte 10 = 2); GetLinkBits bit 1.</summary>
    bool ListenLink() const { return FListenLink; }

    /// <summary>Local connection (field +0x62, 0x44 state 5 with byte 10 = 1); GetLinkBits bit 0.</summary>
    bool ListenLocal() const { return FListenLocal; }

    /// <summary>Field +0x63 from 0x87 byte 25 (1 → off, 2–4 → on). Meaning not confirmed.</summary>
    bool Field63() const { return FField63; }

    /// <summary>Field +0x64 from 0x44 byte 10 or 0x87 byte 22. Meaning not confirmed.</summary>
    bool Field64() const { return FField64; }

    /// <summary>Field +0x65 from 0x44 state 5 byte 24. Meaning not confirmed.</summary>
    uint8_t Field65() const { return FField65; }

    /// <summary>The device is running (field +0x66; 0x41d7ff0 reads it).</summary>
    bool Active() const { return FActive; }

    /// <summary>Trigger of the running selection (field +0x67), see ActivatorNames.</summary>
    uint8_t Activator() const { return FActivator; }

    /// <summary>Text from type 0x2C / payload 0x0006 (field +0x68).</summary>
    const std::string& StatusText() const { return FStatusText; }

    /// <summary>Selected via IR with Type12 = 2 (field +0x6e, SAT only).</summary>
    bool SelectedByIrType2() const { return FSelectedByIrType2; }

    /// <summary>Registry "InternetSwitch" (field +0x70).</summary>
    int InternetSwitch() const { return FInternetSwitch; }

    /// <summary>Last network source 0x7A/0xA1 from 0x44 state 7 (field +0x4a).</summary>
    uint8_t LastNetSource() const { return FLastNetSource; }

    /// <summary>Rejection code from 0x44 state 9, byte 16 (field +0x4b).</summary>
    uint8_t RejectCode() const { return FRejectCode; }

    /// <summary>Wait time for LINK_CONNECT_STATUS in ms (0x41d8c14 / 0x41d8c1c; admin: registry "TimeoutLCSmlDev").</summary>
    int Timeout() const { return lcsTimer.Interval(); }
    void Timeout(int value) { lcsTimer.Interval(value); }

    /// <summary>Now running or no longer running (event +0x78 → TMLcentralSources 0x41da014).</summary>
    TEvent<TObject*> OnActiveChange;

    /// <summary>Status changed (event +0x80 via DoStatusChange; receiver is the status handler of the Ml… source).</summary>
    TEvent<TObject*> OnStatusChange;

    /// <summary>Muted by the master (event +0x88: 1 on 0x44 state 7, 0 on state 5) → central +0x68.</summary>
    TEvent<TObject*, bool> OnMuteByMaster;

    /// <summary>Replaced by the master (event +0x90 on 0x44 state 7) → central +0x70.</summary>
    TEvent<TObject*, bool> OnReplaced;

    /// <summary>Standby or off (event +0x98) → central +0x78.</summary>
    TEvent<TObject*> OnStandby;

    /// <summary>Selected again via IR, was already running (event +0xa0) → central +0x80.</summary>
    TEvent<TObject*> OnReselected;

    /// <summary>HardStandby: key not obtained (event +0xa8) → central +0x88.</summary>
    TEvent<TObject*> OnHardStandbyFail;

    /// <summary>Connection kind changed, HardStandby only partial (event +0xb0) → central +0x90.</summary>
    TEvent<TObject*> OnConnectionChange;

    /// <summary>Network source replaced with InternetSwitch = 1 (event +0xb8, source) → central +0xa0.</summary>
    TEvent<TObject*, uint8_t> OnNetSourceReplaced;

    /// <summary>Source selection rejected (event +0xc0, code +0x4b) → central +0x98.</summary>
    TEvent<TObject*, uint8_t> OnSelectRejected;

    /// <summary>PRI_SYSTEM_STATUS received (event +0xc8) → central +0xa8.</summary>
    TEvent<TObject*> OnSystemStatus;

    /// <summary>
    /// VMT +0x88, 0x41d6ffc (name not confirmed in the original): clear state, running, connection and status, wait time
    /// off. With <paramref name="notify"/>: +0x78 if it was running, +0x38 if it was busy, status on every change.
    /// Not cleared: +0x48–+0x4f, +0x5d and +0xd0–+0xd3.
    /// </summary>
    virtual void Reset(bool notify);

    /// <summary>VMT +0x54, 0x41d7104: wait time for LINK_CONNECT_STATUS runs exactly in state 1/substate 5.</summary>
    void SetState(uint8_t state, uint8_t subState) override;

    /// <summary>VMT +0x8c, 0x41d7138 ("ActivateInternalState", confirmed in the error text): take over request from the stack and start it.</summary>
    virtual void ActivateInternalState(const TStateRecord& record);

    /// <summary>VMT +0x58, 0x41d7204 ("prStateMachineTrigger"); a = parameter (ecx), b/c = stack values.</summary>
    void Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c) override;

    // ---- Requests to the state stack ----

    /// <summary>
    /// VMT +0x9c, 0x41d7e48 ("TMLgenericDevice.Activate"): select the source, only if the device is not running. Type12
    /// from +0x60, otherwise audio 2, video 1 with LocalTVavailable (sys+0x25), otherwise 2.
    /// </summary>
    virtual void Activate(uint8_t activator);

    /// <summary>0x41d7e04 (name not confirmed in the original): control key to the running source (state 4, SrcCtrCmd).</summary>
    void SourceControl(uint8_t key);

    /// <summary>
    /// VMT +0xa0, 0x41d7f5c (name not confirmed in the original, state "HardStandby"): release the source, only if the
    /// device is running. p3 ≠ 0: afterwards event +0x98 if it no longer runs; p4/p5
    /// ≠ 0: release the connection via the link (+0x61) or local (+0x62).
    /// </summary>
    virtual void HardStandby(uint8_t p3, uint8_t p4, uint8_t p5);

    /// <summary>VMT +0xa4, 0x41d7fb0 (name not confirmed in the original, state "SoftStandby"): sign off only this node, only if the device is running.</summary>
    virtual void SoftStandby();

    // Keys (names not confirmed in the original, meaning per Beo4 codes; Assumption). In the original the device classes
    // override them only with a call to the inherited method.

    /// <summary>VMT +0x68, 0x41d80ec: key 0x35.</summary>
    virtual void Play();

    /// <summary>VMT +0x6c, 0x41d80f4: key 0x36.</summary>
    virtual void Stop();

    /// <summary>VMT +0x70, 0x41d810c: key 0x34.</summary>
    virtual void Wind();

    /// <summary>VMT +0x74, 0x41d8114: key 0x32.</summary>
    virtual void Rewind();

    /// <summary>VMT +0x78, 0x41d80fc: key 0x1E.</summary>
    virtual void StepUp();

    /// <summary>VMT +0x7c, 0x41d8104: key 0x1F.</summary>
    virtual void StepDown();

    /// <summary>VMT +0x98, 0x41d811c: any key.</summary>
    virtual void SendKey(uint8_t key);

    /// <summary>
    /// 0x41d7ff4 (name not confirmed in the original): number as digit keys. As in the original the tens digit checks the
    /// original number (≥ 10), not the remainder; the last digit is remembered in +0x5d.
    /// </summary>
    void SendNumber(uint8_t n);

    /// <summary>0x41d8064 (name not confirmed in the original): bit 0 = local connection (+0x62), bit 1 = via the link (+0x61).</summary>
    uint8_t GetLinkBits();

    /// <summary>
    /// 0x41d807c (name from "SetType12: Illegal Type 1/2 Mode"): remember the mode; if the device is running, re-select
    /// (briefly +0x66 = 0, Activate with the previous trigger). With a mode other than 1/2 CrashDump and FatalError, then continue.
    /// </summary>
    void SetType12(uint8_t mode);

    /// <summary>VMT +0x84, 0x41d8124 (name not confirmed in the original): event +0x80.</summary>
    virtual void DoStatusChange();

    // ---- Reception ----

    /// <summary>
    /// VMT +0x90, 0x41d7a84 (name not confirmed in the original): telegram distributor. Status 0x44/0x82/0x87, text
    /// 0x2C/0x0006 and STANDBY 0x10 of the own source; plus always the broadcast "standby to all" (0x80, payload 0x11).
    /// </summary>
    virtual void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>
    /// VMT +0x94, 0x41d7c34 ("TGIRprocess", confirmed: "TMLgenericDevice.TGIRprocess - toplevel!!!"): IR code
    /// (byte 0 format, 1 link, 2 unit, 3 key). The own Beo4 source key selects the source; with the device running,
    /// control keys and standby (0x0C).
    /// </summary>
    virtual void TGIRprocess(const std::vector<uint8_t>& ir, bool& handled);

    /// <summary>0x41c943c (unit not determined, name not confirmed in the original): control keys that go to a running source (bit field 0x41c9450, only up to 0xDF).</summary>
    static bool IsSourceControlKey(uint8_t key);

protected:
    void FriendlyName(const std::string& value);

    /// <summary>Field +0x6c: on 0x44 state 7 send the SoftStandby answer to the master (constructor: on).</summary>
    bool SoftStandbyAnswer() const { return FSoftStandbyAnswer; }
    void SoftStandbyAnswer(bool value) { FSoftStandbyAnswer = value; }

    /// <summary>Field +0x6d, SAT only: remember selection via IR with Type12 = 2 (+0x6e).</summary>
    bool RememberIrType2() const { return FRememberIrType2; }
    void RememberIrType2(bool value) { FRememberIrType2 = value; }

    /// <summary>
    /// Sender by SystemConfiguration (jump tables 0x41d8173, 0x41d827b, 0x41d8349, 0x41d84c5): 2 → 0xC0,
    /// 4–6/8 → 0xC1, 3/7 → own node; HardStandby with 1 → 0xC0. With 0/1 the original does not set the byte otherwise
    /// (stack contents, cannot be replicated); the rebuild then takes the own node. Name not confirmed in the original.
    /// </summary>
    uint8_t SenderAddress(bool hardStandby);

    /// <summary>
    /// 0x41d7454 ("prStateMachineSourceSelect"): key, master query by SystemConfiguration, source selection, then
    /// wait time for LINK_CONNECT_STATUS (timer +0x44). Success is reported by the 0x44 evaluation with trigger 9.
    /// </summary>
    void prStateMachineSourceSelect(uint8_t action);

    /// <summary>Byte <paramref name="i"/> of the telegram; 0 past the end (original: stack contents).</summary>
    static uint8_t At(const std::vector<uint8_t>& tg, size_t i);

    TMLsystem* system; // +0x40

    // Backing fields of the properties (C# setters that are protected or private).
    MlSource FSource = MlSource::Ma;
    uint8_t FIrLink = 0;
    uint8_t FBeo4Key = 0;
    uint8_t FIrByte0 = 0;
    uint8_t FIrByte2 = 0;
    bool FAudio = false;
    bool FAcceptsNumber = false;
    uint8_t FStatusActivity = 0;
    uint8_t FStatusPosition = 0;
    uint8_t FLastDigit = 0;
    uint16_t FStatusMediaPosition = 0;
    uint8_t FType12 = 0;
    bool FListenLink = false;
    bool FListenLocal = false;
    bool FField63 = false;
    bool FField64 = false;
    uint8_t FField65 = 0;
    bool FActive = false;
    uint8_t FActivator = 0;
    std::string FStatusText;
    bool FSoftStandbyAnswer = false;
    bool FRememberIrType2 = false;
    bool FSelectedByIrType2 = false;
    int FInternetSwitch = 0;
    uint8_t FLastNetSource = 0;
    uint8_t FRejectCode = 0;

private:
    uint8_t MasterAddress();
    // 0x41d8144 (name not confirmed in the original): source selection Z S 01 0B 00 00 00 45 07 01 m Q 00 02 x y 00;
    // m = 1/2, x y = 00 01 in mode 1, otherwise 01 00.
    void SendSourceSelect(uint8_t mode);
    // 0x41d824c (name not confirmed in the original): control key Z S 01 0A 00 00 00 0D 02 01 Q T.
    void SendSourceControl(uint8_t key);
    void SendSoftStandby(uint8_t destination, bool flag, bool arg);
    void SendHardStandby(uint8_t destination, bool link, bool local);
    void prStateMachineSourceControl(uint8_t action);
    void prStateMachineHardStandby(uint8_t action);
    void prStateMachineSoftStandby();
    void OnLcsTimer();
    void prLinkConnectStatus(const std::vector<uint8_t>& tg);
    void prPriSystemStatus(const std::vector<uint8_t>& tg);
    void prSourceStatus(const std::vector<uint8_t>& tg);
    void prStatusText(const std::vector<uint8_t>& tg);
    static std::string ActivatorName(uint8_t activator);

    static const uint8_t SourceControlKeys[28];

    TMLcentralSources* FOwner;
    TTimer lcsTimer;                          // +0x44
    bool audioReleasedBySoftStandby = false;  // +0x48
    bool videoReleasedBySoftStandby = false;  // +0x49
    uint8_t softStandbyA = 0, softStandbyB = 0, softStandbyC = 0, softStandbySource = 0; // +0x4c, +0x4d, +0x4e, +0x4f
    uint8_t sourceControlKey = 0;             // +0xd0
    uint8_t hardStandbyEvent = 0, hardStandbyLink = 0, hardStandbyLocal = 0; // +0xd1, +0xd2, +0xd3
    std::string friendlyName;
};

/// <summary>
/// Original: unit MLgenDev, class TMLlistenInDevice (method table 0x41d6d38, parent TMLgenericDevice, size 0xE0) –
/// searches for the source a master is currently distributing (LinkLog, then ActiveSource), turns itself into it and
/// selects it with the inherited SourceSelect. Lives in TMLcentralSources +0xb0, not in the device list.
/// </summary>
class MLSRV_CPP_API TMLlistenInDevice final : public TMLgenericDevice
{
public:
    /// <summary>Destructor 0x41d8cf8: free the ActiveSource timer (+0xd8), then the inherited destructor 0x41d6fc8.</summary>
    void Destroy() override;

    /// <summary>
    /// VMT +0x80, 0x41d8c28. The original sets +0x6c = 0 before the inherited Create, which sets it back to 1; so it
    /// stays 1 (here not cleared at all).
    /// </summary>
    TMLlistenInDevice(TMLcentralSources* owner, TMLsystem* system);

    /// <summary>Wait time of the ActiveSource query in ms (0x41d9600 / 0x41d960c; admin: registry "TimeoutActiveSourceLogQuery").</summary>
    int ActiveSourceTimeout() const { return activeSourceTimer.Interval(); }
    void ActiveSourceTimeout(int value) { activeSourceTimer.Interval(value); }

    /// <summary>VMT +0x88, 0x41d8d30.</summary>
    void Reset(bool notify) override;

    /// <summary>VMT +0x54, 0x41d8e10: ActiveSource wait time runs exactly in state 3/substate 4.</summary>
    void SetState(uint8_t state, uint8_t subState) override;

    /// <summary>VMT +0x90, 0x41d8e48: inherited distributor, then the ActiveSource answer (payload 0x0030).</summary>
    void TGprocess(const std::vector<uint8_t>& tg) override;

    /// <summary>VMT +0xac, 0x41d8f28 (name not confirmed in the original, state "ListenIn"): request state 3.</summary>
    void ListenIn(uint8_t activator);

    /// <summary>VMT +0x58, 0x41d9504 ("TMLlistenInDevice.prStateMachineTrigger"): state 1 inherited, 3 ListenIn.</summary>
    void Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c) override;

    /// <summary>
    /// ActiveSource query (0x41d8d50, name not confirmed in the original): Z S 01 0B 00 00 00 30 00 02. The original
    /// sends 14 bytes (high 0x0D), the last two are uninitialised stack; here 00 00.
    /// </summary>
    static std::vector<uint8_t> ActiveSourceTelegram(uint8_t destination, uint8_t sender);

private:
    void OnActiveSourceTimer();
    void prStateMachineListenIn(uint8_t action, uint8_t node, uint8_t source);
    void NextMaster(uint8_t node, int nextAttempt, uint8_t conf);
    void Found(uint8_t source, bool alwaysType2);

    // C++ port: constructed after the base, so Reset in the base constructor cannot reach it (C#: field initialiser; there
    // Reset(false) of the base constructor switches it off, here it is switched off in the constructor; same effect).
    TTimer activeSourceTimer; // +0xd8
    int attempt = 0;          // +0xdc
};

} // namespace mlsrv
