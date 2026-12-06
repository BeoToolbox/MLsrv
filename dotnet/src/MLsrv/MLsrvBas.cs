using System.Diagnostics;

namespace MLsrv;

/// <summary>
/// Original: unit MLsrvBas, class TMLServerBaseComponent (method table 0x41c5618, parent class TComponent) –
/// base of all components that use services of <see cref="TMLsystem"/>: debug output and the responses
/// of the master query, LinkLog query and bus key (empty here).
/// Method names of the debug slots not confirmed in the original; the hooks are named like the triggers of the state stack.
/// </summary>
public class TMLServerBaseComponent
{
    /// <summary>TComponent.Name; appears in every debug line.</summary>
    public string Name { get; set; } = "";

    /// <summary>Debug output on (field +0x24).</summary>
    public bool DebugEnabled { get; private set; }

    /// <summary>Verbose debug (field +0x25); callers check it themselves before <see cref="DebugOut"/>.</summary>
    public bool DebugDetail { get; private set; }

    /// <summary>Timestamp (GetTickCount) in debug lines (field +0x26, never set anywhere in the original).</summary>
    public bool DebugTimeStamp { get; set; }

    /// <summary>Debug line (event +0x28, sender and text); without a receiver it goes to OutputDebugString.</summary>
    public event Action<object, string>? OnDebug;

    /// <summary>+0x30, 0x41c57c8: debug on/off; off also switches off verbose debug.</summary>
    public virtual void SetDebug(bool value)
    {
        DebugEnabled = value;
        if (!value)
            DebugDetail = false;
    }

    /// <summary>+0x34, 0x41c57d8.</summary>
    public virtual void SetDebugDetail(bool value) => DebugDetail = value;

    /// <summary>+0x38, 0x41c57dc: "[Ticks: ]Name: Text" to OnDebug, otherwise OutputDebugString; only when debug is on.</summary>
    public virtual void DebugOut(string text)
    {
        if (!DebugEnabled)
            return;
        var line = DebugTimeStamp ? $"{(uint)Environment.TickCount}: {Name}: {text}" : $"{Name}: {text}";
        if (OnDebug is { } handler)
            handler(this, line);
        else
            Trace.WriteLine(line);
    }

    /// <summary>Pass a sub-object's debug line unchanged to OnDebug (e.g. Admin 0x42103f0). Name not confirmed in the original.</summary>
    protected void ForwardDebug(object sender, string text) => OnDebug?.Invoke(sender, text);

    /// <summary>+0x3c, 0x41c58a0: response to the query to the audio master (0xC1). Empty.</summary>
    public virtual void AMexist(bool exists) { }

    /// <summary>+0x40, 0x41c58a4: response to the query to the video master (0xC0). Empty.</summary>
    public virtual void VMexist(bool exists) { }

    /// <summary>+0x44, 0x41c58a8: LinkLog response (sender, reported source, RecordLock). Empty.</summary>
    public virtual void LinkLogReady(byte source, byte a, byte b) { }

    /// <summary>+0x48, 0x41c58b0: LinkLog query without response. Empty.</summary>
    public virtual void LinkLogFail() { }

    /// <summary>+0x4c, 0x41c58b4: bus key granted. Empty.</summary>
    public virtual void KeyGranted() { }

    /// <summary>+0x50, 0x41c58b8: bus key refused. Empty.</summary>
    public virtual void KeyDenied() { }
}

/// <summary>
/// Original: unit MLsrvBas, class TMLServerBaseComponentWithState (method table 0x41c5704) – component with
/// state/substate for the sequences on the state stack <see cref="TMLserverStateStack"/>. The responses of the
/// services become triggers of <see cref="Trigger"/>.
/// The constants follow the confirmed naming pattern cSubStateKeyTransfer/cActionKeyGranted; their values and
/// texts are in the name tables 0x421a678 (state), 0x421a6a0 (substate), 0x421a634 (trigger).
/// </summary>
public class TMLServerBaseComponentWithState : TMLServerBaseComponent
{
    public const byte cStateIdle = 0, cStateSourceSelect = 1, cStateSourceUnselect = 2, cStateListenIn = 3,
        cStateSourceControl = 4, cStateRealHardStandby = 5, cStateHardStandby = 6, cStateSoftStandby = 7,
        cStateAllStandby = 8, cStateShutDown = 9;

    public const byte cSubStateIdle = 0, cSubStateKeyTransfer = 1, cSubStateMasterExist = 2, cSubStateLinkLogQuery = 3,
        cSubStateActiveSourceLogQuery = 4, cSubStateWaitLCSresult = 5, cSubStateWaitUpdSrcUsers = 6,
        cSubStateDisconnectListeners = 7;

    public const byte cActionBegin = 0, cActionKeyGranted = 1, cActionKeyDenied = 2, cActionMasterExist = 3,
        cActionMasterNoExist = 4, cActionLinkLogReady = 5, cActionLinkLogFail = 6, cActionActiveSourceLogReady = 7,
        cActionActiveSourceLogFail = 8, cActionLCSSuccess = 9, cActionLCSLocked = 10, cActionLCSFail = 11,
        cActionUSUSuccess = 12, cActionUSUFail = 13, cActionDisconnectNext = 14, cActionDisconnectFail = 15,
        cActionRecordLock = 16;

    /// <summary>Names of the states (table 0x421a678), e.g. for <see cref="TMLserverStateStack.GetText"/>.</summary>
    public static readonly string[] StateNames =
        ["Idle", "SourceSelect", "SourceUnselect", "ListenIn", "SourceControl", "RealHardStandby", "HardStandby",
         "SoftStandby", "AllStandby", "ShutDown"];

