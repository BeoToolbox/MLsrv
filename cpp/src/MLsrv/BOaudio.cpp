// C++ port of BOaudio.cs.
#include "BOaudio.h"

#include "HWpstOfc.h"
#include "MLsrvAdm.h"
#include "MLsrvTyp.h"
#include "MLsystem.h"

namespace mlsrv {

namespace {
const std::string Key = TMLserverSettings::BeoLinkPC;
}

TBOaudio::TBOaudio(TMLsystem* system, TMLserverSettings& registry) : system(system), registry(registry)
{
    if (system == nullptr)
        throw ArgumentException("TBOaudio.Create: Illegal MLsystem");
    SetVersion(false);
    FBalanceMin = -7;
    FBalanceMax = 7;
    FBassMin = -7;
    FBassMax = 7;
    FTrebleMin = -7;
    FTrebleMax = 7;
    minVolumeInterval = 20;
    fastVolumeInterval = 150;
    adjustTimer.Interval(25000);
    adjustTimer.Enabled(false);
    adjustTimer.OnTimer([this] { OnAdjustTimer(); });
    displayTimer.Interval(10000);
    displayTimer.Enabled(false);
    displayTimer.OnTimer([this] { OnDisplayTimer(); });
    // OpenKey(create): create missing start values.
    if (!registry.ValueExists(Key, "DefaultVolume"))
        registry.WriteInteger(Key, "DefaultVolume", 20);
    if (!registry.ValueExists(Key, "DefaultBalance"))
        registry.WriteInteger(Key, "DefaultBalance", 0);
    if (!registry.ValueExists(Key, "DefaultBass"))
        registry.WriteInteger(Key, "DefaultBass", 0);
    if (!registry.ValueExists(Key, "DefaultTreble"))
        registry.WriteInteger(Key, "DefaultTreble", 0);
    if (!registry.ValueExists(Key, "DefaultLoudness"))
        registry.WriteInteger(Key, "DefaultLoudness", 0);
    FMixerMuteTime = registry.RegReadInt(Key, "MixerMuteTime", 2000);
    FMixerPriority = registry.RegReadInt(Key, "MixerPriority", 100);
}

void TBOaudio::Destroy()
{
    adjustTimer.Enabled(false);
    displayTimer.Enabled(false);
}

void TBOaudio::DoChanged()
{
    OnSound();
}

void TBOaudio::Send(UsbObject obj, std::initializer_list<uint8_t> data)
{
    system->PostOffice().Transmit(UsbService::Wr, obj, data);
}

uint16_t TBOaudio::Firmware()
{
    return system->PostOffice().USBproxy().FirmSWver();
}

void TBOaudio::SetVersion(bool version)
{
    FVersion = version;
    if (version)
    {
        FVolumeMin = 0;
        FVolumeMax = 0x5A;
        FBalanceMin = -9;
        FBalanceMax = 9;
        FBassMin = -6;
        FBassMax = 6;
        FTrebleMin = -6;
        FTrebleMax = 6;
    }
    else
    {
        FVolumeMin = 0;
        FVolumeMax = 0x48;
        FBalanceMin = -7;
        FBalanceMax = 7;
        FBassMin = -7;
        FBassMax = 7;
        FTrebleMin = -7;
        FTrebleMax = 7;
    }
}

void TBOaudio::SetDisplayText(const std::string& text)
{
    if (text == FDisplayText)
        return;
    FDisplayText = text;
    displayTimer.Enabled(false);
    if (!text.empty() && !IsAdjusting())
        displayTimer.Enabled(true);
    DoChanged();
}

void TBOaudio::OnDisplayTimer()
{
    displayTimer.Enabled(false);
    FDisplayText = "";
    DoChanged();
}

void TBOaudio::OnAdjustTimer()
{
    adjustTimer.Enabled(false);
    FAdjustMode = 0;
    SetDisplayText("");
    DoChanged();
}

void TBOaudio::UnmuteBeforeVolume()
{
    if (FPowerLinkPower && FSpeakerMute)
    {
        SetSpeakerMute(false);
        OnSpeakerMute(this, FSpeakerMute);
        OnSpeakerVolume(this);
    }
    if (FHeadphonePlugged && FHeadphoneMute)
    {
        SetHeadphoneMute(false);
        OnHeadphoneMuteChange(this, FHeadphoneMute);
    }
}

void TBOaudio::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.empty() || !system->AcceptAddr(tg[0], false, false))
        return;
    if (tg.size() >= 10 && tg[3] == u8(MlTelegramType::CommandA) && tg[6] == 0 && tg[7] == u8(MlPayload::IrSimulLow) && tg[8] >= 5 &&
        tg[9] == 2)
        TGIRprocess({tg[10], At(tg, 11), At(tg, 13), At(tg, 14)});
}

