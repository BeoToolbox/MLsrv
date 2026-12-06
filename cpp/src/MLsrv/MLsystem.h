// C++ port of MLsystem.cs.
// Original: unit MLsystem. All methods run in the box thread of the host (TMLserverControl in MLsrvControl); none of them waits. Sequences
// run via the state stack (TMLserverStateStack), responses arrive via TGprocess, wait times via TTimer.
// As in the original, telegrams are handed to the box with checksum and trailing 00 (each sender computes them).
// Received telegrams (tg) count from the destination byte, without checksum. Length checks when reading are
// rebuild-specific: the original reads without checking (even beyond the end); the result there is then random.
#pragma once

#include "ExtCtrls.h"
#include "HWpstOfc.h"
#include "MLsrvBas.h"
#include "MLsrvSSK.h"
#include "MLsrvTyp.h"
#include "usbdvtp.h"

#include <ctime>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mlsrv {

class TMasterExist;
class TMLserverSettings;
class TAudioLinkLog;
class TFunctionKey;
class TStandby;
class TAutoClock;
class TMasterExistQuery;

/// <summary>
/// Original: unit MLsystem, class TMLsystem (method table 0x41d1194, parent class TComponent) – the PC as a node
/// on the Master Link: services master query, LinkLog, bus key, Standby, clock and the dependencies on
/// SystemConfiguration (sender, receive addresses, sub-objects, option of the box).
/// </summary>
class MLSRV_CPP_API TMLsystem final : public TObject
{
public:
    /// <summary>
    /// Destructor 0x41d1e74: free FunctionKey (+0x40), AudioLinkLog (+0x3c), MasterExist (+0x38) and AutoClock (+0x48); the
    /// inherited TComponent.Destroy then frees the owned Standby (+0x44, created with Owner = self at 0x41d1d7f). C++ port:
    /// the Delphi destructor body; the memory is released by the owner.
    /// </summary>
    void Destroy();

    /// <summary>+0x30, 0x41d1c9c (Owner dropped; the Admin owns the object).</summary>
    /// <param name="standbyDebug">Debug output of TStandby.</param>
    /// <param name="systemConfiguration">Registry "SystemConfiguration", 1–8.</param>
    /// <param name="disablePCNavigator">Registry "DisablePCNavigator" (field +0x27).</param>
    /// <param name="fKeyBox">Bus key via the USB object Key of the box (otherwise ML lock manager); without USB always off.</param>
    /// <param name="registry">Rebuild-specific: the Registry values; TMasterExist (0x41d20dc) and TMLgenericDevice
    /// (0x41d6e28) read "InternetSwitch" from it (0x41c7db4) as the original reads the Registry.</param>
    TMLsystem(bool standbyDebug, THWpostOffice* postOffice, TMLserverStateStack* stateStack, int systemConfiguration,
        bool disablePCNavigator, bool fKeyBox, TMLserverSettings& registry);
    ~TMLsystem() override;

    /// <summary>Field +0x24: Registry "SystemConfiguration" (1 PC is AM and VM, 2 PC is VM, 3/7 ordinary node, 4/5/6/8 PC is AM).</summary>
    uint8_t SystemConfiguration() const { return FSystemConfiguration; }

    /// <summary>Field +0x25, set by the Admin (Registry "LocalTVavailable").</summary>
    bool LocalTVavailable() const { return FLocalTVavailable; }
    void LocalTVavailable(bool value) { FLocalTVavailable = value; }

    /// <summary>Field +0x26, set by the Admin (Registry "ForceType2connections").</summary>
    bool ForceType2connections() const { return FForceType2connections; }
    void ForceType2connections(bool value) { FForceType2connections = value; }

    /// <summary>Field +0x27.</summary>
    bool DisablePCNavigator() const { return FDisablePCNavigator; }

    /// <summary>Event +0x28 (sender), fired by CrashDump; Admin: 0x4211e48.</summary>
    TEvent<TObject*> OnCrashDump;

