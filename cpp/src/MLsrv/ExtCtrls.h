// C++ port of ExtCtrls.cs.
#pragma once

#include "MLsrvBas.h"

#include <cstdint>
#include <functional>
#include <optional>

namespace mlsrv {

/// <summary>C++ port of Environment.TickCount64: milliseconds of GetTickCount64 (Windows) or CLOCK_MONOTONIC.</summary>
MLSRV_CPP_API int64_t TickCount64();

/// <summary>C++ port of (uint)Environment.TickCount.</summary>
MLSRV_CPP_API uint32_t TickCount();

/// <summary>
/// Rebuild of the VCL class TTimer (Delphi unit ExtCtrls), which the original uses everywhere for wait times:
/// periodic while Enabled; enabling, a new Interval or a new handler restarts the wait time
/// (VCL UpdateTimer). Like VCL timers in the main thread, the handlers here run only in the thread that calls
/// ProcessTimers (the box thread of the host, TMLserverControl in MLsrvControl). Defaults as in VCL: Interval 1000, Enabled on.
/// </summary>
class MLSRV_CPP_API TTimer final
{
public:
    TTimer() = default;
    TTimer(const TTimer&) = delete;
    TTimer& operator=(const TTimer&) = delete;

    /// <summary>C++ port: a destroyed timer leaves the list of running timers (C#: the garbage collector never frees a running timer).</summary>
    ~TTimer();

    int Interval() const { return interval; }
    void Interval(int value);

    bool Enabled() const { return enabled; }
    void Enabled(bool value);

    /// <summary>Free numeric value like TComponent.Tag (TFunctionKey counts repetitions with it).</summary>
    int Tag() const { return FTag; }
    void Tag(int value) { FTag = value; }

    const std::function<void()>& OnTimer() const { return onTimer; }
    void OnTimer(std::function<void()> value);

    /// <summary>Time (TickCount64) at which the next timer is due; empty if none is running.</summary>
    static std::optional<int64_t> NextDue();

    /// <summary>
    /// Fire all timers due up to <paramref name="now"/> (like WM_TIMER), earliest first. A handler that
    /// switches timers takes effect immediately: timers switched off are no longer fired in this pass.
    /// </summary>
    static void ProcessTimers(int64_t now);

private:
    // VCL: timer runs only with Interval != 0, Enabled and a handler; every change restarts it.
    void UpdateTimer();

    int interval = 1000;
    bool enabled = true;
    std::function<void()> onTimer;
    int FTag = 0;
};

} // namespace mlsrv
