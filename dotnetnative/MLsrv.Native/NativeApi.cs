using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using MLsrv;

namespace MLsrvNative;

/// <summary>
/// C interface of MLsrv (mlsrv.h): one function per method the BeoIpc layer of the original BeoIpcML calls in the ML
/// units. Classes become opaque handles. Every call is posted to the box thread; callbacks arrive from it.
/// </summary>
internal static unsafe class NativeApi
{
    private sealed class Session
    {
        public required TMLserverAdmin Admin;
        public required TMLserverSettings Settings;
        public readonly Dictionary<object, nint> Handles = [];
        public void* Context;
        public delegate* unmanaged[Cdecl]<void*, int, void> Connected;
        public delegate* unmanaged[Cdecl]<void*, byte, void> Source;
        public delegate* unmanaged[Cdecl]<void*, void> Sound;
        public delegate* unmanaged[Cdecl]<void*, int, byte*, void> Warning;
        public delegate* unmanaged[Cdecl]<void*, byte*, byte*, int, void> Telegram;
    }

    private sealed record DeviceRef(Session Session, object Device);

    private static Session S(nint admin) => (Session)GCHandle.FromIntPtr(admin).Target!;

    private static void Post(nint admin, Action<TMLserverAdmin> action)
    {
        var a = S(admin).Admin;
        a.Post(() => action(a));
    }

    private static T? Device<T>(nint device) where T : class =>
        device == 0 ? null : (T)((DeviceRef)GCHandle.FromIntPtr(device).Target!).Device;

    private static void Post<T>(nint device, Action<T> action) where T : class
    {
        if (device == 0)
            return;
        var r = (DeviceRef)GCHandle.FromIntPtr(device).Target!;
        var d = (T)r.Device;
        r.Session.Admin.Post(() => action(d));
    }

    // One handle per device, freed with the session.
    private static nint Handle(Session session, object? device)
    {
        if (device is null)
            return 0;
        lock (session.Handles)
        {
            if (!session.Handles.TryGetValue(device, out var handle))
                session.Handles[device] = handle = GCHandle.ToIntPtr(GCHandle.Alloc(new DeviceRef(session, device)));
            return handle;
        }
    }

    private static string Text(byte* text) => Marshal.PtrToStringUTF8((nint)text) ?? "";

    private static int Int(bool value) => value ? 1 : 0;