    /// <summary>Field +0x30 (name confirmed in the original: "TMLsystem.PostOffice").</summary>
    THWpostOffice& PostOffice() { return *FPostOffice; }

    /// <summary>Field +0x34.</summary>
    TMLserverStateStack& StateStack() { return *FStateStack; }

    /// <summary>Field +0x38.</summary>
    TMasterExist& MasterExist() { return *FMasterExist; }

    /// <summary>Field +0x3c.</summary>
    TAudioLinkLog& AudioLinkLog() { return *FAudioLinkLog; }

    /// <summary>Field +0x40.</summary>
    TFunctionKey& FunctionKey() { return *FFunctionKey; }

    /// <summary>Field +0x44.</summary>
    TStandby& Standby() { return *FStandby; }

    /// <summary>Field +0x48, only for SystemConfiguration 1, 4, 5, 6, 8.</summary>
    TAutoClock* AutoClock() { return FAutoClock.get(); }

    /// <summary>
    /// Own node address (0x41d1eec, name not confirmed in the original): PostOffice.GetNodeAddress (0x41cce04), with USB
    /// the one last reported by the box (USB proxy +0x50, 0xFF unknown), otherwise LastLegalAdr (PostOffice +0x22).
    /// </summary>
    uint8_t Node() { return FPostOffice->GetNodeAddress(); }

    /// <summary>+0x34, 0x41d1ef8: telegram in fixed order to key, LinkLog, master query, clock.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x38, 0x41d1f6c (name not confirmed in the original): IR code (4 bytes) to Standby.</summary>
    void IRprocess(const std::vector<uint8_t>& ir);

    /// <summary>
    /// +0x3c, 0x41d1f84 (name not confirmed in the original): is a telegram to <paramref name="adr"/> meant for this PC?
    /// ALL (0x80) and ALL_SOURCE_USERS (0x83) only if allowed; otherwise according to SystemConfiguration.
    /// </summary>
    bool AcceptAddr(uint8_t adr, bool allowAll, bool allowAllSourceUsers);

    /// <summary>
    /// +0x40, 0x41d2040 (name not confirmed in the original): IR_SIMUL_LOW (payload 0x20) from V_PC1 (0x47) to
    /// <paramref name="destination"/>; bit 7 in byte 11 with <paramref name="flag"/>.
    /// </summary>
    void SendIRsimul(uint8_t destination, uint8_t source, uint8_t code, uint8_t x, bool flag);

    /// <summary>+0x44, 0x41d2020 (name from "WARNING: "): to PostOffice.Warning.</summary>
    void Warning(TObject* sender, int code, const std::string& text);

    /// <summary>+0x48, 0x41d20c8 (name from "Calling CrashDump").</summary>
    void CrashDump();

    /// <summary>
    /// 0x41d1ed0 (name not confirmed in the original): SystemConfiguration 1 or 6 and no OptionsProgramming. Callers
    /// in the IPC units, e.g. whether "ShutDown" goes to "Video".
    /// </summary>
    bool IsConf1or6WithoutOptionsProgramming();

private:
    // C# internal: used by the other classes of MLsrv.
    friend class TMLgenericDevice;
    friend class TMLlistenInDevice;
    friend class TMLserverAdmin;
    friend class TMasterExist;
    friend class TMasterExistQuery;
    friend class TMasterExistServe;
    friend class TMasterExistSL;
    friend class TFunctionKey;
    friend class TAudioLinkLogQuery;
    friend class TAudioLinkLogServe;
    friend class TStandby;
    friend class TAutoClock;
    friend class TPCgenericDevice;
    friend class TPCsources;
    friend class TPCMLmaster;
    friend class TPCSLhandler;

    /// <summary>
    /// 0x41c95cc (unit not determined, name not confirmed in the original): the original shows "A FATAL ERROR OCCURED …" with
    /// class name and text and on "Yes" terminates the program. Not possible without a UI: the text goes to the
    /// debug output and execution continues as with "No".
    /// </summary>
    static void FatalError(TObject* obj, const std::string& text);

