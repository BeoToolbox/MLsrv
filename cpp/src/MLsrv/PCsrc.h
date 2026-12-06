// C++ port of PCsrc.cs.
// Original: unit PCsrc. All methods run in the box thread. Received telegrams (tg) count from the destination byte,
// without checksum; where the original reads without sufficient length checks, the rebuild reads 0 (At). Requests to
// the state stack are 20-byte records from GetMem in the original; fields the original does not set (stack contents) are 0 here.
// C++ port: the order of the classes is TPCMLmaster, TPCSLhandler, TPCsources (TPCsources owns the other two).
#pragma once

#include "ExtCtrls.h"
#include "MLsrvBas.h"
#include "MLsrvTyp.h"
#include "PCsysDev.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mlsrv {

class TMLsystem;
class TMLserverSettings;
class TAudioLinkLogServe;
class TPCsources;

/// <summary>
/// Original: unit PCsrc, class TPCMLmaster (method table 0x41dd398, parent TMLServerBaseComponentWithState, size 0x68) –
/// the PC as a source on the Master Link for the audio master (0xC1) or video master (0xC0): answers LINK_CONNECT_COMMAND
/// with source selection via the own or a foreign link log, ends distributing (SourceUnselect, HardStandby,
/// AllStandby, ShutDown). The sequences run via the state stack.
/// </summary>
class MLSRV_CPP_API TPCMLmaster final : public TMLServerBaseComponentWithState
{
public:
    /// <summary>Destructor 0x41ded64: free the device list (+0x58), the disconnect timer (+0x48) and the USU timer (+0x44).</summary>
    void Destroy();

    /// <summary>
    /// VMT +0x68, 0x41dec44 (Create(AOwner, Debug, System, node)): only 0xC0 or 0xC1. TComponent.Create is not
    /// called. Timers UPDATE_SOURCE_USERS 600 ms and listener disconnect 2000 ms, both off.
    /// </summary>
    TPCMLmaster(TPCsources* owner, bool debug, TMLsystem* system, uint8_t node);

    /// <summary>Own node 0xC0/0xC1 (field +0x50).</summary>
    uint8_t Node() const { return FNode; }

    /// <summary>Registry "ActiveSourceDefault" (field +0x5c; BeoIpcML sets it after creating the admin).</summary>
    uint8_t ActiveSourceDefault() const { return FActiveSourceDefault; }
    void ActiveSourceDefault(uint8_t value) { FActiveSourceDefault = value; }

    /// <summary>Registry "ActiveSourceDefaultForce" (field +0x5d): link log answer always with ActiveSourceDefault.</summary>
    bool ActiveSourceDefaultForce() const { return FActiveSourceDefaultForce; }
    void ActiveSourceDefaultForce(bool value) { FActiveSourceDefaultForce = value; }

    /// <summary>Managed devices (list +0x58).</summary>
    const std::vector<TPCgenericDevice*>& Devices() const { return devices; }

    /// <summary>Key refused on shutdown (event +0x60, sender = device; TPCsources 0x41deb4c).</summary>
    TEvent<TPCgenericDevice*> OnKeyDenied;

    /// <summary>0x41e17a0 / 0x41e17a8: wait time for UPDATE_SOURCE_USERS in ms (registry "TimeoutUpdSrcUsersMaster").</summary>
    int TimeoutUpdSrcUsers() const { return usuTimer.Interval(); }
    void TimeoutUpdSrcUsers(int value) { usuTimer.Interval(value); }

    /// <summary>0x41e17b4 / 0x41e17bc: wait time when signing off the listeners in ms (registry "TimeoutDisconListenersMaster").</summary>
    int TimeoutDisconListeners() const { return disconnectTimer.Interval(); }
    void TimeoutDisconListeners(int value) { disconnectTimer.Interval(value); }

    /// <summary>VMT +0x54, 0x41dedb0: timer +0x44 on exactly in (1, 6), +0x48 exactly in (2, 7); then base.</summary>
    void SetState(uint8_t state, uint8_t subState) override;

    /// <summary>VMT +0x80, 0x41dedfc (name not confirmed in the original): a managed device has this source.</summary>
    bool Administers(uint8_t source);

    /// <summary>VMT +0x78, 0x41def20 (name not confirmed in the original): add device; it then sends as this master to the listeners.</summary>
    void AddDevice(TPCgenericDevice* device);

    /// <summary>
    /// VMT +0x7c, 0x41def4c (name not confirmed in the original; admin on successful standby): end distributing devices and
    /// report "free" (source status kind 1), deselect all devices.
    /// </summary>
    void StopAll();