void TBOaudio::TGIRprocess(const std::vector<uint8_t>& ir)
{
    TraceWriteLine("TBOaudio.TGIRprocess - toplevel");
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    const auto key = ir.at(3);
    if ((ir.at(0) & 0x7F) >= 2)
        return;
    if (!FPowerLinkPower && !FHeadphonePlugged)
        return;
    auto changed = false;
    if (key == 0x60 || key == 0x64)
    {
        UnmuteBeforeVolume();
        TraceWriteLine("TBOaudio.TGIRprocess - perform volup/dw");
        if (key == 0x60)
            VolumeUp();
        else
            VolumeDn();
    }
    if (key == 0x44 || key == 0x48 || key == 0x4D || key == 0x4E || key == 0x4F)
    {
        UnmuteBeforeVolume();
        FAdjustMode = key;
        changed = true;
    }
    if (IsAdjusting())
    {
        switch (key)
        {
            case 0x32:
            case 0x70:
                if (FBalance < FBalanceMax)
                {
                    BalanceChange(u8(FBalance + 1));
                    changed = true;
                    TraceWriteLine("BALANCE-VALUE:=         " + std::to_string(FBalance));
                }
                break;
            case 0x34:
            case 0x71:
                if (FBalance > FBalanceMin)
                {
                    BalanceChange(u8(FBalance - 1));
                    changed = true;
                    TraceWriteLine("BALANCE-VALUE:=         " + std::to_string(FBalance));
                }
                break;
            case 0x1E:
            case 0x72:
                switch (FAdjustMode)
                {
                    case 0x48:
                        LoudnessChange(true);
                        break;
                    case 0x4D:
                        if (FBass < FBassMax)
                            BassChange(u8(FBass + 1));
                        break;
                    case 0x4E:
                        if (FTreble < FTrebleMax)
                            TrebleChange(u8(FTreble + 1));
                        break;
                    default:
                        break;
                }
                changed = true;
                break;
            case 0x1F:
            case 0x73:
                switch (FAdjustMode)
                {
                    case 0x48:
                        LoudnessChange(false);
                        break;
                    case 0x4D:
                        if (FBass > FBassMin)
                            BassChange(u8(FBass - 1));
                        break;
                    case 0x4E:
                        if (FTreble > FTrebleMin)
                            TrebleChange(u8(FTreble - 1));
                        break;
                    default:
                        break;
                }
                changed = true;
                break;
            case 0x0B:
                SaveDefaults();
                SetDisplayText("Stored");
                adjustTimer.Enabled(false);
                FAdjustMode = 0;
                changed = true;
                break;
            case 0x58:
            case u8(Beo4Key::Exit):
                adjustTimer.Enabled(false);
                FAdjustMode = 0;
                SetDisplayText("");
                break;
            default:
                break;
        }
    }
    else
    {
        if (FPowerLinkPower && key == u8(Beo4Key::Mute))
        {
            SetSpeakerMute(!FSpeakerMute);
            if (FSpeakerMute)
            {
                SetDisplayText("Vol --");
                FUserSound = true;
            }
            else
                SetDisplayText("Vol " + std::to_string(FVolume));
            OnSpeakerMute(this, FSpeakerMute);
            OnSpeakerVolume(this);
            changed = true;
        }
        if (FHeadphonePlugged && key == u8(Beo4Key::Mute))
        {
            SetHeadphoneMute(!FHeadphoneMute);
            SetDisplayText(FHeadphoneMute ? "Vol --" : "Vol " + std::to_string(FVolume));
            OnHeadphoneMuteChange(this, FHeadphoneMute);
            changed = true;
        }
    }
    if (changed)
    {
        adjustTimer.Enabled(false);
        adjustTimer.Enabled(true);
    }
}

