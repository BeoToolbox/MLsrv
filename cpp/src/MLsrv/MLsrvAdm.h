// C++ port of MLsrvAdm.cs.
#pragma once

#include "BOaudio.h"
#include "ExtCtrls.h"
#include "HWpstOfc.h"
#include "MLctrSrc.h"
#include "MLsrvBas.h"
#include "MLsrvSSK.h"
#include "MLsystem.h"
#include "PCsrc.h"
#include "PLmsgCtr.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace mlsrv {

/// <summary>
/// Registry values for MLsrv (rebuild-specific; MLsrv.dll reads no Registry). At startup BeoIpcML loads all values of the
/// keys BeoLinkPC and BeoLinkMedia (HKCU); what the original writes to the Registry is reported by OnWriteInteger, and
/// BeoIpcML then writes it. As with TRegistry.ReadBool/WriteBool, values are integers (Bool = 0/1).
/// </summary>
class MLSRV_CPP_API TMLserverSettings final
{
public:
    /// <summary>HKCU key of BeoLink PC (in the original written sometimes "Beolink PC", sometimes "BeoLink PC"; the same key).</summary>
    static constexpr const char* BeoLinkPC = "SOFTWARE\\Bang & Olufsen\\BeoLink PC";

    /// <summary>HKCU key of the compatibility values.</summary>
    static constexpr const char* BeoLinkMedia = "Software\\Bang & Olufsen\\BeoLinkMedia";

    TMLserverSettings() = default;
    TMLserverSettings(const TMLserverSettings&) = delete;
    TMLserverSettings& operator=(const TMLserverSettings&) = delete;

    /// <summary>Value written (key, name, value).</summary>
    TEvent<const std::string&, const std::string&, int> OnWriteInteger;

    /// <summary>Take over a value from the Registry at startup (without event).</summary>
    void Load(const std::string& key, const std::string& name, int value);

    /// <summary>TRegistry.ValueExists.</summary>
    bool ValueExists(const std::string& key, const std::string& name);

    /// <summary>TRegistry.ReadInteger; as in the original, a missing value raises an exception.</summary>
    int ReadInteger(const std::string& key, const std::string& name);

    /// <summary>TRegistry.WriteInteger.</summary>
    void WriteInteger(const std::string& key, const std::string& name, int value);

    /// <summary>Binary value written (key, name, value).</summary>
    TEvent<const std::string&, const std::string&, const std::vector<uint8_t>&> OnWriteBinary;

    /// <summary>Take over a binary value from the Registry at startup (without event).</summary>
    void Load(const std::string& key, const std::string& name, const std::vector<uint8_t>& value);

    /// <summary>TRegistry.ReadBinaryData; empty if the value is missing.</summary>
    std::optional<std::vector<uint8_t>> ReadBinary(const std::string& key, const std::string& name);

    /// <summary>TRegistry.WriteBinaryData.</summary>
    void WriteBinary(const std::string& key, const std::string& name, const std::vector<uint8_t>& value);

    /// <summary>
    /// 0x41c7db4 (unit not determined, name not confirmed in the original): read integer; if the value is missing, write and return the default.
    /// </summary>
    int RegReadInt(const std::string& key, const std::string& name, int defaultValue);

    /// <summary>
    /// 0x421077c (name not confirmed in the original): read value; if missing, with <paramref name="writeDefault"/> write the default (the current
    /// value of the target). Result is the value or the default.
    /// </summary>
    int ReadTimeout(const std::string& name, int current, bool writeDefault);

private:
    // C++ port: StringComparer.OrdinalIgnoreCase is replaced by an ASCII case-insensitive comparison.
    struct IgnoreCaseLess
    {
        bool operator()(const std::string& a, const std::string& b) const;
    };

    static std::string Id(const std::string& key, const std::string& name);

    std::mutex valuesLock;
    std::map<std::string, int, IgnoreCaseLess> values;
    std::mutex binariesLock;
    std::map<std::string, std::vector<uint8_t>, IgnoreCaseLess> binaries;
};

/// <summary>
/// Original: unit MLsrvAdm, class TMLserverAdmin (method table 0x420f288, parent TMLServerBaseComponentWithState,
/// size 0xE0) – owns post office, state stack, MLsystem, ML sources, PC sources, sound and PL messages,
/// wires their events, distributes IR and ML telegrams, switches the box audio (audio switch) and starts/stops via
/// PostOffice.Initialised (state +0x68).
/// Rebuild: MLsrv has no thread of its own; as the message loop of the EXE in the original, the host drives it
/// (TTimer.ProcessTimers, TUSBMLproxy.Poll) and calls all methods in that one thread (MLsrvControl).
/// </summary>
class MLSRV_CPP_API TMLserverAdmin final : public TMLServerBaseComponentWithState
{
public:
    /// <summary>Values of state +0x68. Names not confirmed in the original.</summary>
    static constexpr uint8_t cAdminStarting = 0, cAdminRunning = 1, cAdminStopping = 2, cAdminStopped = 3;