    /// <summary>VMT +0x6c, 0x41df774 ("Fake_Link_Connect_Command"): SourceSelect without requester (0xFE) for own devices.</summary>
    void Fake_Link_Connect_Command(uint8_t source);

    /// <summary>VMT +0x74, 0x41e0128 (name not confirmed in the original): standby key to all (link 0x0F) → request 8 AllStandby.</summary>
    void IRprocess(const std::vector<uint8_t>& ir);

    /// <summary>VMT +0x84, 0x41e1770 (name not confirmed in the original): request 9 ShutDown.</summary>
    void Shutdown();

    /// <summary>
    /// VMT +0x88, 0x41e0174 (name not confirmed in the original, "ActivateInternalState"): start request from the stack
    /// (state, requester, trigger, source, extra).
    /// </summary>
    void ActivateInternalState(uint8_t state, uint8_t requester, uint8_t activator, uint8_t source, uint8_t extra);

    /// <summary>VMT +0x58, 0x41e13f8 (name not confirmed in the original): step of the state machine by state.</summary>
    void Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c) override;

    // ---- Telegrams ----

    /// <summary>
    /// 0x41defbc "prTGtrxLINK_CONNECT_STATUS": connection status (0x44) to <paramref name="destination"/>. Type 5 (CONNECTED)
    /// for video sources 26 bytes, otherwise 20; type 7 (DISCONNECTED) 20 bytes; type 9 (REJECTED) 18 bytes with reason
    /// <paramref name="p6"/>. Other type: crash dump and fatal error, then the 20-byte telegram (the original then sends the
    /// reason field).
    /// </summary>
    void SendLinkConnectStatus(uint8_t destination, uint8_t source, uint8_t type, uint8_t p5, uint16_t p6);

    /// <summary>VMT +0x70, 0x41df8ec (name not confirmed in the original): telegrams to this master.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

private:
    // Like Trigger; with trigger 12 (USU Success) the original passes the listener list as P4 (pointer), here list.
    void StateMachineTrigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c, std::vector<int>* list);

    // State 6 (any trigger): remove the requester from the own link log; if it was the only one, end distributing.
    void HardStandbyStep();

    // 0x41e025c "prStateMachineSourceSelect".
    void prStateMachineSourceSelect(uint8_t action, uint8_t p4, uint8_t p5, std::vector<int>* list);

    // Substate 3, trigger 5: P4 = source in the foreign link log, P5 = RecordLock.
    void LinkLogReadyStep(TAudioLinkLogServe* serve, uint8_t source, uint8_t recordLock);

    // Substate 6, trigger 12: listener list from UPDATE_SOURCE_USERS without the masters, plus requester, own link log.
    void UsuSuccessStep(TAudioLinkLogServe* serve, std::vector<int>& list);

    // 0x41e0db0 "prStateMachineSourceUnselect".
    void prStateMachineSourceUnselect(uint8_t action);

    // 0x41e108c "TPCMLmaster.prStateMachineShutdown".
    void prStateMachineShutdown(uint8_t action);

    void OnUsuTimer();
    void OnDisconnectTimer();

    /// <summary>
    /// 0x41dee2c ("fnBOdevToPCdevInst"): managed device of this source. If missing, CrashDump and FatalError; the original
    /// then accesses nil (access violation), the rebuild returns null.
    /// </summary>
    TPCgenericDevice* FindDevice(uint8_t source);

    /// <summary>0x41df290 (name not confirmed in the original): LINK_CONNECT_STATUS to every listener of the own link log.</summary>
    void SendLcsToListeners(uint8_t source, uint8_t type);

    /// <summary>0x41df2e4 (name not confirmed in the original): system status of the device to every listener.</summary>
    void SendPriToListeners(TPCgenericDevice* device);

    /// <summary>
    /// 0x41df33c "prTGtrxDisconnectSource" ("** Transmitting LINK_CONNECT_COMMAND / DISCONNECT_SIGNAL"): sign off the source
    /// at the master of the foreign link log. LINK_CONNECT_COMMAND (0x44, byte 9 = 3) to 0xC1 (mode 2, 3, 7), 0xC0 (4, 5, 6, 8)
    /// or 0x00. NextEvent 2: 20 bytes, 3: 25 bytes with source <paramref name="p"/>; otherwise 19 bytes (as in the original,
    /// then too with checksum at byte 17).
    /// </summary>
    void prTGtrxDisconnectSource(uint8_t source, uint8_t nextEvent, uint8_t p);

    /// <summary>0x41df614 (name not confirmed in the original): answer to the link log query (payload 0x30), without source 12 bytes.</summary>
    void SendLinkLogAnswer(uint8_t destination, uint8_t source);

    static uint8_t At(const std::vector<uint8_t>& d, size_t i);

    TMLsystem* system;                         // +0x40
    TTimer usuTimer;                           // +0x44
    TTimer disconnectTimer;                    // +0x48
    TPCsources* sources;                       // +0x4c
    std::vector<TPCgenericDevice*> devices;    // +0x58
    uint8_t requester = 0;         // +0x51 (0xFE = "fake")
    uint8_t activator = 0;         // +0x52
    uint8_t selectSource = 0;      // +0x53
    uint8_t unselectSource = 0;    // +0x54
    uint8_t extra = 0;             // +0x55
    uint8_t listenerIndex = 0;     // +0x56
    uint8_t FNode = 0;
    uint8_t FActiveSourceDefault = 0;
    bool FActiveSourceDefaultForce = false;
};