    // ---- Sending via the post office (THWpostOffice +0x18 Transmit) ----

    void Box(UsbObject obj, std::initializer_list<uint8_t> data = {});

    /// <summary>Send ML telegram: PostOffice.Transmit(WR, ML) (THWpostOffice +0x18). Name not confirmed in the original.</summary>
    void SendMl(const std::vector<uint8_t>& telegram);

    void Send(const TBLActiveTG& telegram);

    uint8_t FSystemConfiguration = 0;
    bool FLocalTVavailable = false;
    bool FForceType2connections = false;
    bool FDisablePCNavigator = false;
    // Rebuild-specific: Registry values for TMasterExist and TMLgenericDevice (C# internal).
    friend class TMasterExist;
    friend class TMLgenericDevice;
    TMLserverSettings& registry;
    THWpostOffice* FPostOffice;
    TMLserverStateStack* FStateStack;
    std::unique_ptr<TMasterExist> FMasterExist;
    std::unique_ptr<TAudioLinkLog> FAudioLinkLog;
    std::unique_ptr<TFunctionKey> FFunctionKey;
    std::unique_ptr<TStandby> FStandby;
    std::unique_ptr<TAutoClock> FAutoClock;
};

/// <summary>
/// Original: unit MLsystem, class TUserMasterExistQuery (method table 0x41d1360, parent TMLServerBaseComponent) –
/// master query for IPC requesters (TSystem) with their own query objects (always 1000 ms).
/// </summary>
class MLSRV_CPP_API TUserMasterExistQuery final : public TMLServerBaseComponent
{
    friend class TMasterExist;

    /// <summary>+0x58, 0x41d517c.</summary>
    explicit TUserMasterExistQuery(TMLsystem* system);

public:
    /// <summary>Destructor 0x41d5204: free queryAM (+0x34) and queryVM (+0x38), dispose the records of list +0x3c and free it.</summary>
    void Destroy();

    ~TUserMasterExistQuery() override;

    /// <summary>Result (event +0x40: sender, address, exists, requester); TSystem: 0x4208e94.</summary>
    TEvent<TObject*, uint8_t, bool, TObject*> OnResult;

    /// <summary>+0x3c, 0x41d5348.</summary>
    void AMexist(bool exists) override;

    /// <summary>+0x40, 0x41d5354.</summary>
    void VMexist(bool exists) override;

    /// <summary>+0x54, 0x41d52d0: report the result to every requester of this address and remove it.</summary>
    void Result(uint8_t address, bool exists);

    /// <summary>+0x5c, 0x41d5280.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x60, 0x41d5360: register requester and ask 0xC1 or otherwise 0xC0.</summary>
    void Query(uint8_t address, TObject* requester);

private:
    std::unique_ptr<TMasterExistQuery> queryAM;            // +0x34
    std::unique_ptr<TMasterExistQuery> queryVM;            // +0x38
    std::vector<std::pair<TObject*, uint8_t>> records;     // +0x3c (Requester, Address)
};

/// <summary>
/// Original: unit MLsystem, class TMasterExistQuery (method table 0x41d1458) – asks whether the audio master
/// (0xC1) or video master (0xC0) exists. Response or timeout goes to all waiting requesters
/// (AMexist/VMexist).
/// </summary>
class MLSRV_CPP_API TMasterExistQuery final : public TObject
{
    friend class TMasterExist;
    friend class TUserMasterExistQuery;

    /// <summary>+0x30, 0x41d2574.</summary>
    TMasterExistQuery(TMLsystem* system, uint8_t destination);

public:
    /// <summary>Destructor 0x41d2608: free the timer (+0x28) and the requester list (+0x2c).</summary>
    void Destroy();