    /// <summary>
    /// VMT +0x68, 0x420fa54 ("TMLserverAdmin.CreateInit finished!!"). Parameters as in the original (call 0x4214c60;
    /// values from MLsrvRegistrySettingsRead), plus the Registry values (<paramref name="registry"/>).
    /// </summary>
    TMLserverAdmin(bool debug, bool debugAll, bool useUsb, bool useGrayBox, uint16_t delayInitialise, uint8_t konst1,
        uint8_t lastLegalAdr, bool localTVavailable, bool forceType2connections, uint8_t systemConfiguration, uint8_t internetSwitch,
        uint8_t optionsProgramming, bool disablePCNavigator, bool fKeyBox, TMLserverSettings& registry);

    // ---- Sub-objects (names not confirmed in the original) ----

    /// <summary>State stack (field +0x40).</summary>
    TMLserverStateStack& StateStack() { return *FStateStack; }

    /// <summary>Post office (field +0x44).</summary>
    THWpostOffice& PostOffice() { return *FPostOffice; }

    /// <summary>Field +0x48.</summary>
    TMLsystem& MLsystem() { return *FMLsystem; }

    /// <summary>Field +0x4c (in the original only for SystemConfiguration 1–8, i.e. always).</summary>
    TMLcentralSources& CentralSources() { return *FCentralSources; }

    /// <summary>The PC devices (field +0x50).</summary>
    TPCsources& PCsources() { return *FPCsources; }

    /// <summary>Field +0x54.</summary>
    TBOaudio& BOaudio() { return *FBOaudio; }

    /// <summary>Field +0x58, only for SystemConfiguration 4, 6, 7, 8.</summary>
    TPLmsgCtr* PLmsgCtr() { return FPLmsgCtr.get(); }

    // ---- Fields ----

    /// <summary>State (field +0x68): 0 starting, 1 running, 2 stopping, 3 stopped.</summary>
    uint8_t RunState() const { return FRunState; }

    /// <summary>Muted by the master (field +0x69).</summary>
    bool MutedByMaster() const { return FMutedByMaster; }

    /// <summary>Field +0x6a from TMLcentralSources +0x70 (meaning not confirmed; only set).</summary>
    bool ReplacedByMaster() const { return FReplacedByMaster; }

    /// <summary>Active senders in order of activation (field +0x70, "FlsSourceActivationSequence").</summary>
    const std::vector<TObject*>& FlsSourceActivationSequence() const { return activeSenders; }

    /// <summary>PlayTimer active (field +0x75; TSystem sets it).</summary>
    bool PlayTimer() const { return FPlayTimer; }
    void PlayTimer(bool value) { FPlayTimer = value; }

    /// <summary>Registry "CompatabilityEnabled" (field +0x78).</summary>
    int CompatabilityEnabled() const { return FCompatabilityEnabled; }

    /// <summary>Registry "CompatabilityAssociation" (field +0x7c).</summary>
    int CompatabilityAssociation() const { return FCompatabilityAssociation; }

    /// <summary>Registry "BeoLinkMediaEnabled" (field +0x80).</summary>
    int BeoLinkMediaEnabled() const { return FBeoLinkMediaEnabled; }

    /// <summary>Active source in compatibility mode (field +0x84, "IR ActiveSource=").</summary>
    int CompatibilityActiveSource() const { return FCompatibilityActiveSource; }

    /// <summary>Registry "VideoMasterOption" (field +0x88).</summary>
    int VideoMasterOption() const { return FVideoMasterOption; }

    /// <summary>AV mode detected (field +0x8c).</summary>
    bool AvMode() const { return FAvMode; }

    // ---- Events (names not confirmed in the original) ----

    /// <summary>Started (event +0x90; main form 0x42160f0 prAdminStarted).</summary>
    TEvent<TObject*> OnStarted;

    /// <summary>Stopped (event +0x98; main form 0x42161fc prAdminStopped).</summary>
    TEvent<TObject*> OnStopped;

    /// <summary>Before IR processing (event +0xa0, sender).</summary>
    TEvent<TObject*> OnBeforeIR;

    /// <summary>Before ML processing (event +0xa8, sender).</summary>
    TEvent<TObject*> OnBeforeML;

