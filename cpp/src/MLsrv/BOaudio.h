// C++ port of BOaudio.cs.
#pragma once

#include "ExtCtrls.h"
#include "MLsrvBas.h"
#include "usbdvtp.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace mlsrv {

class TMLsystem;
class TMLserverSettings;

/// <summary>
/// Original: unit BOaudio, class TBOaudio (method table 0x41e68c4, parent TComponent, size 0xA0) – sound and
/// speakers of the box: setter methods (send only while the box audio +0x76 is active), evaluation of the sound telegrams,
/// remote control (mute, volume, sound menu with display text). All methods run in the box thread.
/// Method names not confirmed in the original, except TGIRprocess and Initialize; the setter methods are named like the
/// IPC commands that trigger them in the original.
/// Not rebuilt: TOnMixerSystem (+0x28, Windows mixer of another unit; the constructor only calls Enumerate,
/// otherwise it is unused in the unit) – not possible platform-independently.
/// </summary>
class MLSRV_CPP_API TBOaudio final : public TObject
{
public:
    /// <summary>
    /// Destructor 0x41e6cf4: free the adjust timer (+0x7c), the display timer (+0x80) and the registry (+0x78; here the
    /// host's TMLserverSettings, which stays).
    /// </summary>
    void Destroy();

    /// <summary>VMT +0x30, 0x41e698c (Create(AOwner, MLsystem); Owner dropped).</summary>
    TBOaudio(TMLsystem* system, TMLserverSettings& registry);

    // ---- Fields ----

    /// <summary>Volume raw (field +0x60, start 0).</summary>
    int Volume() const { return FVolume; }

    /// <summary>Field +0x61.</summary>
    int Balance() const { return FBalance; }

    /// <summary>Field +0x62.</summary>
    int Bass() const { return FBass; }

    /// <summary>Field +0x63.</summary>
    int Treble() const { return FTreble; }

    /// <summary>Field +0x64 (bit 7 of INF/Sound).</summary>
    bool Loudness() const { return FLoudness; }

    /// <summary>Value ranges (fields +0x65 to +0x6c), set by SetVersion.</summary>
    uint8_t VolumeMin() const { return FVolumeMin; }

    uint8_t VolumeMax() const { return FVolumeMax; }

    int8_t BalanceMin() const { return FBalanceMin; }

    int8_t BalanceMax() const { return FBalanceMax; }

    int8_t BassMin() const { return FBassMin; }

    int8_t BassMax() const { return FBassMax; }

    int8_t TrebleMin() const { return FTrebleMin; }

    int8_t TrebleMax() const { return FTrebleMax; }

    /// <summary>
    /// Field +0x6d: last sound report was UserSound or "Vol --" was displayed (TSystem reads it and clears it in
    /// UpdateSound 0x4206aa0; interface group system).
    /// </summary>
    bool UserSound() const { return FUserSound; }
    void UserSound(bool value) { FUserSound = value; }

    /// <summary>Last set SoundSw, bytes 0 to 3 (fields +0x6e to +0x71).</summary>
    uint8_t SoundSwSource() const { return FSoundSwSource; }

    uint8_t SoundSwDistribute() const { return FSoundSwDistribute; }

    uint8_t SoundSwData() const { return FSoundSwData; }

    uint8_t SoundSwMute() const { return FSoundSwMute; }

    /// <summary>Headphones are plugged into the box (field +0x72).</summary>
    bool HeadphonePlugged() const { return FHeadphonePlugged; }

    /// <summary>The headphones are muted (field +0x73).</summary>
    bool HeadphoneMute() const { return FHeadphoneMute; }

    /// <summary>Speaker power supply on (field +0x74, debug text "FfPowerLinkPower").</summary>
    bool PowerLinkPower() const { return FPowerLinkPower; }

    /// <summary>The speakers are muted (field +0x75).</summary>
    bool SpeakerMute() const { return FSpeakerMute; }

    /// <summary>The box audio is active (field +0x76, Device 00).</summary>
    bool SoundActive() const { return FSoundActive; }