    /// <summary>Queried master (field +0x30).</summary>
    uint8_t Destination() const { return FDestination; }

    /// <summary>Wait time in ms (0x41d28d0 / 0x41d28d8; Registry "TimeoutResponseMEQ").</summary>
    int Timeout() const { return timer.Interval(); }
    void Timeout(int value) { timer.Interval(value); }

    /// <summary>+0x34, 0x41d27cc: response (status 0x14, payload 0x04, byte 9 = 4) of the queried master.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x38, 0x41d279c: register requester (even twice) and send the query again.</summary>
    void Query(TMLServerBaseComponent* requester);

private:
    // 0x41d2648 (name not confirmed in the original): query; sender for SystemConfiguration 1, 3, 7 the own node, for 2
    // 0xC0, otherwise 0xC1; bytes 10 and 11 according to SystemConfiguration.
    void SendQuery();
    void OnTimer();
    void AnswerAll(bool exists);

    TMLsystem* system;                                 // +0x24
    TTimer timer;                                      // +0x28
    std::vector<TMLServerBaseComponent*> requesters;   // +0x2c
    uint8_t FDestination;
};

/// <summary>
/// Original: unit MLsystem, class TMasterExistServe (method table 0x41d1520) – answers master queries
/// when the PC itself is master (SystemConfiguration 1, 2, 4, 5, 6, 8).
/// </summary>
class MLSRV_CPP_API TMasterExistServe final : public TObject
{
    friend class TMasterExist;

    /// <summary>0x41d28e4.</summary>
    explicit TMasterExistServe(TMLsystem* system) : system(system) {}

public:
    /// <summary>Destructor 0x41d296c: only the inherited TComponent.Destroy.</summary>
    void Destroy();

    /// <summary>+0x34, 0x41d2b34.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

private:
    // 0x41d29bc (name not confirmed in the original): response as AM 01 01 (01 for Conf 4/5/6/8), otherwise 02 01 01.
    void SendAnswer(uint8_t destination, uint8_t sender);

    TMLsystem* system; // +0x24
};

/// <summary>
/// Original: unit MLsystem, class TMasterExistSL (method table 0x41d15e4) – answers node 0xC2 on payload
/// 0x96 and evaluates the PRODUCT_INFO response of the video master. Meaning of 0xC2 and 0x96 not confirmed.
/// </summary>
class MLSRV_CPP_API TMasterExistSL final : public TObject
{
    friend class TMasterExist;

    /// <summary>0x41d2928.</summary>
    explicit TMasterExistSL(TMLsystem* system) : system(system) {}

public:
    /// <summary>Destructor 0x41d2994: only the inherited TComponent.Destroy.</summary>
    void Destroy();


    /// <summary>+0x34, 0x41d2bd4.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>0x41d2a50. Name not confirmed in the original.</summary>
    static std::vector<uint8_t> Answer96aTelegram(uint8_t destination, uint8_t sender);

    /// <summary>0x41d2abc. Name not confirmed in the original.</summary>
    static std::vector<uint8_t> Answer96bTelegram(uint8_t destination, uint8_t sender);

private:
    static constexpr uint8_t C2 = 0xC2;

    TMLsystem* system; // +0x24
};

/// <summary>
/// Original: unit MLsystem, class TMasterExist (method table 0x41d125c) – holds the master queries and the
/// answering parts; which exist depends on SystemConfiguration. Plus PRODUCT_INFO (screen on the PC).
/// </summary>
class MLSRV_CPP_API TMasterExist final : public TObject
{
    friend class TMLsystem;
    friend class TMasterExistSL;

    /// <summary>+0x30, 0x41d20dc.</summary>
    explicit TMasterExist(TMLsystem* system);

public:
    /// <summary>
    /// Destructor 0x41d2364: free UserMasterExistQuery (+0x40), QueryAM (+0x38), QueryVM (+0x3c), Serve (+0x44) and the
    /// timer (+0x28); the inherited TComponent.Destroy then frees the owned SL (+0x48, Owner = self at 0x41d21bd).
    /// </summary>
    void Destroy();