    /// <summary>IR hook (event +0xb0: sender, hex text; result true = handled).</summary>
    const std::function<bool(TObject*, const std::string&)>& IRHook() const { return FIRHook; }
    void IRHook(std::function<bool(TObject*, const std::string&)> value) { FIRHook = std::move(value); }

    /// <summary>ML hook (event +0xb8: sender, hex text; result true = handled).</summary>
    const std::function<bool(TObject*, const std::string&)>& MLHook() const { return FMLHook; }
    void MLHook(std::function<bool(TObject*, const std::string&)> value) { FMLHook = std::move(value); }

    /// <summary>Forwarding of MLsystem event +0x28 CrashDump (event +0xc0).</summary>
    TEvent<TObject*> OnCrashDump;

    /// <summary>Forwarding of headphone jack (event +0xc8).</summary>
    TEvent<TObject*> OnHeadphoneSwitch;

    /// <summary>Forwarding of state change (event +0xd0, sender = triggering object).</summary>
    TEvent<TObject*> OnSubStateChange;

    /// <summary>Forwarding of TMLcentralSources +0x78 (Standby) (event +0xd8).</summary>
    TEvent<TObject*> OnStandby;

    // ---- Debug ----

    /// <summary>VMT +0x30, 0x4210398: also post office, TPCsources and TMLcentralSources.</summary>
    void SetDebug(bool value) override;

    /// <summary>VMT +0x34, 0x42103d0: also post office.</summary>
    void SetDebugDetail(bool value) override;

    /// <summary>
    /// Destructor 0x421029c ("Destroy BEGIN/END"): free PCsources (+0x50), CentralSources (+0x4c), BOaudio (+0x54),
    /// MLsystem (+0x48), PostOffice (+0x44, closes the box), the timers +0x60 and +0x5c, StateStack (+0x40), the window
    /// handle (+0x6c, DeallocateHWnd; no window in the rebuild) and the sender list (+0x70). The inherited
    /// TComponent.Destroy then frees the owned components in reverse order of creation: the key release timer (+0x64,
    /// Owner = self at 0x42100be) and PLmsgCtr (+0x58, Owner = self at 0x420fd63).
    /// </summary>
    void Dispose();

    // ---- Start/Stop ----

    /// <summary>
    /// VMT +0x6c, 0x421290c ("Start BEGIN/END"): stopped → initialize post office (then OnStarted via
    /// prPstOffInitChanged) or already initialized → running, OnStarted. While stopping, exception.
    /// </summary>
    void Start();

    /// <summary>
    /// VMT +0x70, 0x4212a9c ("Stop BEGIN/END"): running → write back LastLegalAdr, reset devices, request 9
    /// (ShutDown) to the stack; shutdown chain via ActivateParentState → DelayUnitialise → post office.
    /// </summary>
    void Stop();

    /// <summary>VMT +0x64, 0x421106c ("ActivateParentState"): request 9 → devices back, audio off, STP/Device, stack off, DelayUnitialise.</summary>
    void ActivateParentState(const TStateRecord& record) override;

    /// <summary>0x4212e74/0x4212e7c: DelayUnitialise in ms.</summary>
    int DelayUnitialise() const { return delayUnitialiseTimer.Interval(); }
    void DelayUnitialise(int value) { delayUnitialiseTimer.Interval(value); }

    /// <summary>0x4212e88/0x4212e90: watchdog time of the state machine in ms (Registry "TimeoutState").</summary>
    int TimeoutState() const { return stateTimer.Interval(); }
    void TimeoutState(int value) { stateTimer.Interval(value); }

    // ---- State ----

    /// <summary>
    /// VMT +0x5c, 0x4210f5c (name not confirmed in the original; stack watchdog 0x42110f8, watchdog +0x60): clear stack, reset busy
    /// object, all local key holders return the key.
    /// </summary>
    void ResetState() override;

    /// <summary>VMT +0x60, 0x4210f94 (name not confirmed in the original): PC sources, ML sources or Standby busy.</summary>
    bool IsBusy() override;

    /// <summary>0x4210fd0 (name not confirmed in the original): busy PC distributor, otherwise ML device, otherwise Standby.</summary>
    TMLServerBaseComponentWithState* GetBusyObject();

    /// <summary>0x4211010 (name not confirmed in the original): state of the busy object, otherwise 0 (TPLmsgCtr).</summary>
    uint8_t GetBusyState();

    // ---- Registry ----

    /// <summary>
    /// VMT +0x78, 0x42107d0 (name not confirmed in the original): time values from the Registry; create missing ones with the current value if
    /// <paramref name="writeDefaults"/>.
    /// </summary>
    void LoadTimeouts(bool writeDefaults);