    /// <summary>State (field +0x30).</summary>
    public byte State { get; protected set; }

    /// <summary>Substate (field +0x31).</summary>
    public byte SubState { get; protected set; }

    /// <summary>State or substate has changed (event +0x38, sender).</summary>
    public event Action<object>? OnStateChange;

    /// <summary>+0x3c, 0x41c5908.</summary>
    public override void AMexist(bool exists)
    {
        base.AMexist(exists);
        Trigger(exists ? cActionMasterExist : cActionMasterNoExist, (byte)MlNode.Am, 0, 0);
    }

    /// <summary>+0x40, 0x41c5948.</summary>
    public override void VMexist(bool exists)
    {
        base.VMexist(exists);
        Trigger(exists ? cActionMasterExist : cActionMasterNoExist, (byte)MlNode.Vm, 0, 0);
    }

    /// <summary>+0x44, 0x41c59c0.</summary>
    public override void LinkLogReady(byte source, byte a, byte b)
    {
        base.LinkLogReady(source, a, b);
        Trigger(cActionLinkLogReady, source, a, b);
    }

    /// <summary>+0x48, 0x41c5a00.</summary>
    public override void LinkLogFail()
    {
        base.LinkLogFail();
        Trigger(cActionLinkLogFail, 0, 0, 0);
    }

    /// <summary>+0x4c, 0x41c5988.</summary>
    public override void KeyGranted()
    {
        base.KeyGranted();
        Trigger(cActionKeyGranted, 0, 0, 0);
    }

    /// <summary>+0x50, 0x41c59a4.</summary>
    public override void KeyDenied()
    {
        base.KeyDenied();
        Trigger(cActionKeyDenied, 0, 0, 0);
    }

    /// <summary>+0x54, 0x41c58bc: set only on a change and report OnStateChange.</summary>
    public virtual void SetState(byte state, byte subState)
    {
        if (state == State && subState == SubState)
            return;
        State = state;
        SubState = subState;
        OnStateChange?.Invoke(this);
    }

    /// <summary>
    /// Fire event +0x38 with a different sender (TMLgenericDevice.Reset reports it after the silent reset,
    /// TMLcentralSources passes it on from the devices). Name not confirmed in the original.
    /// </summary>
    protected void DoOnStateChange(object sender) => OnStateChange?.Invoke(sender);

    /// <summary>+0x58, 0x41c5900: step of the state machine (trigger, parameters a, b, c). Empty.</summary>
    public virtual void Trigger(byte action, byte a, byte b, byte c) { }

    /// <summary>+0x5c, 0x41c58e0.</summary>
    public virtual void ResetState() => SetState(cStateIdle, cSubStateIdle);

    /// <summary>+0x60, 0x41c58ec.</summary>
    public virtual bool IsBusy() => State != 0 || SubState != 0;

    /// <summary>+0x64, 0x41c5a1c: the state stack starts a request; every registered component checks whether it is meant for it. Empty.</summary>
    public virtual void ActivateParentState(TStateRecord record) { }
}

/// <summary>
/// Original: unit MLsrvBas, class TMLServerBaseObject (method table 0x41c5b30, parent class TObject) – base of
/// THWpostOffice and TUSBMLproxy: Name (+0x04), Debug (+0x08), DebugAll (+0x09), timestamp (+0x0a), OnDebug (+0x10).
/// Method names not confirmed in the original.
/// </summary>
public class TMLServerBaseObject
{
    /// <summary>+0x0c, 0x41c5b68: Name "MLServerBaseObject", +0x08/+0x09/+0x0a = 0.</summary>
    protected TMLServerBaseObject() { }

    /// <summary>Field +0x04.</summary>
    public string Name { get; protected set; } = "MLServerBaseObject";

    /// <summary>Field +0x08.</summary>
    public bool Debug { get; private set; }

    /// <summary>Field +0x09: verbose texts (callers check it themselves).</summary>
    public bool DebugAll { get; private set; }

    /// <summary>Field +0x0a: GetTickCount before every debug line.</summary>
    public bool DebugTimeStamp { get; set; }

    /// <summary>Event +0x10 (sender, text); without a receiver the line goes to OutputDebugString.</summary>
    public event Action<object, string>? OnDebug;

    /// <summary>VMT +0x00, 0x41c5bfc: off also switches off DebugAll.</summary>
    public virtual void SetDebug(bool value)
    {
        Debug = value;
        if (!value)
            DebugAll = false;
    }

    /// <summary>VMT +0x04, 0x41c5c0c.</summary>
    public virtual void SetDebugAll(bool value) => DebugAll = value;

    /// <summary>VMT +0x08, 0x41c5c10 (DWriteLn): only when debug is on; "[Ticks: ]Name: Text" to OnDebug, otherwise OutputDebugString.</summary>
    public virtual void DWriteLn(string text)
    {
        if (!Debug)
            return;
        var line = DebugTimeStamp ? $"{(uint)Environment.TickCount}: {Name}: {text}" : $"{Name}: {text}";
        if (OnDebug is { } handler)
            handler(this, line);
        else
            Trace.WriteLine(line);
    }

    /// <summary>Pass a sub-object's OnDebug unchanged (prDebug, 0x41cb95c / 0x41cd51c). Name not confirmed in the original.</summary>
    protected void ForwardDebug(object sender, string text) => OnDebug?.Invoke(sender, text);

    /// <summary>Destructor (VMT −4), 0x41c5bd4: only TObject.Destroy, nothing of its own.</summary>
    public virtual void Destroy() { }
}
