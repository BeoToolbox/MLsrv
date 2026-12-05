// C++ port of ExtCtrls.cs.
#include "ExtCtrls.h"

#include <algorithm>
#include <mutex>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

namespace mlsrv {

int64_t TickCount64()
{
    // As .NET: GetTickCount64 on Windows, CLOCK_MONOTONIC elsewhere. The host passes this time to ProcessTimers
    // (mlsrv.h), so both MLsrv builds (C# and C++) must use the same clock.
#if defined(_WIN32)
    return static_cast<int64_t>(GetTickCount64());
#else
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<int64_t>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
#endif
}

uint32_t TickCount()
{
    return static_cast<uint32_t>(TickCount64());
}

namespace {

// C++ port: all running timers with their next due time (TickCount64). Emulates the enumeration order of the
// .NET Dictionary<TTimer, long> of the C# (slots in insertion order, a removed slot is reused by the next Add, LIFO),
// because ProcessTimers fires timers with the same due time in that order.
struct RunningTimers
{
    struct Entry
    {
        TTimer* timer = nullptr;
        int64_t due = 0;
    };

    std::mutex mutex;
    std::vector<Entry> entries;   // timer == nullptr: free slot
    std::vector<size_t> freeList; // free slots, last freed first

    Entry* Find(const TTimer* timer)
    {
        for (auto& entry : entries)
        {
            if (entry.timer == timer)
                return &entry;
        }
        return nullptr;
    }

    void Remove(const TTimer* timer)
    {
        for (size_t i = 0; i < entries.size(); i++)
        {
            if (entries[i].timer == timer)
            {
                entries[i].timer = nullptr;
                freeList.push_back(i);
                return;
            }
        }
    }

    void Set(TTimer* timer, int64_t due)
    {
        if (auto entry = Find(timer))
        {
            entry->due = due;
            return;
        }
        if (!freeList.empty())
        {
            const auto slot = freeList.back();
            freeList.pop_back();
            entries[slot] = Entry{timer, due};
            return;
        }
        entries.push_back(Entry{timer, due});
    }
};

RunningTimers& running()
{
    static RunningTimers instance;
    return instance;
}

} // namespace

TTimer::~TTimer()
{
    auto& r = running();
    std::lock_guard<std::mutex> lock(r.mutex);
    r.Remove(this);
}

void TTimer::Interval(int value)
{
    if (value == interval)
        return;
    interval = value;
    UpdateTimer();
}

void TTimer::Enabled(bool value)
{
    if (value == enabled)
        return;
    enabled = value;
    UpdateTimer();
}

void TTimer::OnTimer(std::function<void()> value)
{
    {
        auto& r = running();
        std::lock_guard<std::mutex> lock(r.mutex);
        onTimer = std::move(value);
    }
    UpdateTimer();
}

void TTimer::UpdateTimer()
{
    auto& r = running();
    std::lock_guard<std::mutex> lock(r.mutex);
    r.Remove(this);
    if (interval != 0 && enabled && onTimer)
        r.Set(this, TickCount64() + interval);
}

std::optional<int64_t> TTimer::NextDue()
{
    auto& r = running();
    std::lock_guard<std::mutex> lock(r.mutex);
    std::optional<int64_t> result;
    for (const auto& entry : r.entries)
    {
        if (entry.timer != nullptr && (!result || entry.due < *result))
            result = entry.due;
    }
    return result;
}

void TTimer::ProcessTimers(int64_t now)
{
    auto& r = running();
    std::vector<RunningTimers::Entry> due;
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        for (const auto& entry : r.entries)
        {
            if (entry.timer != nullptr && entry.due <= now)
                due.push_back(entry);
        }
    }
    std::stable_sort(due.begin(), due.end(), [](const auto& a, const auto& b) { return a.due < b.due; });
    for (const auto& item : due)
    {
        std::function<void()> handler;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            auto entry = r.Find(item.timer);
            if (entry == nullptr || entry->due > now)
                continue;
            entry->due = now + item.timer->interval;
            // C++ port: the handler is copied under the lock, so a timer destroyed by another thread is not touched afterwards.
            handler = item.timer->onTimer;
        }
        if (handler)
            handler();
    }
}

} // namespace mlsrv