    /// <summary>
    /// 0x4213c80 (name not confirmed in the original): compatibility values (missing → write default). Also TSystem
    /// OnScreenConfigUpdated 0x4207cf4 (interface group system).
    /// </summary>
    void LoadCompatibility();

    /// <summary>0x4213bf8 (name not confirmed in the original): compatibility mode only with BeoLinkMediaEnabled = 1, otherwise 0.</summary>
    void SetCompatabilityEnabled(int value);

    // ---- Window messages ----

    /// <summary>
    /// 0x4210448 (WndProc of window +0x6c): WM_QUERYENDSESSION (0x11) switches off the ML sources and waits 1 s;
    /// WM_POWERBROADCAST (0x218) refuses Suspend/Standby while something is running. Result empty = DefWindowProc.
    /// Rebuild: MLsrv has no window; the caller passes the messages in on the box thread.
    /// </summary>
    std::optional<intptr_t> WndProc(uint32_t message, intptr_t wParam);

    // ---- ML reception ----

    /// <summary>VMT +0x80, 0x4210e5c ("PokeReceiveTGML"): ML telegram as hex text, as if it had been received.</summary>
    void PokeReceiveTGML(const std::string& text);

    /// <summary>
    /// 0x4211100 (name not confirmed in the original): answer program status <c>Z S 01 14 00 00 00 3C 01 0F S</c>; sender
    /// 0xC1 for SystemConfiguration 1, 4, 5, 6, 8, 0xC0 for 2, otherwise the own node.
    /// </summary>
    void AnswerProgramStatus(uint8_t destination);

    // ---- IR reception ----

    /// <summary>VMT +0x7c, 0x4210d74 ("PokeReceiveTGIR"): IR code as hex text (exactly 4 bytes).</summary>
    void PokeReceiveTGIR(const std::string& text);

    /// <summary>
    /// 0x42116c0 (name not confirmed in the original; post office +0x60): IR code (format, link, unit, key). Compatibility mode →
    /// HandleServiceSolution; otherwise only when running: hook, event +0xa0, sound menu, volume key wakes the most recently
    /// distributing source or ListenIn, MLsystem, then to the most recently activated sender or PC and ML sources.
    /// </summary>
    void ReceiveTGIR(TObject* sender, const std::vector<uint8_t>& ir);

    /// <summary>
    /// Audio switch for the box audio (0x4212170, name not confirmed in the original): if the N.MUSIC or N.RADIO device runs on the Master Link,
    /// everything stays as it is. Otherwise, depending on the running ML device and locally selected or distributing PC devices, audio
    /// on/off, SoundSw (4 = Master Link, 1 = PC input), speakers and headphones.
    /// </summary>
    void UpdateAudio();

    /// <summary>VMT +0x74, 0x4212e34 (name not confirmed in the original): flag; with USB mute speakers (if powered) and headphones (if plugged in).</summary>
    void MuteByMaster(bool mute);

    // ---- Compatibility mode ----

    /// <summary>
    /// 0x4212e9c ("HandleServiceSolution()"): IR in compatibility mode as ML telegrams to ourselves (PokeReceiveTGML,
    /// nothing to the box): start key → Navigator START; then depending on the active source STANDBY or keys to V_PC1 (0x47).
    /// </summary>
    void HandleServiceSolution(const std::vector<uint8_t>& ir);

    // ---- Helpers ----

    /// <summary>
    /// 0x41c946c (unit not determined, name not confirmed in the original): hex text to bytes, two characters each from position 1, 4, 7 … up to
    /// ";" or end of text; at most <paramref name="max"/> bytes, but never more than 99. Invalid pair → empty.
    /// </summary>
    static std::optional<std::vector<uint8_t>> HexTextToBytes(const std::string& text, int max);

private:
    void DebugAll(const std::string& text);

    // 0x4212714 "tmrDelayUnitialiseTimer".
    void tmrDelayUnitialiseTimer();

    // 0x42128bc: watchdog of the state machine.
    void OnStateTimer();

    // 0x4211ad0 "prPstOffConnectedChanged".
    void prPstOffConnectedChanged();

    // 0x4211c18 "prPstOffInitChanged".
    void prPstOffInitChanged();

    // 0x42123d8 (via 0x4212414, 0x421241c, 0x4212424): restart watchdog, on while busy; event +0xd0.
    void StateChanged(TObject* sender);

    // 0x4211568 (name not confirmed in the original): ML hook (only from the post office), event +0xa8, then the core.
    void ReceiveTGML(TObject* sender, const std::vector<uint8_t>& data, bool poked);