    /// <summary>Variant (field +0x77): large range and fast volume step; Admin for SystemConfiguration 4–8.</summary>
    bool Version() const { return FVersion; }

    /// <summary>Active adjustment mode of the sound menu (field +0x84, IR key 0x44/0x48/0x4D/0x4E/0x4F), 0 = none.</summary>
    uint8_t AdjustMode() const { return FAdjustMode; }

    /// <summary>Display text (field +0x88): "Vol 20", "Vol --", "Stored".</summary>
    const std::string& DisplayText() const { return FDisplayText; }

    /// <summary>Registry "MixerMuteTime" (field +0x98), otherwise unused in the unit.</summary>
    int MixerMuteTime() const { return FMixerMuteTime; }

    /// <summary>Registry "MixerPriority" (field +0x9c), otherwise unused in the unit.</summary>
    int MixerPriority() const { return FMixerPriority; }

    /// <summary>0x41e80f4/0x41e80fc: duration of the adjustment mode in ms (Registry "TimeoutSoundAdjustOpenedAudio").</summary>
    int AdjustTimeout() const { return adjustTimer.Interval(); }
    void AdjustTimeout(int value) { adjustTimer.Interval(value); }

    /// <summary>0x41e8108/0x41e8114: display duration in ms (Registry "DelayDisplayBlankAudio").</summary>
    int DisplayTimeout() const { return displayTimer.Interval(); }
    void DisplayTimeout(int value) { displayTimer.Interval(value); }

    // ---- Events (method pointers, Sender = Self) ----

    /// <summary>Headphone jack changed (event +0x30; Admin 0x42123b8).</summary>
    TEvent<> OnHeadphoneSwitch;

    /// <summary>Sound or state changed (event +0x38 via 0x41e6d48; TSystem UpdateSound 0x420a764).</summary>
    TEvent<> OnSound;

    /// <summary>Speaker mute changed via IR or +0x80 (event +0x40: Sender, Mute; TSystem 0x42075e0).</summary>
    TEvent<TObject*, bool> OnSpeakerMute;

    /// <summary>Headphone mute changed via IR or +0x84 (event +0x48; not wired in the original).</summary>
    TEvent<TObject*, bool> OnHeadphoneMuteChange;

    /// <summary>Volume changed (event +0x50, INF/Sound; TSystem 0x420a728).</summary>
    TEvent<TObject*> OnVolume;

    /// <summary>Speakers or volume changed (event +0x58; TPLmsgCtr 0x420e3b0).</summary>
    TEvent<TObject*> OnSpeakerVolume;

    /// <summary>
    /// 0x41e6d5c (name not confirmed in the original): set variant. With variant volume 0–90, balance ±9, bass and treble ±6;
    /// without 0–72 and all ±7.
    /// </summary>
    void SetVersion(bool version);

    /// <summary>0x41e6da8 (name not confirmed in the original): sound menu open.</summary>
    bool IsAdjusting() const { return FAdjustMode != 0; }

    /// <summary>0x41e6db4 (name not confirmed in the original): set display text; not empty and no sound menu → clear after DisplayTimeout.</summary>
    void SetDisplayText(const std::string& text);

    // ---- Reception ----

    /// <summary>
    /// VMT +0x34, 0x41e6ef8 (name not confirmed in the original): treat an ML telegram to us with IR_SIMUL_LOW (payload 0x20)
    /// like the remote control. The original only checks length 10 and reads up to byte 14; beyond that the rebuild reads 0.
    /// </summary>
    void TGprocess(const std::vector<uint8_t>& tg);

    /// <summary>
    /// VMT +0x38, 0x41e6f88 ("TBOaudio.TGIRprocess - toplevel"): IR code (format, link, unit, key). Volume
    /// (0x60/0x64), sound menu (0x44 …, then 0x32/0x34/0x70/0x71 balance, 0x1E/0x1F/0x72/0x73 value, 0x0B store,
    /// 0x58/0x7F close), otherwise mute (0x0D). Meaning of the key codes not confirmed (Assumption: Beo4).
    /// </summary>
    void TGIRprocess(const std::vector<uint8_t>& ir);

