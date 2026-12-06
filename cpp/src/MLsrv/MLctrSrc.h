// C++ port of MLctrSrc.cs.
#pragma once

#include "MLgenDev.h"
#include "MLsysDev.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mlsrv {

/// <summary>
/// Original: unit MLctrSrc, class TMLcentralSources (method table 0x41d969c, parent TMLServerBaseComponentWithState,
/// size 0xE8) – creates the devices of the Master Link sources and the ListenIn device, distributes telegrams and IR to
/// them, passes on requests of the state stack and reports their events (sender = device) to the admin.
/// Names of methods, properties and events not confirmed in the original.
/// </summary>
class MLSRV_CPP_API TMLcentralSources final : public TMLServerBaseComponentWithState
{
public:
    /// <summary>Destructor 0x41d9b6c: free ListenIn (+0xb0), the devices +0xb4 … +0xe4 and the device list (+0x48).</summary>
    void Destroy();

    /// <summary>
    /// VMT +0x68, 0x41d9764 (Owner omitted; the admin owns the object). <paramref name="internetSwitch"/> is the
    /// admin's parameter (registry "InternetSwitch", field +0x4c, not read in the unit). Video devices exist with
    /// every SystemConfiguration except 2.
    /// </summary>
    TMLcentralSources(uint8_t internetSwitch, TMLsystem* system);
    ~TMLcentralSources() override;

    // Devices (fields +0xb4 … +0xe4); the video devices are null with SystemConfiguration 2.

    TMLradioDevice& Radio() { return *FRadio; }            // +0xb4

    TMLcdDevice& Cd() { return *FCd; }                     // +0xb8

    TMLatapeDevice& Atape() { return *FAtape; }            // +0xbc

    TMLtvDevice* Tv() { return FTv.get(); }                // +0xc0

    TMLvtapeDevice* Vtape() { return FVtape.get(); }       // +0xc4

    TMLvtape2Device* Vtape2() { return FVtape2.get(); }    // +0xc8

    TMLvauxDevice* Vaux() { return FVaux.get(); }          // +0xcc

    TMLsatDevice* Sat() { return FSat.get(); }             // +0xd0

    TMLnradioDevice& Nradio() { return *FNradio; }         // +0xd4

    TMLnmusicDevice& Nmusic() { return *FNmusic; }         // +0xd8

    TMLdvdDevice* Dvd() { return FDvd.get(); }             // +0xdc

    TMLaauxDevice& Aaux() { return *FAaux; }               // +0xe0

    TMLdoorCameraDevice* DoorCamera() { return FDoorCamera.get(); } // +0xe4

    /// <summary>Field +0xb0, not in the device list.</summary>
    TMLlistenInDevice& ListenIn() { return *FListenIn; }

    /// <summary>Device list (field +0x48): Radio, CD, ATape, AAux, NRadio, NMusic, [TV, VTape, VTape2, VAux, SAT, DVD, DoorCam].</summary>
    const std::vector<TMLgenericDevice*>& Devices() const { return devices; }

    /// <summary>Field +0x4c (constructor parameter).</summary>
    uint8_t InternetSwitch() const { return FInternetSwitch; }

    /// <summary>Field +0x44: byte 21/22 from the video LINK_CONNECT_STATUS (read by TMlTv, 0x41fb857).</summary>
    uint16_t VideoLinkStatus() const { return FVideoLinkStatus; }

    /// <summary>
    /// Field +0x4e: the master has replaced (0x44 state 7, at least 22 bytes); allows a device 0x44 state 5 without
    /// its own selection. The device then clears it.
    /// </summary>
    bool MasterReplaced() const { return FMasterReplaced; }

    /// <summary>
    /// Rebuild-specific, not in the original: true = as the original (replacement 0x44 state 7 only from 22 bytes).
    /// false = also accept shorter replacements (from 10 bytes) while an ML source is running, so that the link room
    /// follows a source change at the master.
    /// </summary>
    bool OriginalCompatibility() const { return FOriginalCompatibility; }
    void OriginalCompatibility(bool value) { FOriginalCompatibility = value; }

