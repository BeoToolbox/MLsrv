// C++ port of PLmsgCtr.cs.
#pragma once

#include "ExtCtrls.h"
#include "MLsrvBas.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace mlsrv {

class TMLserverAdmin;
class TBOaudio;
class TPCsources;
class TMLcentralSources;
class TMLserverSettings;

/// <summary>
/// Original: unit PLmsgCtr, class TPLmsgCtr (method table 0x420e054, parent TComponent, size 0x48) – sends
/// volume (message A) and source state (message B) as WR/PLLinkData (FA) to the box. Only created with
/// SystemConfiguration 4, 6, 7, 8. Sending goes through the admin's post office (admin +0x44).
/// Method names not confirmed in the original.
/// </summary>
class MLSRV_CPP_API TPLmsgCtr final : public TObject
{
public:
    /// <summary>Destructor 0x420e21c: free the timer (+0x3c).</summary>
    void Destroy();

    /// <summary>
    /// VMT +0x50, 0x420e0e8 (Create(AOwner, TBOaudio, TPCsources, TMLcentralSources)): timer 340 ms, events from
    /// TMLcentralSources (+0xa8 → B and A, +0x78 → B), TPCsources and TBOaudio (+0x58 → A), registry "StaticPLAdr".
    /// The events +0x78 of TMLcentralSources and +0x60 of TPCsources are method pointers and replace the admin's
    /// receiver there (0x42125d4); the admin therefore wires it only when there is no TPLmsgCtr.
    /// </summary>
    TPLmsgCtr(TMLserverAdmin* owner, TBOaudio* audio, TPCsources* pcSources, TMLcentralSources* central, TMLserverSettings& registry);

    /// <summary>Registry "StaticPLAdr" (field +0x44).</summary>
    int StaticPLAdr() const { return FStaticPLAdr; }

    /// <summary>The most recently built message (field +0x30). Name not confirmed in the original.</summary>
    const std::vector<uint8_t>& Message() const { return message; }

    /// <summary>VMT +0x30, 0x420e474: append <paramref name="count"/> bits of <paramref name="value"/>, most significant first.</summary>
    void AddBits(uint8_t value, uint8_t count);

    /// <summary>VMT +0x34, 0x420e24c.</summary>
    void Clear();

    /// <summary>0x420e264: volume for PL (table 0x421a83c).</summary>
    static uint8_t VolToPL(uint8_t volume);

    /// <summary>0x420e270: Beo4 source key → PL address; registry "StaticPLAdr" ≠ 0 takes precedence (re-read every time).</summary>
    uint8_t LsToPLAdr(uint8_t key);

    /// <summary>0x420e370: activity 1 → 3, 2 → 0, 3 → 1, 4 → 2, otherwise 0.</summary>
    static uint8_t ActivityMap(uint8_t value);

    /// <summary>
    /// VMT +0x38, 0x420e54c: locally selected PC device, otherwise running ML device: PL address, activity, position.
    /// For the PC device the original reads the same offsets as for the ML device: +0x5b (top byte of the navigator state
    /// +0x58, i.e. 0) and +0x5c (navigator value of the SL).
    /// </summary>
    void CollectSourceState();

    /// <summary>VMT +0x3c, 0x420e6ec: message A <c>30 D0 65</c>, with SystemConfiguration 4–8 plus <c>(80|m·10) VV vv</c>.</summary>
    void BuildVolumeMsg();

    /// <summary>
    /// VMT +0x40, 0x420e7ac: message B <c>38 F0 (a·8) 40 (b·10|f·2) c</c>; f = 1 for busy state 5–9 or when
    /// neither a PC nor an ML device is running.
    /// </summary>
    void BuildSourceMsg();

    /// <summary>
    /// VMT +0x48, 0x420e688: send or queue message B. As in the original it checks the state of A (+0x42); a
    /// queued request therefore leads to message A in the timer, +0x41 never becomes 1.
    /// </summary>
    void TriggerSource();

    /// <summary>VMT +0x4c, 0x420e62c: send or queue message A.</summary>
    void TriggerVolume();

    /// <summary>0x420e8c0 (name not confirmed in the original; test form): send message A with this volume immediately (only with config 4–8).</summary>
    void SendVolume(uint8_t volume);

    /// <summary>0x420e874 (name not confirmed in the original; test form "We have now disabled PL-TX forever"): detach events.</summary>
    void Unhook();

private:
    void BuildVolume(std::optional<uint8_t> value);

    // VMT +0x44, 0x420e3b8.
    void OnTimer();

    // 0x420e394.
    void SourceAndVolume(TObject* sender);

    // 0x420e3a8.
    void SourceOnly(TObject* sender);

    // 0x420e3b0.
    void VolumeOnly(TObject* sender);

    // WR/PLLinkData via the admin's post office.
    void Send();

    TMLserverAdmin* admin;              // Owner
    TBOaudio* audio;                    // +0x24
    TPCsources* pcSources;              // +0x28
    TMLcentralSources* central;         // +0x2c
    std::vector<uint8_t> message;       // +0x30
    int plAddress = 0;                  // +0x34
    uint8_t activity = 0;               // +0x38
    uint8_t position = 0;               // +0x39
    TTimer timer;                       // +0x3c
    uint8_t bitCount = 0;               // +0x40
    uint8_t stateB = 2;                 // +0x41
    uint8_t stateA = 2;                 // +0x42
    TMLserverSettings& registry;
    int FStaticPLAdr = 0;

    // C++ port: tokens of the handlers removed by Unhook (C# removes them by delegate).
    int systemStatusToken = 0;
    int standbyToken = 0;
    int speakerVolumeToken = 0;
};

} // namespace mlsrv