    ~TMasterExist() override;

    /// <summary>Query to the audio master 0xC1 (field +0x38).</summary>
    TMasterExistQuery* QueryAM() { return FQueryAM.get(); }

    /// <summary>Query to the video master 0xC0 (field +0x3c).</summary>
    TMasterExistQuery* QueryVM() { return FQueryVM.get(); }

    /// <summary>Field +0x40, always.</summary>
    TUserMasterExistQuery& UserMasterExistQuery() { return *FUserMasterExistQuery; }

    /// <summary>Field +0x44.</summary>
    TMasterExistServe* Serve() { return FServe.get(); }

    /// <summary>Field +0x48.</summary>
    TMasterExistSL* SL() { return FSL.get(); }

    /// <summary>Screen on the PC: 1 = present, 0xFF = no response (event +0x30, sender, value; TSystem: 0x420afd0).</summary>
    TEvent<TObject*, uint8_t> OnPCscreenExist;

    /// <summary>+0x34, 0x41d23cc.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>0x41d247c (name from the debug text "PRODUCT_INFO_COMMAND"): request to the video master, timer on.</summary>
    void SendProductInfo();

private:
    /// <summary>Wait time of the PRODUCT_INFO query (field +0x28).</summary>
    TTimer& ProductInfoTimer() { return timer; }

    void DoPCscreenExist(TObject* sender, uint8_t value);

    void OnTimer();

    TMLsystem* system; // +0x24
    TTimer timer;      // +0x28
    std::unique_ptr<TMasterExistQuery> FQueryAM;
    std::unique_ptr<TMasterExistQuery> FQueryVM;
    std::unique_ptr<TUserMasterExistQuery> FUserMasterExistQuery;
    std::unique_ptr<TMasterExistServe> FServe;
    std::unique_ptr<TMasterExistSL> FSL;
};

/// <summary>
/// Original: unit MLsystem, class TFunctionKey (method table 0x41d16a4; debug texts "TFunctionKey.ReleaseKey",
/// "TFunctionKey.KeyResponse") – the bus key. With the box via the USB object Key (request RD/Key, return WR/Key 01),
/// without the box via the ML lock manager (payload 0x5C). Local applicants wait in a list; they
/// get the result via KeyGranted/KeyDenied.
/// </summary>
class MLSRV_CPP_API TFunctionKey final : public TObject
{
    friend class TMLsystem;

    /// <summary>+0x30, 0x41d2d18.</summary>
    TFunctionKey(TMLsystem* system, bool box);

public:
    /// <summary>Destructor 0x41d2e04: free the retry timer (+0x40), the response timer (+0x3c) and the applicant list (+0x38).</summary>
    void Destroy();

    ~TFunctionKey() override;

    /// <summary>Key via the USB object Key of the box (field +0x30).</summary>
    bool Box() const { return FBox; }

    /// <summary>The key is held by the PC (field +0x31).</summary>
    bool KeyAtPC() const { return FKeyAtPC; }

    /// <summary>Current local owner (field +0x34).</summary>
    TMLServerBaseComponent* LocalKeyOwner() const { return FLocalKeyOwner; }

    /// <summary>Event +0x28 (sender).</summary>
    TEvent<TObject*> OnChange;

    /// <summary>
    /// Wait time in ms (0x41d3a58 / 0x41d3a74; Registry "TimeoutResponseKey"): only effective with USB, otherwise always 5000.
    /// </summary>
    int Timeout();
    void Timeout(int value);

    /// <summary>+0x34, 0x41d2e50: only without box: KEY_TRANSFER to us and foreign requests while the key is here.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x38, 0x41d2fec: request the key for <paramref name="applicant"/>; response via KeyGranted/KeyDenied.</summary>
    void RequestKey(TMLServerBaseComponent* applicant);