    /// <summary>Device is now running or no longer running (event +0x50, sender = device; admin 0x4211e68).</summary>
    TEvent<TObject*> OnActiveChange;

    /// <summary>Afterwards with the active source (event +0x58, sender = device).</summary>
    TEvent<TObject*, uint8_t> OnActiveSourceChange;

    /// <summary>VideoLinkStatus new (event +0x60, sender = self).</summary>
    TEvent<TObject*, uint16_t> OnVideoLinkStatus;

    /// <summary>Relay of device event +0x88 (event +0x68; admin 0x42125b0).</summary>
    TEvent<TObject*, bool> OnMuteByMaster;

    /// <summary>Relay of +0x90 (event +0x70; admin 0x42125d0).</summary>
    TEvent<TObject*, bool> OnReplaced;

    /// <summary>Relay of +0x98, also from ResetAll with sender = self (event +0x78).</summary>
    TEvent<TObject*> OnStandby;

    /// <summary>Relay of +0xa0 (event +0x80).</summary>
    TEvent<TObject*> OnReselected;

    /// <summary>Relay of +0xa8 (event +0x88; admin 0x42125f4).</summary>
    TEvent<TObject*> OnHardStandbyFail;

    /// <summary>Relay of +0xb0 (event +0x90; admin 0x421263c).</summary>
    TEvent<TObject*> OnConnectionChange;

    /// <summary>Relay of +0xc0 (event +0x98; admin 0x4212644).</summary>
    TEvent<TObject*, uint8_t> OnSelectRejected;

    /// <summary>Relay of +0xb8 (event +0xa0).</summary>
    TEvent<TObject*, uint8_t> OnNetSourceReplaced;

    /// <summary>Relay of +0xc8 (event +0xa8).</summary>
    TEvent<TObject*> OnSystemStatus;

    /// <summary>VMT +0x5c, 0x41d9ca8: reset the state of the busy device.</summary>
    void ResetState() override;

    /// <summary>VMT +0x60, 0x41d9cb8: ListenIn or a device of the list is busy.</summary>
    bool IsBusy() override;

    /// <summary>VMT +0x64, 0x41da278: pass a request for a device on to it.</summary>
    void ActivateParentState(const TStateRecord& record) override;

    /// <summary>VMT +0x6c, 0x41d9da0: first device with this FriendlyName (CompareStr), otherwise null.</summary>
    TMLgenericDevice* FindByName(const std::string& name);

    /// <summary>VMT +0x70, 0x41d9dec: first device with this source, otherwise null.</summary>
    TMLgenericDevice* FindBySource(uint8_t source);

    /// <summary>
    /// VMT +0x74, 0x41d9e30: telegram distributor. Video LINK_CONNECT_STATUS → +0x44; IR_SIMUL_LOW → IR to all;
    /// 0x44 state 7 → MasterReplaced; then ListenIn and every device.
    /// </summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>VMT +0x78, 0x41d9fd0: IR code to every device of the list (VMT +0x94 TGIRprocess).</summary>
    void IRprocess(const std::vector<uint8_t>& ir, bool& handled);

    /// <summary>VMT +0x7c, 0x41da1f0: calls AllHardStandby (admin: reset or removal of the box, 0x4211c18).</summary>
    void BoxReset();

    /// <summary>VMT +0x80, 0x41da200: every device HardStandby(1, 1, 1).</summary>
    void AllHardStandby();

    /// <summary>VMT +0x84, 0x41da238: reset every device (with notification), then event +0x78 with sender = self.</summary>
    void ResetAll();

    /// <summary>0x41d9cec: source of the first running device of the list, otherwise 0.</summary>
    uint8_t GetActiveSource();

    /// <summary>
    /// 0x41d9d2c: trigger of the first running device with trigger ≠ 0; if a running device has none and ListenIn runs
    /// with the same source, its trigger.
    /// </summary>
    uint8_t GetActivator();