/// <summary>
/// Original: unit PCsrc, class TPCSLhandler (method table 0x41dd4a0, parent TMLServerBaseComponentWithState, size 0x60) –
/// the PC as a source for SOURCE_CONNECT_COMMAND to node 0xC2 (Assumption: "Source Link"): N.MUSIC, N.RADIO,
/// navigator. Distributes without its own link log; status goes to the requester.
/// </summary>
class MLSRV_CPP_API TPCSLhandler final : public TMLServerBaseComponentWithState
{
public:
    /// <summary>Destructor 0x41e1820: free the device list (+0x54).</summary>
    void Destroy();

    /// <summary>
    /// VMT +0x68, 0x41e17c8 (Create(AOwner, System)): node 0xC2; PictureFormat and KeepAspectRatio from the registry
    /// (0x41e26ec). No TComponent.Create, no SetDebug. <paramref name="registry"/> is rebuild-specific.
    /// </summary>
    TPCSLhandler(TPCsources* owner, TMLsystem* system, TMLserverSettings& registry);

    /// <summary>Field +0x50, always 0xC2.</summary>
    uint8_t Node() const { return FNode; }

    /// <summary>Registry "PictureFormat" (field +0x40, default 1).</summary>
    int PictureFormat() const { return FPictureFormat; }

    /// <summary>Registry "KeepAspectRatio" (field +0x44, default 1).</summary>
    int KeepAspectRatio() const { return FKeepAspectRatio; }

    /// <summary>Managed devices (list +0x54).</summary>
    const std::vector<TPCgenericDevice*>& Devices() const { return devices; }

    /// <summary>Key refused on shutdown (event +0x58, sender = device; TPCsources 0x41deb4c).</summary>
    TEvent<TPCgenericDevice*> OnKeyDenied;

    /// <summary>
    /// 0x41e26ec (name not confirmed in the original; also TSystem 0x4207d0a): HKCU Software\Bang &amp; Olufsen\BeoLinkMedia
    /// "PictureFormat" and "KeepAspectRatio" (0x41c7db4, missing → write 1).
    /// </summary>
    void ReadScreenSettings();

    /// <summary>VMT +0x84, 0x41e1854 (name not confirmed in the original): a managed device has this source ("Childtest: n").</summary>
    bool Administers(uint8_t source);

    /// <summary>VMT +0x7c, 0x41e1a18 (name not confirmed in the original): add device; it sends as 0xC2 only to the requester.</summary>
    void AddDevice(TPCgenericDevice* device);

    /// <summary>VMT +0x80, 0x41e1acc (name not confirmed in the original): like TPCMLmaster.StopAll.</summary>
    void StopAll();

    /// <summary>0x41e1b28 (name not confirmed in the original): SOURCE_CONNECT_STATUS (0x6C, byte 9 = 8), 13 bytes.</summary>
    static std::vector<uint8_t> SourceConnectStatusTelegram(uint8_t destination, uint8_t source, uint8_t p);

    /// <summary>0x41e1b9c (name not confirmed in the original): SOURCE_CONNECT_STATUS with signal type, 14 bytes (P2, P3 unused).</summary>
    static std::vector<uint8_t> SourceConnectStatusTelegram(uint8_t destination, uint8_t source, uint8_t p1, uint8_t p4);

    /// <summary>0x41e2160 (name not confirmed in the original): source of the first distributing own device, otherwise 0.</summary>
    uint8_t SourceOfDistributing();