void TBOaudio::SoundTelegram(TObject* sender, UsbObject obj, const std::vector<uint8_t>& d)
{
    (void)sender;
    switch (obj)
    {
        case UsbObject::Sound:
        case UsbObject::UserSound:
        {
            if (obj == UsbObject::UserSound)
            {
                TraceWriteLine("USER-SOUND DATA RECEIVED..");
                FUserSound = true;
            }
            else
            {
                TraceWriteLine("NORMAL SOUND DATA RECEIVED..");
                FUserSound = false;
            }
            if (d.size() < 4)
            {
                Illegal();
                return;
            }
            const auto old = FVolume;
            FVolume = d[0] & 0x7F;
            FLoudness = (d[0] & 0x80) != 0;
            FBass = static_cast<int8_t>(d[1]);
            FTreble = static_cast<int8_t>(d[2]);
            FBalance = static_cast<int8_t>(d[3]);
            DoChanged();
            if (old != FVolume)
                OnVolume(this);
            OnSpeakerVolume(this);
            break;
        }
        case UsbObject::HeadPhoneSwitch:
            if (d.empty())
            {
                Illegal();
                return;
            }
            FHeadphonePlugged = d[0] != 0;
            if (FSoundActive)
            {
                // With audio active the box switches itself; the original takes that over into its flags.
                FHeadphoneMute = !FHeadphonePlugged;
                FPowerLinkPower = !FHeadphonePlugged;
                FSpeakerMute = FHeadphonePlugged;
            }
            OnHeadphoneSwitch();
            DoChanged();
            break;
        case UsbObject::HeadPhoneMute:
            // The post office does not pass HeadPhoneMute on to here (0x41cbdec); the branch is dead code in the original.
            if (d.empty())
            {
                Illegal();
                return;
            }
            FHeadphoneMute = Firmware() >= 0x27 ? d[0] != 0 : d[0] == 0;
            DoChanged();
            break;
        default:
            break;
    }
}

void TBOaudio::Illegal()
{
    system->Warning(this, 0x2D, "Illegal Sound Telegram");
}

void TBOaudio::Initialize()
{
    TraceWriteLine("TBOaudio.Initialize");
    if (!system->PostOffice().UseUSB())
        return;
    Uninitialize();
    system->PostOffice().Transmit(UsbService::Rd, UsbObject::HeadPhoneSwitch);
}

void TBOaudio::Uninitialize()
{
    if (!system->PostOffice().UseUSB())
        return;
    FHeadphoneMute = true;
    FSpeakerMute = true;
    FPowerLinkPower = false;
    FSoundActive = false;
    Send(UsbObject::Device, {0x01});
    FSoundSwSource = 0;
    FSoundSwDistribute = 0;
    FSoundSwData = 0;
    FSoundSwMute = 1;
}

void TBOaudio::RequestSound()
{
    if (FSoundActive)
        system->PostOffice().Transmit(UsbService::Rd, UsbObject::Sound);
}

void TBOaudio::RequestHeadphoneSwitch()
{
    system->PostOffice().Transmit(UsbService::Rd, UsbObject::HeadPhoneSwitch);
}

void TBOaudio::VolumeUp()
{
    if (!FSoundActive)
        return;
    const auto t = TickCount();
    if (t - lastVolumeTick < minVolumeInterval)
        return;
    UnmuteBeforeVolume();
    Send(UsbObject::Volume, {u8(t - lastVolumeTick <= fastVolumeInterval && FVersion ? 0x82 : 0x80)});
    lastVolumeTick = t;
}

void TBOaudio::VolumeDn()
{
    if (!FSoundActive)
        return;
    const auto t = TickCount();
    UnmuteBeforeVolume();
    Send(UsbObject::Volume, {u8(t - lastVolumeTick <= fastVolumeInterval && FVersion ? 0x83 : 0x81)});
    lastVolumeTick = t;
}

void TBOaudio::BassUp() { SendIfActive(UsbObject::Bass, 0x80); }

void TBOaudio::BassDn() { SendIfActive(UsbObject::Bass, 0x81); }

void TBOaudio::TrebleUp() { SendIfActive(UsbObject::Treble, 0x80); }

void TBOaudio::TrebleDn() { SendIfActive(UsbObject::Treble, 0x81); }

void TBOaudio::BalanceUp() { SendIfActive(UsbObject::Balance, 0x80); }

void TBOaudio::BalanceDn() { SendIfActive(UsbObject::Balance, 0x81); }

void TBOaudio::SendIfActive(UsbObject obj, uint8_t value)
{
    if (FSoundActive)
        Send(obj, {value});
}

void TBOaudio::VolumeChange(uint8_t value)
{
    if (!FSoundActive || value < FVolumeMin || value > FVolumeMax)
        return;
    if (!FVersion)
        value &= 0xFE;
    if (value > 0)
        UnmuteBeforeVolume();
    Send(UsbObject::Volume, {value});
}

void TBOaudio::BalanceChange(uint8_t value)
{
    if (FSoundActive && static_cast<int8_t>(value) >= FBalanceMin && static_cast<int8_t>(value) <= FBalanceMax)
        Send(UsbObject::Balance, {value});
}

void TBOaudio::BassChange(uint8_t value)
{
    if (FSoundActive && static_cast<int8_t>(value) >= FBassMin && static_cast<int8_t>(value) <= FBassMax)
        Send(UsbObject::Bass, {value});
}

