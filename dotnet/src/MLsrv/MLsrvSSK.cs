namespace MLsrv;

/// <summary>
/// Request on the state stack (in the original a 0x14-byte record from GetMem, no class name). The names of the
/// extra bytes come from the stack's text output (0x420ef18): for TPCsources AdrInitiator/bDev/bDevNextEvent,
/// for TMLcentralSources Type12Wish/SrcCtrCmd; otherwise not confirmed.
/// </summary>
/// <param name="Component">+0: the component the request is meant for.</param>
/// <param name="State">+4: state with which the sequence starts.</param>
public sealed record TStateRecord(object Component, byte State)
{
    /// <summary>+5: trigger of the request (e.g. IR, Timer, Application).</summary>
    public byte Activator { get; init; }

    /// <summary>+0xC: AdrInitiator or Type12Wish.</summary>
    public byte P1 { get; init; }

    /// <summary>+0xD: bDev or SrcCtrCmd.</summary>
    public byte P2 { get; init; }

    /// <summary>+0xE: bDevNextEvent.</summary>
    public byte P3 { get; init; }

    /// <summary>+0xF.</summary>
    public byte P4 { get; init; }

    /// <summary>+0x10.</summary>
    public byte P5 { get; init; }
}

/// <summary>
/// Original: unit MLsrvSSK, class TMLserverStateStack (method table 0x420ea30, parent class TComponent) –
/// queue of the sequences. Only one sequence runs at a time: a request starts when no registered
/// component is busy; the component calls <see cref="Next"/> at the end of its sequence. The watchdog timer
/// measures how long a request waits (from Push to the next Next), not the duration of a sequence.
/// </summary>
public sealed class TMLserverStateStack
{
    private readonly THWpostOffice postOffice;          // +0x24
    private readonly TTimer timer;                      // +0x28
    private readonly List<TStateRecord> queue = [];     // +0x2c
    private readonly List<TMLServerBaseComponentWithState> components = []; // +0x30

    /// <summary>+0x30, 0x420eac4.</summary>
    public TMLserverStateStack(THWpostOffice postOffice)
    {
        this.postOffice = postOffice ?? throw new ArgumentNullException(nameof(postOffice), "TMLserverStateStack: PostOffice is nil");
        timer = new TTimer { Interval = 17000, Enabled = false, OnTimer = OnTimer };
        Enabled = true;
    }

    /// <summary>
    /// Destructor 0x420eba4: free the component list (+0x30), the timer (+0x28) and the queue (+0x2c).
    /// </summary>
    public void Destroy()
    {
        components.Clear();
        timer.Enabled = false;
        queue.Clear();
    }

    /// <summary>Field +0x34: stack accepts requests and starts them.</summary>
    public bool Enabled { get; set; }

    /// <summary>Watchdog expired, stack cleared (event +0x40, sender; Admin: 0x42110f8 → ResetStates).</summary>
    public event Action<object>? OnTimeout;

    /// <summary>Watchdog time in ms (0x420ef04 / 0x420ef0c; Registry "TimeoutProgressStack").</summary>
    public int Timeout
    {
        get => timer.Interval;
        set => timer.Interval = value;
    }


    /// <summary>+0x34, 0x420ebf0: add component if not yet present.</summary>
    public void Register(TMLServerBaseComponentWithState component)
    {
        if (!components.Contains(component))
            components.Add(component);
    }

    /// <summary>
    /// +0x38, 0x420ec94: append request at the back; if it is the only one and nobody is busy (or
    /// <see cref="CanActivate"/>), it starts immediately.
    /// </summary>
    public void Push(TStateRecord record)
    {
        if (!Enabled)
            return;
        timer.Enabled = false;
        queue.Add(record);
        timer.Enabled = true;
        if (queue.Count == 1 && (!IsBusy() || CanActivate(record)))
            Next();
    }

    /// <summary>+0x3c, 0x420ecec: like <see cref="Push"/>, but insert at the front.</summary>
    public void PushFront(TStateRecord record)
    {
        if (!Enabled)
            return;
        timer.Enabled = false;
        queue.Insert(0, record);
        timer.Enabled = true;
        if (queue.Count == 1 && (!IsBusy() || CanActivate(record)))
            Next();
    }

    /// <summary>
    /// +0x40, 0x420ed44 (name not confirmed in the original): take the front request and offer it to all registered
    /// components. If someone is still busy, the request stays queued (warning 0x2F). The watchdog
    /// stays off afterwards, even if further requests are waiting.
    /// </summary>
    public void Next()
    {
        if (!Enabled || queue.Count == 0)
            return;
        timer.Enabled = false;
        var record = queue[0];
        if (IsBusy() && !CanActivate(record))
        {
            postOffice.Warning(this, 0x2F, "Illegal Pop when busy");
            return;
        }
        queue.RemoveAt(0);
        foreach (var component in components.ToArray())
            component.ActivateParentState(record);
    }

    /// <summary>+0x44, 0x420edfc: discard all requests, watchdog off.</summary>
    public void Clear()
    {
        for (var i = queue.Count - 1; i >= 0; i--)
            queue.RemoveAt(i);
        timer.Enabled = false;
    }

    /// <summary>+0x48, 0x420ef18: contents of the stack as text.</summary>
    public void GetText(ref string text)
    {
        text += "INTERNAL STATE STACK" + (Enabled ? ":" : " (disabled):") + "\r\n";
        foreach (var record in queue)
        {
            var stateName = record.State < TMLServerBaseComponentWithState.StateNames.Length
                ? TMLServerBaseComponentWithState.StateNames[record.State]
                : "";
            text += record.Component.GetType().Name + ": " + stateName + " ";
            if (record.Component is TPCsources)
                text += $"AdrInitiator={record.P1} bDev={record.P2:X2} bDevNextEvent={record.P3:X2}";
            else if (record.Component is TMLcentralSources)
                text += $"Type12Wish={record.P1} SrcCtrCmd={record.P2:X2}";
            text += "\r\n";
        }
    }

    /// <summary>
    /// +0x4c, 0x420eeb4: may the request start despite a busy component? Only if an ML device is currently
    /// selecting a source (state 1) and the request is meant for TPCMLmaster with state 2 (SourceUnselect).
    /// </summary>
    public bool CanActivate(TStateRecord? record)
    {
        var busy = GetBusyComponent();
        if (busy is null || record is null)
            return true;
        return busy is TMLgenericDevice { State: TMLServerBaseComponentWithState.cStateSourceSelect }
            && record.Component is TPCMLmaster && record.State == TMLServerBaseComponentWithState.cStateSourceUnselect;
    }

    /// <summary>0x420ec14. Name not confirmed in the original.</summary>
    public bool IsBusy() => GetBusyComponent() is not null;

    /// <summary>
    /// 0x420ec28 (name not confirmed in the original): first registered busy component; for the Admin its
    /// busy sub-object (0x4210fd0).
    /// </summary>
    public TMLServerBaseComponentWithState? GetBusyComponent()
    {
        foreach (var component in components)
        {
            if (!component.IsBusy())
                continue;
            return component is TMLserverAdmin admin ? admin.GetBusyObject() : component;
        }
        return null;
    }

    // 0x420ee40: watchdog expired.
    private void OnTimer()
    {
        timer.Enabled = false;
        postOffice.Warning(this, 0x33, "States Stack Timeout (Stack Progress is too low)");
        Clear();
        OnTimeout?.Invoke(this);
    }
}