    // 0x42111c8 (name not confirmed in the original): PlayTimer commands (payload 0x3C), then to MLsystem, ML sources, PC sources, sound.
    void ReceiveTGMLcore(const std::vector<uint8_t>& d);

    // Branch d9 = 2 of 0x42111c8: start device d13 (d12 = 1, program d14) or stop it (d12 = 2).
    void TimerPlay(const std::vector<uint8_t>& d);

    // 0x4211e68 "Sender has just gone Active/UN-Active".
    void SenderActiveChange(TObject* sender);

    // 0x42120ac: Navigator excluded. PC device active → into the list (except when deselecting) and sign off all running
    // ML devices via SoftStandby, then select the device locally again; otherwise out of the list; then the audio switch.
    void PcSenderChange(TPCgenericDevice* device);

    // 0x421242c (name not confirmed in the original; Standby result).
    void ConnectionChanged(TObject* sender, bool success);

    // 0x42125b0 (TMLcentralSources +0x68, TPCsources +0x58): MuteByMaster, on 0 then the audio switch.
    void MuteByMasterChanged(TObject* sender, bool mute);

    // 0x42125d4.
    void DoOnStandby(TObject* sender);

    // 0x42125f4: deselect all locally selected PC devices.
    void DeactivateAllLocallySelected();

    // 0x42126a4 (TPCsources +0x78, key refused on switch-off): deselect all other locally selected PC devices except
    // the PC audio (0x47).
    void DeactivateOtherLocallySelected(TPCgenericDevice* device);

    // 0x4212644: reselect the ML device of this source (trigger 3).
    void ReactivateSource(uint8_t source);

    static std::vector<uint8_t> KeyTelegram(uint8_t cmd);

    // 0x4213858 (name not confirmed in the original): start key of the assigned source; result is the assignment, otherwise 0.
    int CompatibilityStartKey(int association, const std::vector<uint8_t>& ir);

    // 0x421393c (name not confirmed in the original): key of another source per VideoMasterOption.
    static bool IsOtherSourceKey(int option, const std::vector<uint8_t>& ir);

    // 0x4213a40 (name not confirmed in the original): AV mode (link 0, key 0x81, 0x91–0x94, 0x97 for VideoMasterOption ≤ 2).
    bool DetectAvMode(int option, const std::vector<uint8_t>& ir);

    // 0x4213ae0 (name not confirmed in the original): Standby key 0x0C with allowed link (bit field 0x4213b38 for VideoMasterOption < 2).
    static bool IsStandbyKey(int option, const std::vector<uint8_t>& ir);

    // 0x4213bd0 (name not confirmed in the original).
    void StartKeyReleaseTimer(int interval);

    // 0x4213b3c: simulate key release.
    void OnKeyReleaseTimer();

    static uint8_t At(const std::vector<uint8_t>& d, size_t i);

    /// <summary>Bytes as hex text "XX XX …" (IntToHex(b, 2) with spaces). Name not confirmed in the original.</summary>
    static std::string HexText(const std::vector<uint8_t>& bytes);

    TMLserverSettings& registry;

    // Sub-objects. C++ port: declared in creation order, so they are destroyed in reverse order (users before the used).
    std::unique_ptr<THWpostOffice> FPostOffice;
    std::unique_ptr<TMLserverStateStack> FStateStack;
    std::unique_ptr<TMLsystem> FMLsystem;
    std::unique_ptr<TBOaudio> FBOaudio;
    std::unique_ptr<TMLcentralSources> FCentralSources;
    std::unique_ptr<TPCsources> FPCsources;
    std::unique_ptr<TPLmsgCtr> FPLmsgCtr;

    TTimer delayUnitialiseTimer;           // +0x5c
    TTimer stateTimer;                     // +0x60
    TTimer keyReleaseTimer;                // +0x64
    std::vector<TObject*> activeSenders;   // +0x70 "FlsSourceActivationSequence"
    bool deselectingPc = false;            // +0x74

    uint8_t FRunState = 0;
    bool FMutedByMaster = false;
    bool FReplacedByMaster = false;
    bool FPlayTimer = false;
    int FCompatabilityEnabled = 0;
    int FCompatabilityAssociation = 0;
    int FBeoLinkMediaEnabled = 0;
    int FCompatibilityActiveSource = 0;
    int FVideoMasterOption = 0;
    bool FAvMode = false;
    std::function<bool(TObject*, const std::string&)> FIRHook;
    std::function<bool(TObject*, const std::string&)> FMLHook;
};

} // namespace mlsrv