    /// <summary>
    /// 0x41e24ec (name not confirmed in the original): picture format for the code of the connect telegram (byte 17) and
    /// PictureFormat; Keep = KeepAspectRatio.
    /// </summary>
    void ScreenFormat(uint8_t code, uint8_t& format, uint8_t& keep);

    /// <summary>VMT +0x6c, 0x41e1c14 (name not confirmed in the original): standby to all, STANDBY to 0xC2, SOURCE_CONNECT_COMMAND.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>VMT +0x70, 0x41e2118 (name not confirmed in the original): standby key to all → request 8 AllStandby.</summary>
    void IRprocess(const std::vector<uint8_t>& ir);

    /// <summary>VMT +0x74, 0x41e21d0 (name not confirmed in the original): start request from the stack.</summary>
    void ActivateInternalState(uint8_t state);

    /// <summary>VMT +0x78, 0x41e21a0 (name not confirmed in the original): request 9 ShutDown.</summary>
    void Shutdown();

    /// <summary>
    /// VMT +0x58, 0x41e2244 ("TPCSLhandler.prStateMachineTrigger"): states 8 and 9 – with key report the end to the
    /// requester (with "TXStandbyOnClose") and end distributing.
    /// </summary>
    void Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c) override;

private:
    /// <summary>0x41e190c ("fnBOdevToPCdevInst"): managed device; if missing, FatalError and null (original: access violation).</summary>
    TPCgenericDevice* FindDevice(uint8_t source);

    /// <summary>
    /// 0x41e1a44 (name not confirmed in the original): standby message (0x10, byte 9 = 5) to the requester, only with registry
    /// "TXStandbyOnClose" = 1 (0x41e2770, default 0).
    /// </summary>
    void SendStandbyOnClose(uint8_t destination, uint8_t source);

    static uint8_t At(const std::vector<uint8_t>& d, size_t i);

    TMLsystem* system;                         // +0x48
    TPCsources* sources;                       // +0x4c
    TMLserverSettings& registry;
    std::vector<TPCgenericDevice*> devices;    // +0x54
    uint8_t FNode = 0;
    int FPictureFormat = 0;
    int FKeepAspectRatio = 0;
};

/// <summary>
/// Original: unit PCsrc, class TPCsources (method table 0x41dd298, parent TMLServerBaseComponentWithState, size 0xBC) –
/// creates the PC devices and, depending on SystemConfiguration, the distributors TPCMLmaster (audio master 0xC1, video
/// master 0xC0) and TPCSLhandler (0xC2), distributes telegrams and IR to them, executes their requests from the state
/// stack and reports the devices' events (sender = device) to the admin. Names not confirmed in the original, except
/// ShutdownDistributingDevice ("TPCsources.ShutdownDistributingDevice called") and prLocallySelectedChange.
/// </summary>
class MLSRV_CPP_API TPCsources final : public TMLServerBaseComponentWithState
{
public:
    /// <summary>
    /// Destructor 0x41ddea0: free SLhandler (+0x90), VideoMaster (+0x8c), AudioMaster (+0x88), the devices +0xa8 … +0x94 and
    /// the device list (+0x48). The devices +0xac … +0xb8 are not freed in the original.
    /// </summary>
    void Destroy();

    /// <summary>
    /// VMT +0x68, 0x41dd55c (Create(AOwner, Debug, System, MitTV, MitSL)); the admin passes Debug (+0x24), MLsystem,
    /// LocalTVavailable and InternetSwitch. Owner omitted (the admin owns the object); <paramref name="registry"/> is
    /// rebuild-specific (registry access of the devices and of TPCSLhandler).
    /// </summary>
    TPCsources(bool debug, TMLsystem* system, bool localTvAvailable, bool withSl, TMLserverSettings& registry);
    ~TPCsources() override;

    /// <summary>Field +0x44 MitSL (interface group system: TSystem.Connected reads it for Option[2]).</summary>
    bool WithSl() const { return withSl; }

    // ---- Devices and distributors (fields +0x88 … +0xb8, names not confirmed in the original) ----

    /// <summary>TPCMLmaster for the audio master 0xC1 (field +0x88).</summary>
    TPCMLmaster* AudioMaster() { return FAudioMaster.get(); }

    /// <summary>TPCMLmaster for the video master 0xC0 (field +0x8c).</summary>
    TPCMLmaster* VideoMaster() { return FVideoMaster.get(); }