    /// <summary>
    /// VMT +0x3c, 0x41e7404 (name not confirmed in the original; post office event +0x68): sound telegram of the box, service
    /// unchecked (INF and RDS). Take over Sound/UserSound (always +0x38 and +0x58, +0x50 on a new volume),
    /// HeadPhoneSwitch, HeadPhoneMute.
    /// </summary>
    void SoundTelegram(TObject* sender, UsbObject obj, const std::vector<uint8_t>& d);

    // ---- State ----

    /// <summary>
    /// VMT +0x40, 0x41e760c ("TBOaudio.Initialize"): only with USB. Headphones and speakers muted, power supply off, audio
    /// inactive (WR/Device 01), SoundSw remembered as 0,0,0,1, then query the headphone jack (RD/HeadPhoneSwitch).
    /// The branch for audio active after that is dead code (+0x76 just cleared).
    /// </summary>
    void Initialize();

    /// <summary>VMT +0x44, 0x41e76fc (name not confirmed in the original): like Initialize without RD/HeadPhoneSwitch.</summary>
    void Uninitialize();

    /// <summary>VMT +0x48, 0x41e77b8 (name not confirmed in the original): RD/Sound, only with audio active.</summary>
    void RequestSound();

    /// <summary>VMT +0x4c, 0x41e77d4 (name not confirmed in the original): RD/HeadPhoneSwitch.</summary>
    void RequestHeadphoneSwitch();

    // ---- Setter methods ----

    /// <summary>
    /// VMT +0x50, 0x41e7c64: one step louder; at most every 20 ms (+0x90); within 150 ms (+0x94) with variant
    /// the fast step 82, otherwise 80.
    /// </summary>
    void VolumeUp();

    /// <summary>VMT +0x54, 0x41e7cec: like VolumeUp without the 20 ms lock; fast 83, otherwise 81.</summary>
    void VolumeDn();

    /// <summary>VMT +0x58, 0x41e7d64: Bass +.</summary>
    void BassUp();

    /// <summary>VMT +0x5c, 0x41e7d88: Bass −.</summary>
    void BassDn();

    /// <summary>VMT +0x60, 0x41e7dac: Treble +.</summary>
    void TrebleUp();

    /// <summary>VMT +0x64, 0x41e7dd0: Treble −.</summary>
    void TrebleDn();

    /// <summary>VMT +0x68, 0x41e7df4: Balance +.</summary>
    void BalanceUp();

    /// <summary>VMT +0x6c, 0x41e7e18: Balance −.</summary>
    void BalanceDn();

    /// <summary>0x41e77ec: volume within range (unsigned); without variant even; above 0 unmute first.</summary>
    void VolumeChange(uint8_t value);

    /// <summary>0x41e7830: balance within range (signed).</summary>
    void BalanceChange(uint8_t value);

    /// <summary>0x41e7860.</summary>
    void BassChange(uint8_t value);

    /// <summary>0x41e7890.</summary>
    void TrebleChange(uint8_t value);

    /// <summary>0x41e78c0: on = 0xFF, off = 0x00.</summary>
    void LoudnessChange(bool on);

    /// <summary>
    /// VMT +0x70, 0x41e7904: combined telegram Sound, only with audio active. Volume, treble and bass outside the range
    /// replaced by the remembered ones (balance unchecked); without variant even volume; loudness as bit 7.
    /// </summary>
    void SetSound(int volume, int balance, int bass, int treble, bool loudness);

    /// <summary>
    /// VMT +0x74, 0x41e79b4: store sound as start values (DefaultVolume …), only with audio active and unmuted speakers
    /// or headphones; otherwise warning 0x2E.
    /// </summary>
    void SaveDefaults();

    /// <summary>VMT +0x78, 0x41e7af0: read start values, remember volume, combined telegram.</summary>
    void LoadDefaults();

