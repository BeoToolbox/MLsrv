// C++ port of HWpstOfc.cs.
// Original: unit HWpstOfc (0x41cab48–0x41d0fb0). All methods run in the box thread of the host (TMLserverControl in MLsrvControl).
// Internally the original works with ordinals (tables 0x421a784 service, 0x421a7a8 object); the rebuild uses
// the codes directly (UsbService/UsbObject), the result on the wire is the same.
// Not rebuilt: TBLactiveFlash (flashing the box firmware, 0x41d0068 ff.) and TRS232MLproxy (gray box on the
// COM port via the VXD driver fnVXDBOconfig): on Windows NT the original always takes USB (0x41cb4f9), a
// VXD does not exist there.
#pragma once

#include "ExtCtrls.h"
#include "MLsrvBas.h"
#include "MLsrvTyp.h"
#include "usbdvtp.h"

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mlsrv {

class THWpostOffice;
class UsbDevice;

/// <summary>
/// Original: class TMLServerWDM (method table 0x41c5f10, base TMLServerBaseObject; unit not determined) – access
/// to the box driver with read thread. Deviation (for technical reasons): the original talks to the driver
/// beopcusb.sys, the rebuild to WinUSB or libusb; the read thread is replaced by Poll in
/// the box thread of the host (see TUSBMLproxy.Poll). Only the interface used by TUSBMLproxy is rebuilt.
/// </summary>
class MLSRV_CPP_API TMLServerWDM final : public TMLServerBaseObject
{
public:
    static constexpr int VendorId = 0x0CD4;
    static constexpr int ProductId = 0x0101;

    TMLServerWDM();
    ~TMLServerWDM() override;

    /// <summary>Field +0x2c.</summary>
    bool Connected() const { return device != nullptr; }

    /// <summary>Event +0x58: bytes read.</summary>
    TEvent<TObject*, const std::vector<uint8_t>&> OnReceive;

    /// <summary>Event +0x60: device opened/closed or removed.</summary>
    TEvent<TObject*> OnDeviceChange;

    /// <summary>VMT +0x18: open or close the device. Assumption: without a device there is an exception ("USB Device not found").</summary>
    void SetConnected(bool value);

    /// <summary>VMT +0x28: 0 = written, otherwise error code.</summary>
    int Write(const std::vector<uint8_t>& data);

private:
    // C# internal: TUSBMLproxy.Poll reads the box through it.
    friend class TUSBMLproxy;

    /// <summary>Read one USB packet (at most 9 bytes) and report it; on a read error the device counts as removed. Rebuild-specific.</summary>
    void Poll(int timeoutMs);

    static constexpr int MaxPacketSize = 9;

    void Close();

    std::unique_ptr<UsbDevice> device;
};

/// <summary>
/// Original: unit HWpstOfc, class TUSBMLproxy (method table 0x41caff4, base TMLServerBaseObject) – the
/// BeoPort box ("BeoLink PC 2") on USB: initialisation (start delay, STR/ML, RD/Versions, firmware check,
/// WR/Option), send queue for WR/ML with flow control (TxBufFree from MLstatus), byte-wise reception.
/// Method names not confirmed in the original, except where a debug text names them.
/// </summary>
class MLSRV_CPP_API TUSBMLproxy final : public TMLServerBaseObject
{
    friend class THWpostOffice;

    /// <summary>VMT +0x1c, 0x41cd0a0 ("CreateInit BEGIN/END").</summary>
    TUSBMLproxy(THWpostOffice* postOffice, bool debug, bool debugAll, uint16_t delayInitialise, uint8_t konst1,
        uint8_t lastLegalAdr, uint8_t systemConfiguration);

public:
    ~TUSBMLproxy() override;

    /// <summary>Field +0x18: driver access.</summary>
    TMLServerWDM& WDM() { return *FWDM; }

    /// <summary>Field +0x4a: firmware of the box (Versions byte 3/4; registry "FirmSWver").</summary>
    uint16_t FirmSWver() const { return FFirmSWver; }

    /// <summary>Field +0x4c: Versions byte 5 (meaning not confirmed).</summary>
    uint8_t VersionByte5() const { return FVersionByte5; }

    /// <summary>Field +0x4d: hardware of the box (Versions byte 6; registry "BLHWVersion").</summary>
    uint8_t BLHWVersion() const { return FBLHWVersion; }

    /// <summary>Field +0x4e: ML state (MLstatus byte 3).</summary>
    uint8_t MLstate() const { return FMLstate; }

    /// <summary>Field +0x4f: the box can accept a WR/ML (MLstatus byte 4).</summary>
    bool TxBufFree() const { return FTxBufFree; }

    /// <summary>Field +0x50: node address (MLstatus byte 5), 0xFF unknown.</summary>
    uint8_t NodeAddress() const { return FNodeAddress; }

    /// <summary>Field +0x51: initialisation running.</summary>
    bool Initialising() const { return FInitialising; }

    /// <summary>Field +0x54: initialised ("INITIALISING: READY").</summary>
    bool Initialised() const { return FInitialised; }

    /// <summary>Field +0x58: maximum gap between two bytes of a telegram in ms (registry "TimeoutTGinterByteUSB").</summary>
    uint16_t TGinterByteTimeout() const { return FTGinterByteTimeout; }
    void TGinterByteTimeout(uint16_t value) { FTGinterByteTimeout = value; }

    /// <summary>Field +0x5a: wait time for the flash answer in ms (registry "TimeoutFlashResult"; flashing not rebuilt).</summary>
    uint16_t FlashResultTimeout() const { return FFlashResultTimeout; }
    void FlashResultTimeout(uint16_t value) { FFlashResultTimeout = value; }

    /// <summary>Field +0x7e: SystemConfiguration (WR/Option).</summary>
    uint8_t SystemConfiguration() const { return FSystemConfiguration; }

    /// <summary>0x41cd7bc/0x41cd7c4: init timeout in ms (registry "TimeoutInitialiseUSB").</summary>
    int InitialiseTimeout() const { return initTimeoutTimer.Interval(); }
    void InitialiseTimeout(int value) { initTimeoutTimer.Interval(value); }

    /// <summary>0x41cd7d0/0x41cd7d8: wait time for TxBufFree in ms (registry "TimeoutBLactiveTxBufFreeUSB").</summary>
    int TxBufFreeTimeout() const { return txBufFreeTimer.Interval(); }
    void TxBufFreeTimeout(int value) { txBufFreeTimer.Interval(value); }

    /// <summary>0x41cd7e4/0x41cd7ec: delay after wake-up in ms (registry "DelayInfUnsuspend").</summary>
    int InfUnsuspendDelay() const { return unsuspendTimer.Interval(); }
    void InfUnsuspendDelay(int value) { unsuspendTimer.Interval(value); }

    /// <summary>0x41cd7f8: box connected (WDM +0x2c).</summary>
    bool Connected() const { return FWDM->Connected(); }

    /// <summary>Event +0x88: Initialised or Initialising changed.</summary>
    TEvent<TObject*> OnInitChange;

    /// <summary>Event +0x90.</summary>
    TEvent<TObject*> OnMLstateChange;

    /// <summary>Event +0x98.</summary>
    TEvent<TObject*> OnNodeAdrChange;

    /// <summary>Event +0xa0.</summary>
    TEvent<TObject*> OnConnectedChange;

    /// <summary>Event +0xa8: received payload (without frame) with object.</summary>
    TEvent<TObject*, UsbObject, const std::vector<uint8_t>&> OnReceive;

    /// <summary>
    /// Sent ("TX") and received ("RX") telegrams in the USB frame. Rebuild-specific; corresponds to the debug lines
    /// "TX: "/"RX: " of the original.
    /// </summary>
    TEvent<const std::string&, const std::vector<uint8_t>&> Telegram;

    /// <summary>VMT +0x00, 0x41cd4c0.</summary>
    void SetDebug(bool value) override;

    /// <summary>VMT +0x04, 0x41cd4ec.</summary>
    void SetDebugAll(bool value) override;

    /// <summary>VMT +0x24, 0x41cf888: WR/ML into the queue, everything else immediately to the box.</summary>
    void TransmitRaw(uint8_t serviceObject, const std::vector<uint8_t>& data);

    /// <summary>VMT +0x28, 0x41cf9d8.</summary>
    void Transmit(UsbService service, UsbObject obj, std::initializer_list<uint8_t> data = {});
    void Transmit(UsbService service, UsbObject obj, const std::vector<uint8_t>& data);

    /// <summary>VMT +0x20, 0x41cf848 (name not confirmed in the original): as if the telegram came from the box.</summary>
    void SimulateReceive(const std::vector<uint8_t>& frame);

    /// <summary>VMT +0x34, 0x41cff78 (name not confirmed in the original): RD/DeviceID.</summary>
    void RequestDeviceID();

    /// <summary>0x41cd800 ("SetConnected("): open or close the box.</summary>
    void SetConnected(bool value);

    /// <summary>0x41cd8b0 (name not confirmed in the original): start initialisation (after DelayInitialise) or reset everything.</summary>
    void SetInitialised(bool value);

    /// <summary>
    /// Window +0x78, 0x41cd574: WM_QUERYENDSESSION (0x11) and WM_POWERBROADCAST (0x218). Result empty = DefWindowProc.
    /// Rebuild: the caller must pass on the window messages (MLsrv has no window).
    /// </summary>
    std::optional<intptr_t> WndProc(uint32_t message, intptr_t wParam);

    /// <summary>Read the box (up to <paramref name="timeoutMs"/>). Rebuild-specific: replaces the read thread of TMLServerWDM.</summary>
    void Poll(int timeoutMs);

    /// <summary>
    /// Payload of WR/Option (receive filter of the box) per SystemConfiguration (jump table 0x41cf09f); 0 and above 8
    /// without option. Name not confirmed in the original.
    /// </summary>
    static std::optional<std::vector<uint8_t>> OptionData(int systemConfiguration);

    /// <summary>
    /// 0x41cb0ec (name not confirmed in the original): telegram as text for "RX: "/"TX: ". Assumption: the names of tables
    /// 0x421a78c and 0x421a7c4 match the names of the enums; the ML text of 0x41c9f44 (other unit) is hex here.
    /// </summary>
    static std::string FormatTelegram(const std::vector<uint8_t>& t);

private:
    /// <summary>Frame 60, length, service|object, data, 61: part of TransmitRaw (0x41cf888).</summary>
    static std::vector<uint8_t> Frame(uint8_t serviceObject, const std::vector<uint8_t>& data);

    /// <summary>Object codes in ordinal order (table 0x421a7a8).</summary>
    static const std::vector<uint8_t> ObjectCodes;

    void tmrStartDelay();
    void tmrInitTimeout();
    void tmrTxBufFree();
    void tmrInfUnsuspend();
    void prDeviceChange(TObject* sender);
    void prReceiveFromWDM(TObject* sender, const std::vector<uint8_t>& data);
    void ReceiveTelegram(const std::vector<uint8_t>& t);
    void ReceiveMLstatus(const std::vector<uint8_t>& t);
    void ReceiveVersions(const std::vector<uint8_t>& t);
    void ReceiveFlash();
    void SendNextML();
    void WritePipe(const std::vector<uint8_t>& frame);
    static std::string Hex(const std::vector<uint8_t>& bytes);

    THWpostOffice* postOffice;                     // +0x34
    std::unique_ptr<TMLServerWDM> FWDM;            // +0x18
    TTimer startDelayTimer;                        // +0x20
    TTimer initTimeoutTimer;                       // +0x24
    TTimer txBufFreeTimer;                         // +0x28
    TTimer unsuspendTimer;                         // +0x30
    std::vector<uint8_t> rxBuffer;                 // +0x38/+0x3c
    uint32_t rxLastTick = 0;                       // +0x40
    std::vector<std::vector<uint8_t>> txQueue;     // +0x44
    uint8_t konst1;                                // +0x48
    uint8_t nodeAdr;                               // +0x49
    bool mlStartSent = false, mlStopSent = false;  // +0x52, +0x53
    bool flashActive = false, flashStopSent = false; // +0x55, +0x56 (flashing not rebuilt, stay off)
    bool suspended = false, connectedBeforeSuspend = false; // +0x7c, +0x7d
    bool ignoreTransmits = false;                  // +0x7f

    uint16_t FFirmSWver = 0;
    uint8_t FVersionByte5 = 0;
    uint8_t FBLHWVersion = 0;
    uint8_t FMLstate = 0;
    bool FTxBufFree = false;
    uint8_t FNodeAddress = 0;
    bool FInitialising = false;
    bool FInitialised = false;
    uint16_t FTGinterByteTimeout = 0;
    uint16_t FFlashResultTimeout = 0;
    uint8_t FSystemConfiguration;
};

/// <summary>
/// Original: unit HWpstOfc, class THWpostOffice (method table 0x41caf54, base TMLServerBaseObject) – post office
/// between the components and the box: sending (Transmit), distributing the received telegrams to events,
/// initialisation via the USB proxy.
/// Event names not confirmed in the original (except Warning: "WARNING: ").
/// </summary>
class MLSRV_CPP_API THWpostOffice final : public TMLServerBaseObject
{
public:
    /// <summary>
    /// VMT +0x10, 0x41cb478 ("CreateInit BEGIN/END"). As in the original, <paramref name="useUsb"/> is always 1 on
    /// Windows NT (0x41cb4f9); <paramref name="useGrayBox"/> only affects the gray box (RS232, not rebuilt).
    /// </summary>
    THWpostOffice(bool debug, bool debugAll, bool useUsb, bool useGrayBox, uint16_t delayInitialise, uint8_t konst1,
        uint8_t lastLegalAdr, uint8_t systemConfiguration);
    ~THWpostOffice() override;

    /// <summary>Field +0x1c: the USB proxy (always present, see constructor).</summary>
    TUSBMLproxy& USBproxy() { return *FUSBproxy; }

    /// <summary>Field +0x20, registry "UseUSB" (always on under NT).</summary>
    bool UseUSB() const { return FUseUSB; }

    /// <summary>Field +0x21, registry "UseGrayBox" (RS232 only).</summary>
    bool UseGrayBox() const { return FUseGrayBox; }

    /// <summary>Field +0x22: node address without USB (registry "LastLegalAdr").</summary>
    uint8_t LastLegalAdr() const { return FLastLegalAdr; }

    /// <summary>
    /// Field +0x23, set by the admin (registry "OptionsProgramming", 0/1/2): 1 discards all IR telegrams, 2 lets only
    /// IR with byte 0 = 0x80 through, 0 only the others.
    /// </summary>
    uint8_t OptionsProgramming() const { return FOptionsProgramming; }
    void OptionsProgramming(uint8_t value) { FOptionsProgramming = value; }

    /// <summary>Field +0x24: SystemConfiguration (IR and ML special paths with 4–7).</summary>
    uint8_t SystemConfiguration() const { return FSystemConfiguration; }

    /// <summary>Field +0x25 (initially 1): on connect WR/Debug to the box (TSystem sets it again, 0x420472d).</summary>
    bool SendDebugOnConnect() const { return FSendDebugOnConnect; }
    void SendDebugOnConnect(bool value) { FSendDebugOnConnect = value; }

    /// <summary>Event +0x28: initialisation changed (admin 0x4211c18 prPstOffInitChanged).</summary>
    TEvent<TObject*> OnInitChanged;

    /// <summary>Event +0x30: ML state (MLstatus byte 3) changed (admin 0x4211e44, empty).</summary>
    TEvent<TObject*> OnMLstateChange;

    /// <summary>Event +0x38: node address changed (not assigned in the original).</summary>
    TEvent<TObject*> OnNodeAdrChange;

    /// <summary>Event +0x40: IR option programming; never raised (0x41cce20 always returns false). TSystem 0x420deb4.</summary>
    TEvent<TObject*> OnIRoptionsProgramming;

    /// <summary>Event +0x48: USB connected/disconnected (admin 0x4211ad0 prPstOffConnectedChanged).</summary>
    TEvent<TObject*> OnConnectedChanged;

    /// <summary>Event +0x50: before each of the events +0x28/+0x30/+0x38/+0x48 (main form 0x4216250).</summary>
    TEvent<TObject*> OnChange;

    /// <summary>Event +0x58: ML telegram (payload without frame; admin 0x4211690).</summary>
    TEvent<TObject*, const std::vector<uint8_t>&> OnReceiveTGML;

    /// <summary>Event +0x60: IR code, 4 bytes format, link, unit, key (admin 0x42116c0).</summary>
    TEvent<TObject*, const std::vector<uint8_t>&> OnReceiveTGIR;

    /// <summary>Event +0x68: Sound, HeadPhoneSwitch, UserSound with payload (TBOaudio VMT +0x3c).</summary>
    TEvent<TObject*, UsbObject, const std::vector<uint8_t>&> OnSound;

    /// <summary>Event +0x70: answer to RD/Key, granted or refused (TFunctionKey 0x41d3660).</summary>
    TEvent<TObject*, bool> OnKey;

    /// <summary>Event +0x78: PowerLink reported, value = (byte 0 = 0) (TSystem 0x420dfa4).</summary>
    TEvent<TObject*, bool> OnPowerLink;

    /// <summary>Event +0x80: Regs or Debug received (main form 0x42175d0).</summary>
    TEvent<TObject*, UsbObject, const std::vector<uint8_t>&> OnRegsDebug;

    /// <summary>Event +0x88: DeviceID (not assigned in the original).</summary>
    TEvent<TObject*, uint32_t> OnDeviceID;

    /// <summary>Event +0x90: FanStatus (byte 0 CPU temperature, byte 1 fan; TSystem 0x420db74).</summary>
    TEvent<TObject*, const std::vector<uint8_t>&> OnFanStatus;

    /// <summary>Event +0x98: warning (sender, code, text).</summary>
    TEvent<TObject*, int, const std::string&> OnWarning;

    /// <summary>0x41ccbc8: initialised (USB proxy +0x54, "INITIALISING: READY").</summary>
    bool Initialised() const { return FUSBproxy->Initialised(); }

    /// <summary>0x41ccdc8: box connected.</summary>
    bool Connected() const { return FUSBproxy->Connected(); }

    /// <summary>0x41cce04 (name not confirmed in the original): node address reported by the box (proxy +0x50, 0xFF unknown).</summary>
    uint8_t GetNodeAddress() const { return FUseUSB ? FUSBproxy->NodeAddress() : FLastLegalAdr; }

    /// <summary>VMT +0x00, 0x41cb900.</summary>
    void SetDebug(bool value) override;

    /// <summary>VMT +0x04, 0x41cb92c.</summary>
    void SetDebugAll(bool value) override;

    /// <summary>VMT +0x14, 0x41cc7bc (name not confirmed in the original): byte 2 (service|object) and data to the USB proxy.</summary>
    void TransmitRaw(uint8_t serviceObject, const std::vector<uint8_t>& data);

    /// <summary>VMT +0x18, 0x41cc91c (name not confirmed in the original).</summary>
    void Transmit(UsbService service, UsbObject obj, std::initializer_list<uint8_t> data = {});
    void Transmit(UsbService service, UsbObject obj, const std::vector<uint8_t>& data);

    /// <summary>VMT +0x1c, 0x41cc988 ("TransmitBLActiveTGasText"): send hex text (at most 300 bytes).</summary>
    void TransmitBLActiveTGasText(uint8_t serviceObject, const std::string& text);

    /// <summary>VMT +0x20, 0x41ccac8 (name not confirmed in the original): ML telegram as hex text (WR/ML).</summary>
    void TransmitMLasText(const std::string& text);

    /// <summary>VMT +0x24, 0x41ccae4 ("LOG OFF FROM HARDWARE"): STP/Device.</summary>
    void LogOffFromHardware();

    /// <summary>VMT +0x28, 0x41ccb30: debug "WARNING: " + text, then event +0x98.</summary>
    void Warning(TObject* sender, int code, const std::string& text);

    /// <summary>
    /// 0x41ccbf8 ("SetInitialised("): on → open the box (if needed) or start initialisation; off → reset initialisation
    /// and close the box.
    /// </summary>
    void SetInitialised(bool value);

    /// <summary>Destructor 0x41cb804 ("Destroy BEGIN/END"): close the box, swallow errors.</summary>
    void Destroy();

private:
    void prUSBconnectedChange(TObject* sender);
    void DoOnChange();
    void prUSBreceive(TObject* sender, UsbObject obj, const std::vector<uint8_t>& d);
    void ReceiveMl(const std::vector<uint8_t>& d);
    void ReceiveIr(const std::vector<uint8_t>& d);
    static bool IgnoreIr(int conf, uint8_t link, uint8_t key);
    bool IRoptionsProgramming(uint8_t link, uint8_t key);
    static uint8_t At(const std::vector<uint8_t>& d, size_t i);

    std::unique_ptr<TUSBMLproxy> FUSBproxy;
    bool FUseUSB = false;
    bool FUseGrayBox = false;
    uint8_t FLastLegalAdr = 0;
    uint8_t FOptionsProgramming = 0;
    uint8_t FSystemConfiguration = 0;
    bool FSendDebugOnConnect = false;
};

/// <summary>
/// USB telegram of the BeoPort box: 0x60, length, service|object, payload, 0x61 (original: frame code
/// in the same unit, 0x41cb0ec and 0x41cec54). The type name is derived from the debug text
/// "TransmitBLActiveTGasText", not confirmed as a type in the original.
/// The length byte is total length − 3.
/// C++ port: the C# record becomes a struct with value equality.
/// </summary>
struct MLSRV_CPP_API TBLActiveTG
{
    UsbService Service;
    UsbObject Object;
    std::vector<uint8_t> Data;

    static constexpr uint8_t Start = 0x60;
    static constexpr uint8_t End = 0x61;

    bool operator==(const TBLActiveTG&) const = default;
};

} // namespace mlsrv