    /// <summary>
    /// +0x3c, 0x41d313c: return the key. If another local applicant is waiting, it gets it directly (without
    /// telegram); otherwise it goes back to the box (WR/Key 01). Without box it stays here until a foreign request.
    /// </summary>
    void ReleaseKey(TMLServerBaseComponent* applicant);

    /// <summary>
    /// 0x41d3660 (name from "TFunctionKey.KeyResponse"): response of the box to RD/Key (PostOffice event +0x70) or
    /// timeout. Granted: the first applicant becomes owner (KeyGranted). Refused: only the first applicant
    /// gets KeyDenied.
    /// </summary>
    void KeyResponse(TObject* sender, bool granted);

private:
    void OnResponseTimer();
    void OnRetryTimer();
    void SendLockCmd(uint8_t destination, uint8_t type, uint8_t sub);
    void SendLockStatus(uint8_t destination, bool granted);
    void DoOnChange();

    TMLsystem* system;                                  // +0x24
    std::vector<TMLServerBaseComponent*> applicants;    // +0x38
    TTimer responseTimer;                               // +0x3c
    std::unique_ptr<TTimer> retryTimer;                 // +0x40
    int noSendCount = 0;                                // +0x44, never found set in the original
    bool FBox;
    bool FKeyAtPC = false;
    TMLServerBaseComponent* FLocalKeyOwner = nullptr;
};

/// <summary>
/// Original: unit MLsystem, class TAudioLinkLogQuery (method table 0x41d1824) – asks a master for its
/// LinkLog (payload 0x08); response LinkLogReady(sender, source, RecordLock) or LinkLogFail.
/// </summary>
class MLSRV_CPP_API TAudioLinkLogQuery final : public TObject
{
    friend class TAudioLinkLog;

    /// <summary>+0x30, 0x41d3c14.</summary>
    explicit TAudioLinkLogQuery(TMLsystem* system);

public:
    /// <summary>Destructor 0x41d3cac: free the timer (+0x28) and the requester list (+0x30).</summary>
    void Destroy();


    /// <summary>Destination of the running request (field +0x2c).</summary>
    uint8_t Destination() const { return FDestination; }

    /// <summary>Reported source (field +0x2d).</summary>
    uint8_t Source() const { return FSource; }

    /// <summary>Reported RecordLock (field +0x2e).</summary>
    bool RecordLock() const { return FRecordLock; }

    /// <summary>Wait time in ms (0x41d3fa8 / 0x41d3fb0; Registry "TimeoutResponseLogQuery").</summary>
    int Timeout() const { return timer.Interval(); }
    void Timeout(int value) { timer.Interval(value); }

    /// <summary>+0x34, 0x41d3d7c: response (status 0x14, payload 0x08) from 0xC0/0xC1; byte 9: 4 empty, 5 part, 6 last part.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x38, 0x41d3cec: register requester; if no request is running, ask <paramref name="destination"/>.</summary>
    void RequestLinkLog(TMLServerBaseComponent* requester, uint8_t destination);

    /// <summary>
    /// Request (0x41d3ee8, name not confirmed in the original): sender 2 → 0xC0, 3/7 → own node, 4/5/6/8 → 0xC1.
    /// For Conf 1 the sender is not set in the original (there is no request there); here own node.
    /// </summary>
    static std::vector<uint8_t> QueryTelegram(uint8_t destination, uint8_t node, int systemConfiguration);

private:
    void OnTimer();
    void AnswerAll(uint8_t sender);

    TMLsystem* system;                                 // +0x24
    TTimer timer;                                      // +0x28
    std::vector<TMLServerBaseComponent*> requesters;   // +0x30
    uint8_t FDestination = 0;
    uint8_t FSource = 0;
    bool FRecordLock = false;
};