    /// <summary>0x41e7bdc (name not confirmed in the original): set only the source of SoundSw anew (TSystem, PC proxies).</summary>
    void SetSoundSwSource(uint8_t source);

    /// <summary>
    /// VMT +0x7c, 0x41e7bf8: set SoundSw: byte 0 source (4 Master Link, 1 PC input, 0xFF = do not remember source),
    /// byte 1 distribute, byte 2, byte 3 mute.
    /// </summary>
    void SetSoundSw(uint8_t source, uint8_t distribute, uint8_t data, uint8_t mute);

    /// <summary>0x41e7e3c: headphones mute; from firmware 0x27 HeadPhoneMute m, before that inverted.</summary>
    void SetHeadphoneMute(bool mute);

    /// <summary>VMT +0x84, 0x41e7e94: like SetHeadphoneMute, then event +0x48.</summary>
    void SetHeadphoneMuteNotify(bool mute);

    /// <summary>0x41e7efc: speaker power supply on (PowerLink FF) or off (00).</summary>
    void SetPowerLinkPower(bool on);

    /// <summary>0x41e7fe8: speakers muted (PowerLink 80) or unmuted (81).</summary>
    void SetSpeakerMute(bool mute);

    /// <summary>VMT +0x80, 0x41e8038: like SetSpeakerMute, then events +0x40 and +0x58.</summary>
    void SetSpeakerMuteNotify(bool mute);

    /// <summary>0x41e80a8: box audio on (WR/Device 00) or off (01), always sent.</summary>
    void SetSoundActive(bool active);

    /// <summary>0x41e8120: empty (caller in TSystem for video sources). Name not confirmed in the original.</summary>
    void VideoSourceSelected() {}

private:
    // 0x41e6d48 (name not confirmed in the original).
    void DoChanged();

    void Send(UsbObject obj, std::initializer_list<uint8_t> data);

    uint16_t Firmware();

    // 0x41e6e48: clear display text.
    void OnDisplayTimer();

    // 0x41e6e6c: close sound menu.
    void OnAdjustTimer();

    // 0x41e6e94 (name not confirmed in the original): unmute speakers or headphones before a volume change.
    void UnmuteBeforeVolume();

    void Illegal();

    void SendIfActive(UsbObject obj, uint8_t value);

    static uint8_t At(const std::vector<uint8_t>& d, size_t i);

    TMLsystem* system;              // +0x24
    TMLserverSettings& registry;    // +0x78 (Registry key "\SOFTWARE\Bang & Olufsen\BeoLink PC")
    TTimer adjustTimer;             // +0x7c
    TTimer displayTimer;            // +0x80
    uint32_t lastVolumeTick = 0;    // +0x8c
    uint32_t minVolumeInterval = 0; // +0x90
    uint32_t fastVolumeInterval = 0; // +0x94

    int FVolume = 0;
    int FBalance = 0;
    int FBass = 0;
    int FTreble = 0;
    bool FLoudness = false;
    uint8_t FVolumeMin = 0;
    uint8_t FVolumeMax = 0;
    int8_t FBalanceMin = 0;
    int8_t FBalanceMax = 0;
    int8_t FBassMin = 0;
    int8_t FBassMax = 0;
    int8_t FTrebleMin = 0;
    int8_t FTrebleMax = 0;
    bool FUserSound = false;
    uint8_t FSoundSwSource = 0;
    uint8_t FSoundSwDistribute = 0;
    uint8_t FSoundSwData = 0;
    uint8_t FSoundSwMute = 0;
    bool FHeadphonePlugged = false;
    bool FHeadphoneMute = false;
    bool FPowerLinkPower = false;
    bool FSpeakerMute = false;
    bool FSoundActive = false;
    bool FVersion = false;
    uint8_t FAdjustMode = 0;
    std::string FDisplayText;
    int FMixerMuteTime = 0;
    int FMixerPriority = 0;
};

} // namespace mlsrv
