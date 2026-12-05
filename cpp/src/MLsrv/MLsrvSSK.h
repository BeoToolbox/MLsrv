// C++ port of MLsrvSSK.cs.
#pragma once

#include "ExtCtrls.h"
#include "MLsrvBas.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mlsrv {

class THWpostOffice;

/// <summary>
/// Request on the state stack (in the original a 0x14-byte record from GetMem, no class name). The names of the
/// extra bytes come from the stack's text output (0x420ef18): for TPCsources AdrInitiator/bDev/bDevNextEvent,
/// for TMLcentralSources Type12Wish/SrcCtrCmd; otherwise not confirmed.
/// C++ port: the C# record becomes an aggregate (held by value); Component is a non-owning pointer.
/// </summary>
struct TStateRecord
{
    /// <summary>+0: the component the request is meant for.</summary>
    TObject* Component = nullptr;

    /// <summary>+4: state with which the sequence starts.</summary>
    uint8_t State = 0;

    /// <summary>+5: trigger of the request (e.g. IR, Timer, Application).</summary>
    uint8_t Activator = 0;

    /// <summary>+0xC: AdrInitiator or Type12Wish.</summary>
    uint8_t P1 = 0;

    /// <summary>+0xD: bDev or SrcCtrCmd.</summary>
    uint8_t P2 = 0;

    /// <summary>+0xE: bDevNextEvent.</summary>
    uint8_t P3 = 0;

    /// <summary>+0xF.</summary>
    uint8_t P4 = 0;

    /// <summary>+0x10.</summary>
    uint8_t P5 = 0;

    bool operator==(const TStateRecord&) const = default;
};

/// <summary>
/// Original: unit MLsrvSSK, class TMLserverStateStack (method table 0x420ea30, parent class TComponent) –
/// queue of the sequences. Only one sequence runs at a time: a request starts when no registered
/// component is busy; the component calls Next at the end of its sequence. The watchdog timer
/// measures how long a request waits (from Push to the next Next), not the duration of a sequence.
/// </summary>
class MLSRV_CPP_API TMLserverStateStack final : public TObject
{
public:
    /// <summary>+0x30, 0x420eac4.</summary>
    explicit TMLserverStateStack(THWpostOffice* postOffice);
    ~TMLserverStateStack() override;

    /// <summary>Field +0x34: stack accepts requests and starts them.</summary>
    bool Enabled() const { return FEnabled; }
    void Enabled(bool value) { FEnabled = value; }

    /// <summary>Watchdog expired, stack cleared (event +0x40, sender; Admin: 0x42110f8 → ResetStates).</summary>
    TEvent<TObject*> OnTimeout;

    /// <summary>Watchdog time in ms (0x420ef04 / 0x420ef0c; Registry "TimeoutProgressStack").</summary>
    int Timeout() const { return timer.Interval(); }
    void Timeout(int value) { timer.Interval(value); }

    /// <summary>Waiting requests, front one first. Name not confirmed in the original.</summary>
    const std::vector<TStateRecord>& Queue() const { return queue; }

    /// <summary>+0x34, 0x420ebf0: add component if not yet present.</summary>
    void Register(TMLServerBaseComponentWithState* component);

    /// <summary>
    /// +0x38, 0x420ec94: append request at the back; if it is the only one and nobody is busy (or
    /// CanActivate), it starts immediately.
    /// </summary>
    void Push(const TStateRecord& record);

    /// <summary>+0x3c, 0x420ecec: like Push, but insert at the front.</summary>
    void PushFront(const TStateRecord& record);

    /// <summary>
    /// +0x40, 0x420ed44 (name not confirmed in the original): take the front request and offer it to all registered
    /// components. If someone is still busy, the request stays queued (warning 0x2F). The watchdog
    /// stays off afterwards, even if further requests are waiting.
    /// </summary>
    void Next();

    /// <summary>+0x44, 0x420edfc: discard all requests, watchdog off.</summary>
    void Clear();

    /// <summary>+0x48, 0x420ef18: contents of the stack as text.</summary>
    void GetText(std::string& text);

    /// <summary>
    /// +0x4c, 0x420eeb4: may the request start despite a busy component? Only if an ML device is currently
    /// selecting a source (state 1) and the request is meant for TPCMLmaster with state 2 (SourceUnselect).
    /// </summary>
    bool CanActivate(const TStateRecord* record);

    /// <summary>0x420ec14. Name not confirmed in the original.</summary>
    bool IsBusy();

    /// <summary>
    /// 0x420ec28 (name not confirmed in the original): first registered busy component; for the Admin its
    /// busy sub-object (0x4210fd0).
    /// </summary>
    TMLServerBaseComponentWithState* GetBusyComponent();

private:
    // 0x420ee40: watchdog expired.
    void OnTimer();

    THWpostOffice* postOffice;                               // +0x24
    TTimer timer;                                            // +0x28
    std::vector<TStateRecord> queue;                         // +0x2c
    std::vector<TMLServerBaseComponentWithState*> components; // +0x30
    bool FEnabled = false;
};

} // namespace mlsrv