    /// <summary>TPCSLhandler for 0xC2 (field +0x90).</summary>
    TPCSLhandler* SLhandler() { return FSLhandler.get(); }

    TPCsoundDevice& Sound() { return *FSound; }                 // +0x94

    TPCcdDevice& Cd() { return *FCd; }                          // +0x98

    TPCtvDevice* Tv() { return FTv.get(); }                     // +0x9c

    TPCmusicDevice& Music() { return *FMusic; }                 // +0xa0

    TPCradioDevice& Radio() { return *FRadio; }                 // +0xa4

    TPCdvdDevice* Dvd() { return FDvd.get(); }                  // +0xa8

    TPCnavigatorDevice* Navigator() { return FNavigator.get(); } // +0xac

    TPCPhotoDevice& Photo() { return *FPhoto; }                 // +0xb0

    TPCWebDevice& Web() { return *FWeb; }                       // +0xb4

    TPCVideoDevice& Video() { return *FVideo; }                 // +0xb8

    /// <summary>All devices in the original's order (list +0x48).</summary>
    const std::vector<TPCgenericDevice*>& Devices() const { return devices; }

    // ---- Events (names not confirmed in the original) ----

    /// <summary>Device selected/deselected or distributing changed (event +0x50; admin 0x42120ac).</summary>
    TEvent<TPCgenericDevice*> OnDeviceChange;

    /// <summary>Forwarding of device event +0xa0 (event +0x58; admin 0x42125b0 MuteByMaster).</summary>
    TEvent<TPCgenericDevice*, bool> OnSelect;

    /// <summary>Forwarding of device event +0xa8 (event +0x60; admin 0x42125d4, with TPLmsgCtr 0x420e3a8).</summary>
    TEvent<TPCgenericDevice*> OnDeactivatedByStandby;

    /// <summary>Forwarding of device event +0x80 (event +0x68; TSystem 0x4209b50).</summary>
    TEvent<TPCgenericDevice*> OnReselect;

    /// <summary>ReactivateFromML: device event +0x88, TPCMLmaster, TPCSLhandler (event +0x70; TSystem 0x4209b48).</summary>
    TEvent<TPCgenericDevice*> OnReactivateFromML;

    /// <summary>Key refused on shutdown (event +0x78, from TPCMLmaster +0x60 / TPCSLhandler +0x58; admin 0x42126a4).</summary>
    TEvent<TPCgenericDevice*> OnKeyDenied;

    /// <summary>After event +0x50 (event +0x80; TPLmsgCtr 0x420e394).</summary>
    TEvent<TPCgenericDevice*> OnAfterDeviceChange;

    // ---- State ----

    /// <summary>VMT +0x5c, 0x41ddf80: reset the busy distributor.</summary>
    void ResetState() override;

    /// <summary>VMT +0x60, 0x41ddf90: a distributor is busy.</summary>
    bool IsBusy() override;

    /// <summary>0x41ddfa4 (name not confirmed in the original): first busy one of audio master, video master, SL, otherwise null.</summary>
    TMLServerBaseComponentWithState* BusyHandler();

    /// <summary>0x41de008 (name not confirmed in the original): state of the busy distributor, otherwise 0 (admin 0x4211026).</summary>
    uint8_t BusyState();

    /// <summary>VMT +0x64, 0x41debf0: execute request for TPCMLmaster (+0x88) or TPCSLhandler (+0x74).</summary>
    void ActivateParentState(const TStateRecord& record) override;

    // ---- Queries ----

    /// <summary>0x41de074 (name not confirmed in the original): a device is distributing.</summary>
    bool AnyDistributing() const;

    /// <summary>0x41de0a8 (name not confirmed in the original): a device is locally selected.</summary>
    bool AnyLocallySelected() const;

    /// <summary>0x41de0dc (name not confirmed in the original): source of the first locally selected device, otherwise 0.</summary>
    uint8_t SourceOfLocallySelected();

    /// <summary>0x41de11c (name not confirmed in the original): source of the first distributing device, otherwise 0.</summary>
    uint8_t SourceOfDistributing();

    /// <summary>VMT +0x7c, 0x41deb60 (name not confirmed in the original): first device with this name (CompareStr), otherwise null.</summary>
    TPCgenericDevice* FindByName(const std::string& name);

    /// <summary>VMT +0x80, 0x41debac (name not confirmed in the original): first device with this source, otherwise null.</summary>
    TPCgenericDevice* FindBySource(uint8_t source);

    // ---- Telegrams and IR ----

