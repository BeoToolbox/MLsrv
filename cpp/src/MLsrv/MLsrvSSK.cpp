// C++ port of MLsrvSSK.cs.
#include "MLsrvSSK.h"

#include "HWpstOfc.h"
#include "MLctrSrc.h"
#include "MLgenDev.h"
#include "MLsrvAdm.h"
#include "PCsrc.h"

#include <algorithm>

namespace mlsrv {

TMLserverStateStack::TMLserverStateStack(THWpostOffice* postOffice) : postOffice(postOffice)
{
    if (postOffice == nullptr)
        throw ArgumentException("TMLserverStateStack: PostOffice is nil (Parameter 'postOffice')");
    timer.Interval(17000);
    timer.Enabled(false);
    timer.OnTimer([this] { OnTimer(); });
    FEnabled = true;
}

void TMLserverStateStack::Destroy()
{
    components.clear();
    timer.Enabled(false);
    queue.clear();
}

TMLserverStateStack::~TMLserverStateStack() = default;

void TMLserverStateStack::Register(TMLServerBaseComponentWithState* component)
{
    if (std::find(components.begin(), components.end(), component) == components.end())
        components.push_back(component);
}

void TMLserverStateStack::Push(const TStateRecord& record)
{
    if (!FEnabled)
        return;
    timer.Enabled(false);
    queue.push_back(record);
    timer.Enabled(true);
    if (queue.size() == 1 && (!IsBusy() || CanActivate(&record)))
        Next();
}

void TMLserverStateStack::PushFront(const TStateRecord& record)
{
    if (!FEnabled)
        return;
    timer.Enabled(false);
    queue.insert(queue.begin(), record);
    timer.Enabled(true);
    if (queue.size() == 1 && (!IsBusy() || CanActivate(&record)))
        Next();
}

void TMLserverStateStack::Next()
{
    if (!FEnabled || queue.empty())
        return;
    timer.Enabled(false);
    const auto record = queue[0];
    if (IsBusy() && !CanActivate(&record))
    {
        postOffice->Warning(this, 0x2F, "Illegal Pop when busy");
        return;
    }
    queue.erase(queue.begin());
    const auto snapshot = components;
    for (auto component : snapshot)
        component->ActivateParentState(record);
}

void TMLserverStateStack::Clear()
{
    for (auto i = static_cast<int>(queue.size()) - 1; i >= 0; i--)
        queue.erase(queue.begin() + i);
    timer.Enabled(false);
}

void TMLserverStateStack::GetText(std::string& text)
{
    text += std::string("INTERNAL STATE STACK") + (FEnabled ? ":" : " (disabled):") + "\r\n";
    for (const auto& record : queue)
    {
        const std::string stateName = record.State < std::size(TMLServerBaseComponentWithState::StateNames)
            ? TMLServerBaseComponentWithState::StateNames[record.State]
            : "";
        text += ClassName(&NotNull(record.Component)) + ": " + stateName + " ";
        if (dynamic_cast<TPCsources*>(record.Component) != nullptr)
            text += "AdrInitiator=" + std::to_string(record.P1) + " bDev=" + IntToHex(record.P2, 2) + " bDevNextEvent=" +
                IntToHex(record.P3, 2);
        else if (dynamic_cast<TMLcentralSources*>(record.Component) != nullptr)
            text += "Type12Wish=" + std::to_string(record.P1) + " SrcCtrCmd=" + IntToHex(record.P2, 2);
        text += "\r\n";
    }
}

bool TMLserverStateStack::CanActivate(const TStateRecord* record)
{
    auto busy = GetBusyComponent();
    if (busy == nullptr || record == nullptr)
        return true;
    const auto device = dynamic_cast<TMLgenericDevice*>(busy);
    return device != nullptr && device->State() == TMLServerBaseComponentWithState::cStateSourceSelect &&
        dynamic_cast<TPCMLmaster*>(record->Component) != nullptr &&
        record->State == TMLServerBaseComponentWithState::cStateSourceUnselect;
}

bool TMLserverStateStack::IsBusy()
{
    return GetBusyComponent() != nullptr;
}

TMLServerBaseComponentWithState* TMLserverStateStack::GetBusyComponent()
{
    for (auto component : components)
    {
        if (!component->IsBusy())
            continue;
        if (auto admin = dynamic_cast<TMLserverAdmin*>(component))
            return admin->GetBusyObject();
        return component;
    }
    return nullptr;
}

void TMLserverStateStack::OnTimer()
{
    timer.Enabled(false);
    postOffice->Warning(this, 0x33, "States Stack Timeout (Stack Progress is too low)");
    Clear();
    OnTimeout(this);
}

} // namespace mlsrv