    /// <summary>0x41da164: ListenIn if its state ≠ 0; otherwise first device with state ≠ 0; otherwise null.</summary>
    TMLgenericDevice* GetBusyDevice();

    /// <summary>0x41da1ac: state of the busy device, otherwise 0.</summary>
    uint8_t GetBusyState();

    /// <summary>0x41da1bc: OR of the connection bits of all devices of the list.</summary>
    uint8_t GetLinkBits();

private:
    // C# internal set: cleared by TMLgenericDevice.
    friend class TMLgenericDevice;

    void MasterReplaced(bool value) { FMasterReplaced = value; }

    template <class T>
    std::unique_ptr<T> Add(std::unique_ptr<T> device)
    {
        devices.push_back(device.get());
        return device;
    }

    // Relays of the device events (method pointers set in the constructor 0x41d99e3 … 0x41d9b06): if the event of the
    // central is assigned, call it with the sender of the device and its argument.
    /// <summary>0x41da0c0: device event +0x88 → event +0x68.</summary>
    void DeviceMuteByMaster(TObject* sender, bool value);
    /// <summary>0x41da0d4: device event +0x90 → event +0x70.</summary>
    void DeviceReplaced(TObject* sender, bool value);
    /// <summary>0x41da104: device event +0x38 (also of ListenIn) → event +0x38.</summary>
    void DeviceStateChange(TObject* sender);
    /// <summary>0x41da118: device event +0x98 → event +0x78.</summary>
    void DeviceStandby(TObject* sender);
    /// <summary>0x41da0a4: device event +0xa0 → event +0x80.</summary>
    void DeviceReselected(TObject* sender);
    /// <summary>0x41da12c: device event +0xa8 → event +0x88.</summary>
    void DeviceHardStandbyFail(TObject* sender);
    /// <summary>0x41da148: device event +0xb0 → event +0x90.</summary>
    void DeviceConnectionChange(TObject* sender);
    /// <summary>0x41da0e8: device event +0xc0 → event +0x98.</summary>
    void DeviceSelectRejected(TObject* sender, uint8_t code);
    /// <summary>0x41da2b8: device event +0xb8 → event +0xa0.</summary>
    void DeviceNetSourceReplaced(TObject* sender, uint8_t source);
    /// <summary>0x41da2d4: device event +0xc8 → event +0xa8.</summary>
    void DeviceSystemStatus(TObject* sender);

    // 0x41da014 (device event +0x78): if the device is now running, all other running devices with a different source
    // are signed off at the master via SoftStandby (except +0x4d); then +0x50 and +0x58 with the active source.
    void DeviceActiveChange(TObject* sender);

    TMLsystem* system;                       // +0x40
    std::vector<TMLgenericDevice*> devices;  // +0x48

    // Field +0x4d blocks signing off the other devices (0x41da027); it is written neither in the unit nor in the
    // admin (Assumption: always 0).
    const bool keepOthers = false;

    uint8_t FInternetSwitch = 0;
    uint16_t FVideoLinkStatus = 0;
    bool FMasterReplaced = false;
    bool FOriginalCompatibility = false;

    std::unique_ptr<TMLradioDevice> FRadio;
    std::unique_ptr<TMLcdDevice> FCd;
    std::unique_ptr<TMLatapeDevice> FAtape;
    std::unique_ptr<TMLtvDevice> FTv;
    std::unique_ptr<TMLvtapeDevice> FVtape;
    std::unique_ptr<TMLvtape2Device> FVtape2;
    std::unique_ptr<TMLvauxDevice> FVaux;
    std::unique_ptr<TMLsatDevice> FSat;
    std::unique_ptr<TMLnradioDevice> FNradio;
    std::unique_ptr<TMLnmusicDevice> FNmusic;
    std::unique_ptr<TMLdvdDevice> FDvd;
    std::unique_ptr<TMLaauxDevice> FAaux;
    std::unique_ptr<TMLdoorCameraDevice> FDoorCamera;
    std::unique_ptr<TMLlistenInDevice> FListenIn;
};

} // namespace mlsrv