    // ---- TMLserverAdmin ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Create", CallConvs = [typeof(CallConvCdecl)])]
    public static nint Create(int debug, int debugAll, int useUsb, int useGrayBox, ushort delayInitialise, byte lastLegalAdr,
        int localTvAvailable, int forceType2, byte systemConfiguration, byte internetSwitch, byte optionsProgramming,
        int disablePcNavigator, int fKeyBox)
    {
        var settings = new TMLserverSettings();
        var admin = new TMLserverAdmin(debug != 0, debugAll != 0, useUsb != 0, useGrayBox != 0, delayInitialise, 1, lastLegalAdr,
            localTvAvailable != 0, forceType2 != 0, systemConfiguration, internetSwitch, optionsProgramming,
            disablePcNavigator != 0, fKeyBox != 0, settings);
        var s = new Session { Admin = admin, Settings = settings };
        admin.PostOffice.OnConnectedChanged += _ =>
        {
            if (s.Connected != null)
                s.Connected(s.Context, Int(admin.PostOffice.Connected));
        };
        admin.CentralSources.OnActiveSourceChange += (_, source) =>
        {
            if (s.Source != null)
                s.Source(s.Context, source);
        };
        admin.BOaudio.OnSound += () =>
        {
            if (s.Sound != null)
                s.Sound(s.Context);
        };
        admin.PostOffice.OnWarning += (_, code, text) =>
        {
            if (s.Warning == null)
                return;
            var p = Marshal.StringToCoTaskMemUTF8(text);
            s.Warning(s.Context, code, (byte*)p);
            Marshal.FreeCoTaskMem(p);
        };
        admin.PostOffice.USBproxy.Telegram += (direction, bytes) =>
        {
            if (s.Telegram == null)
                return;
            var p = Marshal.StringToCoTaskMemUTF8(direction);
            fixed (byte* data = bytes)
                s.Telegram(s.Context, (byte*)p, data, bytes.Length);
            Marshal.FreeCoTaskMem(p);
        };
        admin.StartThread();
        return GCHandle.ToIntPtr(GCHandle.Alloc(s));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Destroy", CallConvs = [typeof(CallConvCdecl)])]
    public static void Destroy(nint admin)
    {
        var s = S(admin);
        s.Admin.Dispose();
        foreach (var handle in s.Handles.Values)
            GCHandle.FromIntPtr(handle).Free();
        GCHandle.FromIntPtr(admin).Free();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Start", CallConvs = [typeof(CallConvCdecl)])]
    public static void Start(nint admin) => Post(admin, a => a.Start());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Stop", CallConvs = [typeof(CallConvCdecl)])]
    public static void Stop(nint admin) => Post(admin, a => a.Stop());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetCompatabilityEnabled", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetCompatabilityEnabled(nint admin, int value) => Post(admin, a => a.SetCompatabilityEnabled(value));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_PokeReceiveTGIR", CallConvs = [typeof(CallConvCdecl)])]
    public static void PokeReceiveTGIR(nint admin, byte* hex)
    {
        var text = Text(hex);
        Post(admin, a => a.PokeReceiveTGIR(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_PokeReceiveTGML", CallConvs = [typeof(CallConvCdecl)])]
    public static void PokeReceiveTGML(nint admin, byte* hex)
    {
        var text = Text(hex);
        Post(admin, a => a.PokeReceiveTGML(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SettingWrite", CallConvs = [typeof(CallConvCdecl)])]
    public static void SettingWrite(nint admin, byte* key, byte* name, int value) => S(admin).Settings.Load(Text(key), Text(name), value);

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetCallbacks", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetCallbacks(nint admin, void* context, delegate* unmanaged[Cdecl]<void*, int, void> connected,
        delegate* unmanaged[Cdecl]<void*, byte, void> source, delegate* unmanaged[Cdecl]<void*, void> sound,
        delegate* unmanaged[Cdecl]<void*, int, byte*, void> warning, delegate* unmanaged[Cdecl]<void*, byte*, byte*, int, void> telegram)
    {
        var s = S(admin);
        s.Context = context;
        s.Connected = connected;
        s.Source = source;
        s.Sound = sound;
        s.Warning = warning;
        s.Telegram = telegram;
    }

    // ---- THWpostOffice ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Connected", CallConvs = [typeof(CallConvCdecl)])]
    public static int Connected(nint admin) => Int(S(admin).Admin.PostOffice.Connected);

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Initialised", CallConvs = [typeof(CallConvCdecl)])]
    public static int Initialised(nint admin) => Int(S(admin).Admin.PostOffice.Initialised);

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TransmitMLasText", CallConvs = [typeof(CallConvCdecl)])]
    public static void TransmitMLasText(nint admin, byte* hex)
    {
        var text = Text(hex);
        Post(admin, a => a.PostOffice.TransmitMLasText(text));
    }

    // ---- TMLsystem, TStandby, TMasterExist ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_IsConf1or6WithoutOptionsProgramming", CallConvs = [typeof(CallConvCdecl)])]
    public static int IsConf1or6WithoutOptionsProgramming(nint admin) => Int(S(admin).Admin.MLsystem.IsConf1or6WithoutOptionsProgramming());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_AllStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void AllStandby(nint admin) => Post(admin, a => a.MLsystem.Standby.AllStandby());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SendProductInfo", CallConvs = [typeof(CallConvCdecl)])]
    public static void SendProductInfo(nint admin) => Post(admin, a => a.MLsystem.MasterExist.SendProductInfo());

    // ---- TMLcentralSources ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_FindBySource", CallConvs = [typeof(CallConvCdecl)])]
    public static nint FindBySource(nint admin, byte source)
    {
        var s = S(admin);
        return Handle(s, s.Admin.CentralSources.FindBySource(source));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_GetActiveSource", CallConvs = [typeof(CallConvCdecl)])]
    public static byte GetActiveSource(nint admin) => S(admin).Admin.CentralSources.GetActiveSource();

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_GetActivator", CallConvs = [typeof(CallConvCdecl)])]
    public static byte GetActivator(nint admin) => S(admin).Admin.CentralSources.GetActivator();

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_ListenIn", CallConvs = [typeof(CallConvCdecl)])]
    public static void ListenIn(nint admin, byte activator) => Post(admin, a => a.CentralSources.ListenIn.ListenIn(activator));

    // ---- TMLgenericDevice ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Active", CallConvs = [typeof(CallConvCdecl)])]
    public static int Active(nint device) => Int(Device<TMLgenericDevice>(device)?.Active ?? false);

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Activate", CallConvs = [typeof(CallConvCdecl)])]
    public static void Activate(nint device, byte activator) => Post<TMLgenericDevice>(device, d => d.Activate(activator));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_HardStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void HardStandby(nint device, byte p3, byte p4, byte p5) => Post<TMLgenericDevice>(device, d => d.HardStandby(p3, p4, p5));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SendKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void SendKey(nint device, byte key) => Post<TMLgenericDevice>(device, d => d.SendKey(key));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SendNumber", CallConvs = [typeof(CallConvCdecl)])]
    public static void SendNumber(nint device, byte n) => Post<TMLgenericDevice>(device, d => d.SendNumber(n));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Play", CallConvs = [typeof(CallConvCdecl)])]
    public static void Play(nint device) => Post<TMLgenericDevice>(device, d => d.Play());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Stop_", CallConvs = [typeof(CallConvCdecl)])]
    public static void StopDevice(nint device) => Post<TMLgenericDevice>(device, d => d.Stop());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Wind", CallConvs = [typeof(CallConvCdecl)])]
    public static void Wind(nint device) => Post<TMLgenericDevice>(device, d => d.Wind());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Rewind", CallConvs = [typeof(CallConvCdecl)])]
    public static void Rewind(nint device) => Post<TMLgenericDevice>(device, d => d.Rewind());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_StepUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void StepUp(nint device) => Post<TMLgenericDevice>(device, d => d.StepUp());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_StepDown", CallConvs = [typeof(CallConvCdecl)])]
    public static void StepDown(nint device) => Post<TMLgenericDevice>(device, d => d.StepDown());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_GetLinkBits", CallConvs = [typeof(CallConvCdecl)])]
    public static byte GetLinkBits(nint device) => Device<TMLgenericDevice>(device)?.GetLinkBits() ?? 0;

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetType12", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetType12(nint device, byte mode) => Post<TMLgenericDevice>(device, d => d.SetType12(mode));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_StatusPosition", CallConvs = [typeof(CallConvCdecl)])]
    public static byte StatusPosition(nint device) => Device<TMLgenericDevice>(device)?.StatusPosition ?? 0;

    // ---- TPCgenericDevice ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_PcDevice", CallConvs = [typeof(CallConvCdecl)])]
    public static nint PcDevice(nint admin, byte* name)
    {
        var s = S(admin);
        return Handle(s, s.Admin.PCsources.FindByName(Text(name)));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_LocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static int LocallySelected(nint device) => Int(Device<TPCgenericDevice>(device)?.LocallySelected ?? false);

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_ActivateLocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static void ActivateLocallySelected(nint device, byte activator) => Post<TPCgenericDevice>(device, d => d.ActivateLocallySelected(activator));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_DeactivateLocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static void DeactivateLocallySelected(nint device, int byStandby) => Post<TPCgenericDevice>(device, d => d.DeactivateLocallySelected(byStandby != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetDistributingKeepActivator", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetDistributingKeepActivator(nint device, int value) => Post<TPCgenericDevice>(device, d => d.SetDistributingKeepActivator(value != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetPosition", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetPosition(nint device, byte position) => Post<TPCgenericDevice>(device, d => d.SetPosition(position));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetDisplayText", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetDisplayText(nint device, byte* text)
    {
        var t = Text(text);
        Post<TPCgenericDevice>(device, d => d.SetDisplayText(t));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SendStaticText", CallConvs = [typeof(CallConvCdecl)])]
    public static void SendStaticText(nint device, byte* header, int headerLength, byte* text)
    {
        var h = new ReadOnlySpan<byte>(header, headerLength).ToArray();
        var t = Text(text);
        Post<TPCgenericDevice>(device, d => d.SendStaticText(h, t));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SendNavigatorStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void SendNavigatorStatus(nint device) => Post<TPCgenericDevice>(device, d => d.SendNavigatorStatus());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetSpeakerMode", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetSpeakerMode(nint device, byte mode) => Post<TPCgenericDevice>(device, d => d.SetSpeakerMode(mode));

    // ---- TBOaudio ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_VolumeUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void VolumeUp(nint admin) => Post(admin, a => a.BOaudio.VolumeUp());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_VolumeDn", CallConvs = [typeof(CallConvCdecl)])]
    public static void VolumeDn(nint admin) => Post(admin, a => a.BOaudio.VolumeDn());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_VolumeChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void VolumeChange(nint admin, byte value) => Post(admin, a => a.BOaudio.VolumeChange(value));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_BalanceChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void BalanceChange(nint admin, byte value) => Post(admin, a => a.BOaudio.BalanceChange(value));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_BassChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void BassChange(nint admin, byte value) => Post(admin, a => a.BOaudio.BassChange(value));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TrebleChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TrebleChange(nint admin, byte value) => Post(admin, a => a.BOaudio.TrebleChange(value));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_LoudnessChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void LoudnessChange(nint admin, int on) => Post(admin, a => a.BOaudio.LoudnessChange(on != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetSound", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetSound(nint admin, int volume, int balance, int bass, int treble, int loudness) =>
        Post(admin, a => a.BOaudio.SetSound(volume, balance, bass, treble, loudness != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetSoundSwSource", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetSoundSwSource(nint admin, byte source) => Post(admin, a => a.BOaudio.SetSoundSwSource(source));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetSpeakerMute", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetSpeakerMute(nint admin, int mute) => Post(admin, a => a.BOaudio.SetSpeakerMute(mute != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetSpeakerMuteNotify", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetSpeakerMuteNotify(nint admin, int mute) => Post(admin, a => a.BOaudio.SetSpeakerMuteNotify(mute != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetHeadphoneMute", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetHeadphoneMute(nint admin, int mute) => Post(admin, a => a.BOaudio.SetHeadphoneMute(mute != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SetPowerLinkPower", CallConvs = [typeof(CallConvCdecl)])]
    public static void SetPowerLinkPower(nint admin, int on) => Post(admin, a => a.BOaudio.SetPowerLinkPower(on != 0));

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_VideoSourceSelected", CallConvs = [typeof(CallConvCdecl)])]
    public static void VideoSourceSelected(nint admin) => Post(admin, a => a.BOaudio.VideoSourceSelected());

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Volume", CallConvs = [typeof(CallConvCdecl)])]
    public static int Volume(nint admin) => S(admin).Admin.BOaudio.Volume;

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Balance", CallConvs = [typeof(CallConvCdecl)])]
    public static int Balance(nint admin) => S(admin).Admin.BOaudio.Balance;

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Bass", CallConvs = [typeof(CallConvCdecl)])]
    public static int Bass(nint admin) => S(admin).Admin.BOaudio.Bass;

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Treble", CallConvs = [typeof(CallConvCdecl)])]
    public static int Treble(nint admin) => S(admin).Admin.BOaudio.Treble;

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_Loudness", CallConvs = [typeof(CallConvCdecl)])]
    public static int Loudness(nint admin) => Int(S(admin).Admin.BOaudio.Loudness);

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_SpeakerMute", CallConvs = [typeof(CallConvCdecl)])]
    public static int SpeakerMute(nint admin) => Int(S(admin).Admin.BOaudio.SpeakerMute);
}