    /// <summary>0x41de15c (name not confirmed in the original): STANDBY(SIGNAL_TERMINATED) (0x10, byte 9 = 4) to a listener.</summary>
    void SendStandbyTerminated(uint8_t destination, uint8_t sender, uint8_t source);

    /// <summary>
    /// VMT +0x6c, 0x41de1cc (name not confirmed in the original): "standby to all" (0x80, 0x11, byte 9 = 1) deselects all
    /// devices; then SL, audio master, video master and every device.
    /// </summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>
    /// VMT +0x70, 0x41de2c8 (name not confirmed in the original): standby key to all (link 0x0F) deselects all devices;
    /// then SL, audio master, video master and every device (the devices set <paramref name="handled"/>).
    /// </summary>
    void IRprocess(const std::vector<uint8_t>& ir, bool& handled);

    /// <summary>
    /// VMT +0x74, 0x41de370 (name not confirmed in the original; admin on stop and reset/removal of the box): deselect all
    /// devices, shut down SL and both masters (request 9 ShutDown).
    /// </summary>
    void AllStandby();

    /// <summary>
    /// VMT +0x78, 0x41de3d0 ("TPCsources.ShutdownDistributingDevice called"): end distributing of the device with this
    /// source via the responsible master or SL (request 9 ShutDown).
    /// </summary>
    void ShutdownDistributingDevice(uint8_t source);

    /// <summary>
    /// 0x41c9938 (unit not determined, name not confirmed in the original): ML source name for messages, e.g. "A_CD1 ", otherwise " ".
    /// </summary>
    static std::string SourceName(uint8_t source);

private:
    // C# internal: used by TPCMLmaster and TPCSLhandler.
    friend class TPCMLmaster;
    friend class TPCSLhandler;

    static uint8_t At(const std::vector<uint8_t>& d, size_t i);

    static uint8_t Sum(const std::vector<uint8_t>& t, size_t count);

    /// <summary>Event +0x70 has a receiver (in the original "method pointer assigned"). Rebuild-specific.</summary>
    bool HasReactivateFromML() const { return static_cast<bool>(OnReactivateFromML); }

    void DoReactivateFromML(TPCgenericDevice* device) { OnReactivateFromML(device); }

    void DoKeyDenied(TPCgenericDevice* device) { OnKeyDenied(device); }

    // CD with SystemConfiguration 4–8: source 0x8E, key 0x7A.
    void ChangeCd();

    static void AddTo(TPCMLmaster* master, TPCgenericDevice* device);
    static void AddTo(TPCSLhandler* handler, TPCgenericDevice* device);

    template <class T>
    std::unique_ptr<T> Add(std::unique_ptr<T> device)
    {
        devices.push_back(device.get());
        return device;
    }

    // 0x41de75c: if the device is now distributing, other locally selected devices are deselected and this one is locally
    // selected (not for the navigator; N.RADIO, N.MUSIC and PHOTO stay). Then +0x50 and +0x80.
    void OnDistributingChange(TPCgenericDevice* device);

    // 0x41de890 "TPCsources.prLocallySelectedChange-KLU": if a device is locally selected, all others are deselected.
    // If another one is distributing (not the navigator), distribution is switched over via the master of the new device
    // (request SourceSelect) or ended (except N.MUSIC/N.RADIO among each other). Then +0x50 and +0x80.
    void prLocallySelectedChange(TPCgenericDevice* device);

    TMLsystem* system;                         // +0x40
    bool withSl;                               // +0x44
    std::vector<TPCgenericDevice*> devices;    // +0x48

    // C++ port: the devices are owned here and declared before the distributors, so the distributors (which hold
    // non-owning device pointers) are destroyed first.
    std::unique_ptr<TPCsoundDevice> FSound;
    std::unique_ptr<TPCcdDevice> FCd;
    std::unique_ptr<TPCtvDevice> FTv;
    std::unique_ptr<TPCmusicDevice> FMusic;
    std::unique_ptr<TPCradioDevice> FRadio;
    std::unique_ptr<TPCdvdDevice> FDvd;
    std::unique_ptr<TPCnavigatorDevice> FNavigator;
    std::unique_ptr<TPCPhotoDevice> FPhoto;
    std::unique_ptr<TPCWebDevice> FWeb;
    std::unique_ptr<TPCVideoDevice> FVideo;
    std::unique_ptr<TPCMLmaster> FAudioMaster;
    std::unique_ptr<TPCMLmaster> FVideoMaster;
    std::unique_ptr<TPCSLhandler> FSLhandler;
};

} // namespace mlsrv