/// <summary>
/// Original: unit MLsystem, class TAudioLinkLogServe (method table 0x41d18f0) – answers LinkLog requests
/// when the PC is master: active source, RecordLock and listeners.
/// </summary>
class MLSRV_CPP_API TAudioLinkLogServe final : public TObject
{
    friend class TAudioLinkLog;

    /// <summary>+0x30, 0x41d3fbc.</summary>
    explicit TAudioLinkLogServe(TMLsystem* system) : system(system) {}

public:
    /// <summary>Destructor 0x41d400c: free the listener list (+0x2c).</summary>
    void Destroy();


    /// <summary>Field +0x28.</summary>
    bool Active() const { return FActive; }

    /// <summary>Field +0x29.</summary>
    uint8_t Source() const { return FSource; }

    /// <summary>Field +0x2a.</summary>
    bool RecordLock() const { return FRecordLock; }

    /// <summary>Listeners as node addresses (field +0x2c).</summary>
    const std::vector<int>& Listeners() const { return listeners; }

    /// <summary>Field +0x30.</summary>
    bool Suspended() const { return FSuspended; }

    /// <summary>Event +0x38 (sender).</summary>
    TEvent<TObject*> OnChange;

    /// <summary>+0x34, 0x41d4758: answer a request (type 0x0B, payload 0x08, byte 9 = 1) to us.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x38, 0x41d4118. C++ port: null for <paramref name="newListeners"/> as in C#.</summary>
    void Activate(uint8_t source, bool recordLock, const std::vector<int>* newListeners);

    /// <summary>+0x3c, 0x41d41b8: with <paramref name="destination"/> ≠ 0 sign off the listeners first.</summary>
    void Deactivate(uint8_t destination, uint8_t sender);

    /// <summary>+0x40, 0x41d4268.</summary>
    void Unsuspend(uint8_t source);

    /// <summary>+0x44, 0x41d41e8.</summary>
    void AddListener(int address);

    /// <summary>+0x48, 0x41d430c: remove; without listeners the LinkLog is no longer active.</summary>
    void RemoveListener(int address);

    /// <summary>0x41d4054.</summary>
    void SetSource(uint8_t value);

    /// <summary>0x41d40b4.</summary>
    void SetRecordLock(bool value);

    /// <summary>0x41d4260.</summary>
    void Suspend() { FSuspended = true; }

private:
    // 0x41d4468 (name not confirmed in the original): LinkLog status, without source empty, otherwise with RecordLock and source.
    void SendStatus(uint8_t destination, uint8_t sender);
    void SendDisconnect(uint8_t destination, uint8_t sender);
    void DoOnChange();

    TMLsystem* system;          // +0x24
    std::vector<int> listeners; // +0x2c
    bool FActive = false;
    uint8_t FSource = 0;
    bool FRecordLock = false;
    bool FSuspended = false;
};

/// <summary>
/// Original: unit MLsystem, class TAudioLinkLog (method table 0x41d1768) – holds query and response of the
/// audio LinkLog (which source the audio master distributes); which exist depends on SystemConfiguration.
/// </summary>
class MLSRV_CPP_API TAudioLinkLog final : public TObject
{
    friend class TMLsystem;

    /// <summary>+0x30, 0x41d3a8c.</summary>
    explicit TAudioLinkLog(TMLsystem* system);

public:
    /// <summary>Destructor 0x41d3b84: free Query (+0x28) and Serve (+0x2c).</summary>
    void Destroy();

    ~TAudioLinkLog() override;

    /// <summary>Field +0x28.</summary>
    TAudioLinkLogQuery* Query() { return FQuery.get(); }

    /// <summary>Field +0x2c.</summary>
    TAudioLinkLogServe* Serve() { return FServe.get(); }

    /// <summary>+0x34, 0x41d3bc4.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

private:
    std::unique_ptr<TAudioLinkLogQuery> FQuery;
    std::unique_ptr<TAudioLinkLogServe> FServe;
};

