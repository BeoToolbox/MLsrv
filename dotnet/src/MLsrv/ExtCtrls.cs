namespace MLsrv;

/// <summary>
/// Rebuild of the VCL class TTimer (Delphi unit ExtCtrls), which the original uses everywhere for wait times:
/// periodic while <see cref="Enabled"/>; enabling, a new Interval or a new handler restarts the wait time
/// (VCL UpdateTimer). Like VCL timers in the main thread, the handlers here run only in the thread that calls
/// <see cref="ProcessTimers"/> (the box thread of the host, TMLserverControl in MLsrvControl). Defaults as in VCL: Interval 1000, Enabled on.
/// </summary>
public sealed class TTimer
{
    // All running timers with their next due time (Environment.TickCount64).
    private static readonly Dictionary<TTimer, long> running = [];

    private int interval = 1000;
    private bool enabled = true;
    private Action? onTimer;

    public int Interval
    {
        get => interval;
        set
        {
            if (value == interval)
                return;
            interval = value;
            UpdateTimer();
        }
    }

    public bool Enabled
    {
        get => enabled;
        set
        {
            if (value == enabled)
                return;
            enabled = value;
            UpdateTimer();
        }
    }

    /// <summary>Free numeric value like TComponent.Tag (TFunctionKey counts repetitions with it).</summary>
    public int Tag { get; set; }

    public Action? OnTimer
    {
        get => onTimer;
        set
        {
            onTimer = value;
            UpdateTimer();
        }
    }

    // VCL: timer runs only with Interval ≠ 0, Enabled and a handler; every change restarts it.
    private void UpdateTimer()
    {
        lock (running)
        {
            running.Remove(this);
            if (interval != 0 && enabled && onTimer is not null)
                running[this] = Environment.TickCount64 + interval;
        }
    }

    /// <summary>Time (Environment.TickCount64) at which the next timer is due; null if none is running.</summary>
    public static long? NextDue
    {
        get
        {
            lock (running)
                return running.Count == 0 ? null : running.Values.Min();
        }
    }

    /// <summary>
    /// Fire all timers due up to <paramref name="now"/> (like WM_TIMER), earliest first. A handler that
    /// switches timers takes effect immediately: timers switched off are no longer fired in this pass.
    /// </summary>
    public static void ProcessTimers(long now)
    {
        List<TTimer> due;
        lock (running)
            due = [.. running.Where(t => t.Value <= now).OrderBy(t => t.Value).Select(t => t.Key)];
        foreach (var timer in due)
        {
            lock (running)
            {
                if (!running.TryGetValue(timer, out var at) || at > now)
                    continue;
                running[timer] = now + timer.interval;
            }
            timer.onTimer?.Invoke();
        }
    }
}