void TBOaudio::TrebleChange(uint8_t value)
{
    if (FSoundActive && static_cast<int8_t>(value) >= FTrebleMin && static_cast<int8_t>(value) <= FTrebleMax)
        Send(UsbObject::Treble, {value});
}

void TBOaudio::LoudnessChange(bool on)
{
    SendIfActive(UsbObject::Loudness, u8(on ? 0xFF : 0x00));
}

void TBOaudio::SetSound(int volume, int balance, int bass, int treble, bool loudness)
{
    if (!FSoundActive)
        return;
    auto v = u8(volume);
    if (v < FVolumeMin || v > FVolumeMax)
        v = u8(FVolume);
    auto t = static_cast<int8_t>(treble);
    if (t < FTrebleMin || t > FTrebleMax)
        t = static_cast<int8_t>(FTreble);
    auto b = static_cast<int8_t>(bass);
    if (b < FBassMin || b > FBassMax)
        b = static_cast<int8_t>(FBass);
    const auto first = u8((FVersion ? v : v & 0xFE) | (loudness ? 0x80 : 0));
    Send(UsbObject::Sound, {first, u8(b), u8(t), u8(balance)});
}

void TBOaudio::SaveDefaults()
{
    if (FSoundActive && ((FPowerLinkPower && !FSpeakerMute) || (FHeadphonePlugged && !FHeadphoneMute)))
    {
        registry.WriteInteger(Key, "DefaultVolume", u8(FVolume));
        registry.WriteInteger(Key, "DefaultBalance", FBalance);
        registry.WriteInteger(Key, "DefaultBass", FBass);
        registry.WriteInteger(Key, "DefaultTreble", FTreble);
        registry.WriteInteger(Key, "DefaultLoudness", FLoudness ? 1 : 0);
    }
    else
        system->Warning(this, 0x2E, "Sound defaults can only be saved if Sound is ON");
}

void TBOaudio::LoadDefaults()
{
    const auto volume = registry.ReadInteger(Key, "DefaultVolume");
    const auto balance = registry.ReadInteger(Key, "DefaultBalance");
    const auto bass = registry.ReadInteger(Key, "DefaultBass");
    const auto treble = registry.ReadInteger(Key, "DefaultTreble");
    const auto loudness = registry.ReadInteger(Key, "DefaultLoudness") != 0;
    FVolume = u8(volume);
    SetSound(volume, balance, bass, treble, loudness);
}

void TBOaudio::SetSoundSwSource(uint8_t source)
{
    SetSoundSw(source, FSoundSwDistribute, FSoundSwData, FSoundSwMute);
}

void TBOaudio::SetSoundSw(uint8_t source, uint8_t distribute, uint8_t data, uint8_t mute)
{
    if (FSoundActive)
        Send(UsbObject::SoundSw, {source, distribute, data, mute});
    if (source != 0xFF)
        FSoundSwSource = source;
    FSoundSwDistribute = distribute;
    FSoundSwData = data;
    FSoundSwMute = mute;
    DoChanged();
}

void TBOaudio::SetHeadphoneMute(bool mute)
{
    if (FSoundActive)
        Send(UsbObject::HeadPhoneMute, {u8(Firmware() >= 0x27 ? (mute ? 1 : 0) : (mute ? 0 : 1))});
    FHeadphoneMute = mute;
    DoChanged();
}

void TBOaudio::SetHeadphoneMuteNotify(bool mute)
{
    SetHeadphoneMute(mute);
    OnHeadphoneMuteChange(this, mute);
}

void TBOaudio::SetPowerLinkPower(bool on)
{
    if (FSoundActive)
        Send(UsbObject::PowerLink, {u8(on ? 0xFF : 0x00)});
    FPowerLinkPower = on;
    TraceWriteLine(std::string("We now set FfPowerLinkPower : ") + (on ? "1" : "0"));
    DoChanged();
}

void TBOaudio::SetSpeakerMute(bool mute)
{
    if (FSoundActive)
        Send(UsbObject::PowerLink, {u8(mute ? 0x80 : 0x81)});
    FSpeakerMute = mute;
    DoChanged();
}

void TBOaudio::SetSpeakerMuteNotify(bool mute)
{
    SetSpeakerMute(mute);
    OnSpeakerMute(this, mute);
    OnSpeakerVolume(this);
}

void TBOaudio::SetSoundActive(bool active)
{
    Send(UsbObject::Device, {u8(active ? 0x00 : 0x01)});
    FSoundActive = active;
    DoChanged();
}

uint8_t TBOaudio::At(const std::vector<uint8_t>& d, size_t i)
{
    return i < d.size() ? d[i] : 0;
}

} // namespace mlsrv