/// <summary>
/// Original: unit MLsystem, class TStandby (method table 0x41d1aa4, parent TMLServerBaseComponentWithState) –
/// switches off all devices on the Master Link (state 8 "AllStandby") via the state stack: master query,
/// key, broadcast, key back.
/// </summary>
class MLSRV_CPP_API TStandby final : public TMLServerBaseComponentWithState
{
    friend class TMLsystem;

    /// <summary>+0x68, 0x41d47fc.</summary>
    TStandby(bool debug, TMLsystem* system);

public:
    /// <summary>Destructor 0x41d4854: only the inherited TComponent.Destroy.</summary>
    void Destroy();


    /// <summary>Result of the sequence (event +0x48: sender, success); Admin: 0x421242c.</summary>
    TEvent<TObject*, bool> OnResult;

    /// <summary>+0x70, 0x41d4c68 (name from the state "AllStandby"): request to the state stack.</summary>
    void AllStandby();

    /// <summary>
    /// +0x6c, 0x41d4c44: Standby key (0x0C) from the box's IR receiver triggers AllStandby. Assumption regarding the meaning of
    /// byte 0 (lower 3 bits &lt; 2) and byte 1 (0x0F).
    /// </summary>
    void IRprocess(const std::vector<uint8_t>& ir);

    /// <summary>+0x64, 0x41d487c.</summary>
    void ActivateParentState(const TStateRecord& record) override;

    /// <summary>+0x58, 0x41d48f4 ("TStandby.prStateMachineTrigger").</summary>
    void Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c) override;

    /// <summary>Telegram "Standby to all" (0x41d4b80): broadcast to 0x80, payload 0x11. Name not confirmed in the original.</summary>
    static std::vector<uint8_t> Telegram(uint8_t sender);

private:
    // Sender of the broadcast (0x41d4b80): Conf 1, 2 → 0xC0; 3, 7 → own node; 4, 5, 6, 8 → 0xC1.
    static uint8_t Sender(int conf, uint8_t node);

    TMLsystem* system; // +0x40
};

/// <summary>
/// Original: unit MLsystem, class TAutoClock (method table 0x41d1b94, parent TMLServerBaseComponent) – distributes
/// the PC's time of day (payload 0x40) when the PC is master (SystemConfiguration 1, 4, 5, 6, 8), as long as no
/// clock with higher priority is sending.
/// </summary>
class MLSRV_CPP_API TAutoClock final : public TMLServerBaseComponent
{
    friend class TMLsystem;

    /// <summary>+0x54, 0x41d4c8c.</summary>
    explicit TAutoClock(TMLsystem* system);

public:
    /// <summary>Destructor 0x41d4d14: free the timer (+0x34).</summary>
    void Destroy();


    /// <summary>0x41d4d48 / 0x41d4d50: timer; when switched on, immediately send the time to all.</summary>
    bool Enabled() const { return timer.Enabled(); }

    /// <summary>0x41d4d50.</summary>
    void SetEnabled(bool value);

    /// <summary>+0x58, 0x41d50cc: a foreign clock with higher priority switches off; answer a clock request to us.</summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>+0x5c, 0x41d5174 (name not confirmed in the original; caller not found): request the time from the video master.</summary>
    void RequestClock();

private:
    static uint8_t Bcd(int value);
    // 0x41d4d78: send and remember the time (local time). Values as BCD; year as in the code as BCD(year div 10)
    // truncated to one byte (2026 → 0x42).
    void SendClock(uint8_t destination, uint8_t sender);
    void SendClockRequest(uint8_t sender);
    void RememberTime(uint64_t fileTime);
    void OnTimer();

    TMLsystem* system;                         // +0x30
    TTimer timer;                              // +0x34
    uint32_t fileTimeLow = 0, fileTimeHigh = 0; // +0x38/+0x3c
    uint32_t tickCount = 0;                    // +0x40
    const uint8_t priority = 2;                // +0x44
    uint8_t highestForeignPriority = 0;        // +0x45
};

} // namespace mlsrv
