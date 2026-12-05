using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using MLsrv;

namespace MLsrvNative;

/// <summary>
/// C interface of MLsrv (mlsrv.h): one function per public member of the public MLsrv classes. Classes become opaque
/// handles. Every call runs synchronously in the thread of the caller; callbacks arrive from the thread that drives
/// TTimer.ProcessTimers and TUSBMLproxy.Poll.
/// </summary>
internal static unsafe class NativeApi
{
    // The handles of the objects reached from one root object (settings or admin), freed with it.
    private sealed class Session
    {
        private readonly Dictionary<object, nint> handles = new(ReferenceEqualityComparer.Instance);
        private readonly Dictionary<(object, string, nint), Slot> slots = [];

        public nint Handle(object target)
        {
            lock (handles)
            {
                if (!handles.TryGetValue(target, out var handle))
                    handles[target] = handle = GCHandle.ToIntPtr(GCHandle.Alloc(new Ref(target, this)));
                return handle;
            }
        }

        // One C callback per event of an object and context; true if the handler still has to be subscribed.
        public bool SetSlot(object target, string name, nint callback, void* context, out Slot slot)
        {
            bool fresh;
            lock (slots)
            {
                fresh = !slots.TryGetValue((target, name, (nint)context), out slot!);
                if (fresh)
                    slots[(target, name, (nint)context)] = slot = new Slot();
            }
            slot.Set(callback, context);
            return fresh;
        }

        public void Free()
        {
            lock (handles)
            {
                foreach (var handle in handles.Values)
                    GCHandle.FromIntPtr(handle).Free();
                handles.Clear();
            }
        }
    }

    private sealed class Slot
    {
        private nint callback;
        private nint context;

        public void Set(nint callback, void* context)
        {
            lock (this)
            {
                this.callback = callback;
                this.context = (nint)context;
            }
        }

        public (nint Callback, nint Context) Get()
        {
            lock (this)
                return (callback, context);
        }
    }

    private sealed record Ref(object Target, Session Session);

    /// <summary>mlsrv_TStateRecord.</summary>
    [StructLayout(LayoutKind.Sequential)]
    internal struct StateRecord
    {
        public nint Component;
        public byte State, Activator, P1, P2, P3, P4, P5;
    }

    private static Ref R(nint handle) => (Ref)GCHandle.FromIntPtr(handle).Target!;

    private static Session S(nint handle) => R(handle).Session;

    private static T Get<T>(nint handle) where T : class => (T)R(handle).Target;

    private static T? GetOrNull<T>(nint handle) where T : class => handle == 0 ? null : Get<T>(handle);

    private static nint Handle(Session session, object? target) => target is null ? 0 : session.Handle(target);

    private static string Text(byte* text) => Marshal.PtrToStringUTF8((nint)text) ?? "";

    private static byte[] Bytes(byte* data, int length) => data == null || length <= 0 ? [] : new ReadOnlySpan<byte>(data, length).ToArray();

    private static int Int(bool value) => value ? 1 : 0;

    private static TStateRecord? Record(StateRecord* record) =>
        record == null
            ? null
            : new TStateRecord(GetOrNull<object>(record->Component)!, record->State)
            {
                Activator = record->Activator, P1 = record->P1, P2 = record->P2, P3 = record->P3, P4 = record->P4, P5 = record->P5,
            };

    // ---- Returned strings and arrays: copy at most size elements, result = number of elements (-1 = null) ----

    private static int CopyText(string? text, byte* buffer, int size)
    {
        if (text is null)
            return -1;
        var bytes = System.Text.Encoding.UTF8.GetBytes(text);
        if (buffer != null && size > 0)
        {
            var n = Math.Min(bytes.Length, size - 1);
            bytes.AsSpan(0, n).CopyTo(new Span<byte>(buffer, n));
            buffer[n] = 0;
        }
        return bytes.Length + 1;
    }

    private static int Copy<T>(IReadOnlyList<T>? values, T* buffer, int size) where T : unmanaged
    {
        if (values is null)
            return -1;
        if (buffer != null)
            for (var i = 0; i < Math.Min(values.Count, size); i++)
                buffer[i] = values[i];
        return values.Count;
    }

    private static int CopyHandles<T>(Session session, IReadOnlyList<T> values, nint* buffer, int size) where T : class
    {
        if (buffer != null)
            for (var i = 0; i < Math.Min(values.Count, size); i++)
                buffer[i] = Handle(session, values[i]);
        return values.Count;
    }

    private static int CopyRecords(Session session, IReadOnlyList<TStateRecord> values, StateRecord* buffer, int size)
    {
        if (buffer != null)
            for (var i = 0; i < Math.Min(values.Count, size); i++)
            {
                var r = values[i];
                buffer[i] = new StateRecord
                {
                    Component = Handle(session, r.Component), State = r.State, Activator = r.Activator,
                    P1 = r.P1, P2 = r.P2, P3 = r.P3, P4 = r.P4, P5 = r.P5,
                };
            }
        return values.Count;
    }

    // ---- TMLServerBaseComponent (MLsrvBas) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_SetDebug", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_SetDebug(nint self, int value)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.SetDebug(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_SetDebugDetail", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_SetDebugDetail(nint self, int value)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.SetDebugDetail(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_DebugOut", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_DebugOut(nint self, byte* text)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.DebugOut(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_AMexist", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_AMexist(nint self, int exists)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.AMexist(exists != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_VMexist", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_VMexist(nint self, int exists)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.VMexist(exists != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_LinkLogReady", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_LinkLogReady(nint self, byte source, byte a, byte b)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.LinkLogReady(source, a, b);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_LinkLogFail", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_LinkLogFail(nint self)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.LinkLogFail();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_KeyGranted", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_KeyGranted(nint self)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.KeyGranted();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_KeyDenied", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_KeyDenied(nint self)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.KeyDenied();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_OnDebug", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_OnDebug(nint self, nint callback, void* context)
    {
        var o = Get<TMLServerBaseComponent>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDebug", callback, context, out var slot))
            return;
        o.OnDebug += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            var p1 = Marshal.StringToCoTaskMemUTF8(a1);
            ((delegate* unmanaged[Cdecl]<void*, nint, byte*, void>)fn)((void*)ctx, Handle(s, a0), (byte*)p1);
            Marshal.FreeCoTaskMem(p1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_get_Name", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseComponent_get_Name(nint self, byte* buffer, int size)
    {
        var o = Get<TMLServerBaseComponent>(self);
        return CopyText(o.Name, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_set_Name", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_set_Name(nint self, byte* value)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.Name = Text(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_get_DebugEnabled", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseComponent_get_DebugEnabled(nint self)
    {
        var o = Get<TMLServerBaseComponent>(self);
        return Int(o.DebugEnabled);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_get_DebugDetail", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseComponent_get_DebugDetail(nint self)
    {
        var o = Get<TMLServerBaseComponent>(self);
        return Int(o.DebugDetail);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_get_DebugTimeStamp", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseComponent_get_DebugTimeStamp(nint self)
    {
        var o = Get<TMLServerBaseComponent>(self);
        return Int(o.DebugTimeStamp);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponent_set_DebugTimeStamp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponent_set_DebugTimeStamp(nint self, int value)
    {
        var o = Get<TMLServerBaseComponent>(self);
        o.DebugTimeStamp = value != 0;
    }

    // ---- TMLServerBaseComponentWithState (MLsrvBas) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_SetState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponentWithState_SetState(nint self, byte state, byte subState)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        o.SetState(state, subState);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_Trigger", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponentWithState_Trigger(nint self, byte action, byte a, byte b, byte c)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        o.Trigger(action, a, b, c);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_ResetState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponentWithState_ResetState(nint self)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        o.ResetState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_IsBusy", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseComponentWithState_IsBusy(nint self)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        return Int(o.IsBusy());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_ActivateParentState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponentWithState_ActivateParentState(nint self, StateRecord* record)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        o.ActivateParentState(Record(record)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_OnStateChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseComponentWithState_OnStateChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStateChange", callback, context, out var slot))
            return;
        o.OnStateChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_get_State", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLServerBaseComponentWithState_get_State(nint self)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        return o.State;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseComponentWithState_get_SubState", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLServerBaseComponentWithState_get_SubState(nint self)
    {
        var o = Get<TMLServerBaseComponentWithState>(self);
        return o.SubState;
    }

    // ---- TMLServerBaseObject (MLsrvBas) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_SetDebug", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseObject_SetDebug(nint self, int value)
    {
        var o = Get<TMLServerBaseObject>(self);
        o.SetDebug(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_SetDebugAll", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseObject_SetDebugAll(nint self, int value)
    {
        var o = Get<TMLServerBaseObject>(self);
        o.SetDebugAll(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_DWriteLn", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseObject_DWriteLn(nint self, byte* text)
    {
        var o = Get<TMLServerBaseObject>(self);
        o.DWriteLn(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_OnDebug", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseObject_OnDebug(nint self, nint callback, void* context)
    {
        var o = Get<TMLServerBaseObject>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDebug", callback, context, out var slot))
            return;
        o.OnDebug += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            var p1 = Marshal.StringToCoTaskMemUTF8(a1);
            ((delegate* unmanaged[Cdecl]<void*, nint, byte*, void>)fn)((void*)ctx, Handle(s, a0), (byte*)p1);
            Marshal.FreeCoTaskMem(p1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_get_Name", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseObject_get_Name(nint self, byte* buffer, int size)
    {
        var o = Get<TMLServerBaseObject>(self);
        return CopyText(o.Name, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_get_Debug", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseObject_get_Debug(nint self)
    {
        var o = Get<TMLServerBaseObject>(self);
        return Int(o.Debug);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_get_DebugAll", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseObject_get_DebugAll(nint self)
    {
        var o = Get<TMLServerBaseObject>(self);
        return Int(o.DebugAll);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_get_DebugTimeStamp", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerBaseObject_get_DebugTimeStamp(nint self)
    {
        var o = Get<TMLServerBaseObject>(self);
        return Int(o.DebugTimeStamp);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerBaseObject_set_DebugTimeStamp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerBaseObject_set_DebugTimeStamp(nint self, int value)
    {
        var o = Get<TMLServerBaseObject>(self);
        o.DebugTimeStamp = value != 0;
    }

    // ---- TMLserverStateStack (MLsrvSSK) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_Register", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_Register(nint self, nint component)
    {
        var o = Get<TMLserverStateStack>(self);
        o.Register(GetOrNull<TMLServerBaseComponentWithState>(component)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_Push", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_Push(nint self, StateRecord* record)
    {
        var o = Get<TMLserverStateStack>(self);
        o.Push(Record(record)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_PushFront", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_PushFront(nint self, StateRecord* record)
    {
        var o = Get<TMLserverStateStack>(self);
        o.PushFront(Record(record)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_Next", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_Next(nint self)
    {
        var o = Get<TMLserverStateStack>(self);
        o.Next();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_Clear", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_Clear(nint self)
    {
        var o = Get<TMLserverStateStack>(self);
        o.Clear();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_GetText", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverStateStack_GetText(nint self, byte* text, byte* buffer, int size)
    {
        var o = Get<TMLserverStateStack>(self);
        var textValue = Text(text);
        o.GetText(ref textValue);
        return CopyText(textValue, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_CanActivate", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverStateStack_CanActivate(nint self, StateRecord* record)
    {
        var o = Get<TMLserverStateStack>(self);
        return Int(o.CanActivate(Record(record)!));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_IsBusy", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverStateStack_IsBusy(nint self)
    {
        var o = Get<TMLserverStateStack>(self);
        return Int(o.IsBusy());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_GetBusyComponent", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverStateStack_GetBusyComponent(nint self)
    {
        var o = Get<TMLserverStateStack>(self);
        return Handle(S(self), o.GetBusyComponent());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_OnTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_OnTimeout(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverStateStack>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnTimeout", callback, context, out var slot))
            return;
        o.OnTimeout += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_get_Enabled", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverStateStack_get_Enabled(nint self)
    {
        var o = Get<TMLserverStateStack>(self);
        return Int(o.Enabled);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_set_Enabled", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_set_Enabled(nint self, int value)
    {
        var o = Get<TMLserverStateStack>(self);
        o.Enabled = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_get_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverStateStack_get_Timeout(nint self)
    {
        var o = Get<TMLserverStateStack>(self);
        return o.Timeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_set_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverStateStack_set_Timeout(nint self, int value)
    {
        var o = Get<TMLserverStateStack>(self);
        o.Timeout = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverStateStack_get_Queue", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverStateStack_get_Queue(nint self, StateRecord* buffer, int size)
    {
        var o = Get<TMLserverStateStack>(self);
        return CopyRecords(S(self), o.Queue, buffer, size);
    }

    // ---- TTimer (ExtCtrls) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TTimer_ProcessTimers", CallConvs = [typeof(CallConvCdecl)])]
    public static void TTimer_ProcessTimers(long now)
    {
        TTimer.ProcessTimers(now);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TTimer_get_NextDue", CallConvs = [typeof(CallConvCdecl)])]
    public static int TTimer_get_NextDue(long* value)
    {
        if (TTimer.NextDue is not { } result)
            return 0;
        *value = result;
        return 1;
    }

    // ---- TMLserverSettings (MLsrvAdm) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_Load", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_Load(nint self, byte* key, byte* name, int value)
    {
        var o = Get<TMLserverSettings>(self);
        o.Load(Text(key), Text(name), value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_ValueExists", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverSettings_ValueExists(nint self, byte* key, byte* name)
    {
        var o = Get<TMLserverSettings>(self);
        return Int(o.ValueExists(Text(key), Text(name)));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_ReadInteger", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverSettings_ReadInteger(nint self, byte* key, byte* name)
    {
        var o = Get<TMLserverSettings>(self);
        return o.ReadInteger(Text(key), Text(name));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_WriteInteger", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_WriteInteger(nint self, byte* key, byte* name, int value)
    {
        var o = Get<TMLserverSettings>(self);
        o.WriteInteger(Text(key), Text(name), value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_Load_2", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_Load_2(nint self, byte* key, byte* name, byte* value, int valueLength)
    {
        var o = Get<TMLserverSettings>(self);
        o.Load(Text(key), Text(name), Bytes(value, valueLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_ReadBinary", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverSettings_ReadBinary(nint self, byte* key, byte* name, byte* buffer, int size)
    {
        var o = Get<TMLserverSettings>(self);
        return Copy(o.ReadBinary(Text(key), Text(name)), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_WriteBinary", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_WriteBinary(nint self, byte* key, byte* name, byte* value, int valueLength)
    {
        var o = Get<TMLserverSettings>(self);
        o.WriteBinary(Text(key), Text(name), Bytes(value, valueLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_RegReadInt", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverSettings_RegReadInt(nint self, byte* key, byte* name, int defaultValue)
    {
        var o = Get<TMLserverSettings>(self);
        return o.RegReadInt(Text(key), Text(name), defaultValue);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_ReadTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverSettings_ReadTimeout(nint self, byte* name, int current, int writeDefault)
    {
        var o = Get<TMLserverSettings>(self);
        return o.ReadTimeout(Text(name), current, writeDefault != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_Create", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverSettings_Create()
    {
        return Handle(new Session(), new TMLserverSettings());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_Destroy", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_Destroy(nint self)
    {
        S(self).Free();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_OnWriteInteger", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_OnWriteInteger(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverSettings>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnWriteInteger", callback, context, out var slot))
            return;
        o.OnWriteInteger += (a0, a1, a2) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            var p0 = Marshal.StringToCoTaskMemUTF8(a0);
            var p1 = Marshal.StringToCoTaskMemUTF8(a1);
            ((delegate* unmanaged[Cdecl]<void*, byte*, byte*, int, void>)fn)((void*)ctx, (byte*)p0, (byte*)p1, a2);
            Marshal.FreeCoTaskMem(p0);
            Marshal.FreeCoTaskMem(p1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverSettings_OnWriteBinary", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverSettings_OnWriteBinary(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverSettings>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnWriteBinary", callback, context, out var slot))
            return;
        o.OnWriteBinary += (a0, a1, a2) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            var p0 = Marshal.StringToCoTaskMemUTF8(a0);
            var p1 = Marshal.StringToCoTaskMemUTF8(a1);
            fixed (byte* d2 = a2)
                ((delegate* unmanaged[Cdecl]<void*, byte*, byte*, byte*, int, void>)fn)((void*)ctx, (byte*)p0, (byte*)p1, d2, a2.Length);
            Marshal.FreeCoTaskMem(p0);
            Marshal.FreeCoTaskMem(p1);
        };
    }

    // ---- TMLserverAdmin (MLsrvAdm) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_Create", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_Create(int debug, int debugAll, int useUsb, int useGrayBox, ushort delayInitialise, byte konst1, byte lastLegalAdr, int localTVavailable, int forceType2connections, byte systemConfiguration, byte internetSwitch, byte optionsProgramming, int disablePCNavigator, int fKeyBox, nint registry)
    {
        return Handle(new Session(), new TMLserverAdmin(debug != 0, debugAll != 0, useUsb != 0, useGrayBox != 0, delayInitialise, konst1, lastLegalAdr, localTVavailable != 0, forceType2connections != 0, systemConfiguration, internetSwitch, optionsProgramming, disablePCNavigator != 0, fKeyBox != 0, Get<TMLserverSettings>(registry)));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_Destroy", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_Destroy(nint self)
    {
        S(self).Free();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_Dispose", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_Dispose(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        o.Dispose();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_Start", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_Start(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        o.Start();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_Stop", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_Stop(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        o.Stop();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_GetBusyObject", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_GetBusyObject(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.GetBusyObject());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_GetBusyState", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLserverAdmin_GetBusyState(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.GetBusyState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_LoadTimeouts", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_LoadTimeouts(nint self, int writeDefaults)
    {
        var o = Get<TMLserverAdmin>(self);
        o.LoadTimeouts(writeDefaults != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_LoadCompatibility", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_LoadCompatibility(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        o.LoadCompatibility();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_SetCompatabilityEnabled", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_SetCompatabilityEnabled(nint self, int value)
    {
        var o = Get<TMLserverAdmin>(self);
        o.SetCompatabilityEnabled(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_WndProc", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_WndProc(nint self, uint message, nint wParam, nint* value)
    {
        var o = Get<TMLserverAdmin>(self);
        if (o.WndProc(message, wParam) is not { } result)
            return 0;
        *value = result;
        return 1;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_PokeReceiveTGML", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_PokeReceiveTGML(nint self, byte* text)
    {
        var o = Get<TMLserverAdmin>(self);
        o.PokeReceiveTGML(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_AnswerProgramStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_AnswerProgramStatus(nint self, byte destination)
    {
        var o = Get<TMLserverAdmin>(self);
        o.AnswerProgramStatus(destination);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_PokeReceiveTGIR", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_PokeReceiveTGIR(nint self, byte* text)
    {
        var o = Get<TMLserverAdmin>(self);
        o.PokeReceiveTGIR(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_ReceiveTGIR", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_ReceiveTGIR(nint self, nint sender, byte* ir, int irLength)
    {
        var o = Get<TMLserverAdmin>(self);
        o.ReceiveTGIR(GetOrNull<object>(sender)!, Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_UpdateAudio", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_UpdateAudio(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        o.UpdateAudio();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_MuteByMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_MuteByMaster(nint self, int mute)
    {
        var o = Get<TMLserverAdmin>(self);
        o.MuteByMaster(mute != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_HandleServiceSolution", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_HandleServiceSolution(nint self, byte* ir, int irLength)
    {
        var o = Get<TMLserverAdmin>(self);
        o.HandleServiceSolution(Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_HexTextToBytes", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_HexTextToBytes(byte* text, int max, byte* buffer, int size)
    {
        return Copy(TMLserverAdmin.HexTextToBytes(Text(text), max), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnStarted", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnStarted(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStarted", callback, context, out var slot))
            return;
        o.OnStarted += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnStopped", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnStopped(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStopped", callback, context, out var slot))
            return;
        o.OnStopped += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnBeforeIR", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnBeforeIR(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnBeforeIR", callback, context, out var slot))
            return;
        o.OnBeforeIR += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnBeforeML", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnBeforeML(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnBeforeML", callback, context, out var slot))
            return;
        o.OnBeforeML += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnCrashDump", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnCrashDump(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnCrashDump", callback, context, out var slot))
            return;
        o.OnCrashDump += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnHeadphoneSwitch", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnHeadphoneSwitch(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnHeadphoneSwitch", callback, context, out var slot))
            return;
        o.OnHeadphoneSwitch += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnSubStateChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnSubStateChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSubStateChange", callback, context, out var slot))
            return;
        o.OnSubStateChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_OnStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_OnStandby(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStandby", callback, context, out var slot))
            return;
        o.OnStandby += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_StateStack", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_StateStack(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.StateStack);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_PostOffice", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_PostOffice(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.PostOffice);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_MLsystem", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_MLsystem(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.MLsystem);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_CentralSources", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_CentralSources(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.CentralSources);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_PCsources", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_PCsources(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.PCsources);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_BOaudio", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_BOaudio(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.BOaudio);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_PLmsgCtr", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLserverAdmin_get_PLmsgCtr(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Handle(S(self), o.PLmsgCtr);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_RunState", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLserverAdmin_get_RunState(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.RunState;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_MutedByMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_MutedByMaster(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Int(o.MutedByMaster);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_ReplacedByMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_ReplacedByMaster(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Int(o.ReplacedByMaster);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_FlsSourceActivationSequence", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_FlsSourceActivationSequence(nint self, nint* buffer, int size)
    {
        var o = Get<TMLserverAdmin>(self);
        return CopyHandles(S(self), o.FlsSourceActivationSequence, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_PlayTimer", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_PlayTimer(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Int(o.PlayTimer);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_set_PlayTimer", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_set_PlayTimer(nint self, int value)
    {
        var o = Get<TMLserverAdmin>(self);
        o.PlayTimer = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_CompatabilityEnabled", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_CompatabilityEnabled(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.CompatabilityEnabled;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_CompatabilityAssociation", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_CompatabilityAssociation(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.CompatabilityAssociation;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_BeoLinkMediaEnabled(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.BeoLinkMediaEnabled;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_CompatibilityActiveSource", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_CompatibilityActiveSource(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.CompatibilityActiveSource;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_VideoMasterOption", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_VideoMasterOption(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.VideoMasterOption;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_AvMode", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_AvMode(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return Int(o.AvMode);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_set_IRHook", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_set_IRHook(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        var ctx = (nint)context;
        o.IRHook = callback == 0 ? null : (a0, a1) =>
        {
            var p1 = Marshal.StringToCoTaskMemUTF8(a1);
            var result = ((delegate* unmanaged[Cdecl]<void*, nint, byte*, int>)callback)((void*)ctx, Handle(s, a0), (byte*)p1) != 0;
            Marshal.FreeCoTaskMem(p1);
            return result;
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_set_MLHook", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_set_MLHook(nint self, nint callback, void* context)
    {
        var o = Get<TMLserverAdmin>(self);
        var s = S(self);
        var ctx = (nint)context;
        o.MLHook = callback == 0 ? null : (a0, a1) =>
        {
            var p1 = Marshal.StringToCoTaskMemUTF8(a1);
            var result = ((delegate* unmanaged[Cdecl]<void*, nint, byte*, int>)callback)((void*)ctx, Handle(s, a0), (byte*)p1) != 0;
            Marshal.FreeCoTaskMem(p1);
            return result;
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_DelayUnitialise", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_DelayUnitialise(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.DelayUnitialise;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_set_DelayUnitialise", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_set_DelayUnitialise(nint self, int value)
    {
        var o = Get<TMLserverAdmin>(self);
        o.DelayUnitialise = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_get_TimeoutState", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLserverAdmin_get_TimeoutState(nint self)
    {
        var o = Get<TMLserverAdmin>(self);
        return o.TimeoutState;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLserverAdmin_set_TimeoutState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLserverAdmin_set_TimeoutState(nint self, int value)
    {
        var o = Get<TMLserverAdmin>(self);
        o.TimeoutState = value;
    }

    // ---- THWpostOffice (HWpstOfc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_GetNodeAddress", CallConvs = [typeof(CallConvCdecl)])]
    public static byte THWpostOffice_GetNodeAddress(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return o.GetNodeAddress();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_TransmitRaw", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_TransmitRaw(nint self, byte serviceObject, byte* data, int dataLength)
    {
        var o = Get<THWpostOffice>(self);
        o.TransmitRaw(serviceObject, Bytes(data, dataLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_Transmit", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_Transmit(nint self, byte service, byte obj, byte* data, int dataLength)
    {
        var o = Get<THWpostOffice>(self);
        o.Transmit((UsbService)service, (UsbObject)obj, Bytes(data, dataLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_TransmitBLActiveTGasText", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_TransmitBLActiveTGasText(nint self, byte serviceObject, byte* text)
    {
        var o = Get<THWpostOffice>(self);
        o.TransmitBLActiveTGasText(serviceObject, Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_TransmitMLasText", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_TransmitMLasText(nint self, byte* text)
    {
        var o = Get<THWpostOffice>(self);
        o.TransmitMLasText(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_LogOffFromHardware", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_LogOffFromHardware(nint self)
    {
        var o = Get<THWpostOffice>(self);
        o.LogOffFromHardware();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_Warning", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_Warning(nint self, nint sender, int code, byte* text)
    {
        var o = Get<THWpostOffice>(self);
        o.Warning(GetOrNull<object>(sender)!, code, Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_SetInitialised", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_SetInitialised(nint self, int value)
    {
        var o = Get<THWpostOffice>(self);
        o.SetInitialised(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_Destroy", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_Destroy(nint self)
    {
        var o = Get<THWpostOffice>(self);
        o.Destroy();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnInitChanged", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnInitChanged(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnInitChanged", callback, context, out var slot))
            return;
        o.OnInitChanged += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnMLstateChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnMLstateChange(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnMLstateChange", callback, context, out var slot))
            return;
        o.OnMLstateChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnNodeAdrChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnNodeAdrChange(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnNodeAdrChange", callback, context, out var slot))
            return;
        o.OnNodeAdrChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnIRoptionsProgramming", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnIRoptionsProgramming(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnIRoptionsProgramming", callback, context, out var slot))
            return;
        o.OnIRoptionsProgramming += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnConnectedChanged", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnConnectedChanged(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnConnectedChanged", callback, context, out var slot))
            return;
        o.OnConnectedChanged += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnChange(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnChange", callback, context, out var slot))
            return;
        o.OnChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnReceiveTGML", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnReceiveTGML(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReceiveTGML", callback, context, out var slot))
            return;
        o.OnReceiveTGML += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d1 = a1)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), d1, a1.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnReceiveTGIR", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnReceiveTGIR(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReceiveTGIR", callback, context, out var slot))
            return;
        o.OnReceiveTGIR += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d1 = a1)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), d1, a1.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnSound", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnSound(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSound", callback, context, out var slot))
            return;
        o.OnSound += (a0, a1, a2) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d2 = a2)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), (byte)a1, d2, a2.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnKey(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnKey", callback, context, out var slot))
            return;
        o.OnKey += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnPowerLink", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnPowerLink(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnPowerLink", callback, context, out var slot))
            return;
        o.OnPowerLink += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnRegsDebug", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnRegsDebug(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnRegsDebug", callback, context, out var slot))
            return;
        o.OnRegsDebug += (a0, a1, a2) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d2 = a2)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), (byte)a1, d2, a2.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnDeviceID", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnDeviceID(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDeviceID", callback, context, out var slot))
            return;
        o.OnDeviceID += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, uint, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnFanStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnFanStatus(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnFanStatus", callback, context, out var slot))
            return;
        o.OnFanStatus += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d1 = a1)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), d1, a1.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_OnWarning", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_OnWarning(nint self, nint callback, void* context)
    {
        var o = Get<THWpostOffice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnWarning", callback, context, out var slot))
            return;
        o.OnWarning += (a0, a1, a2) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            var p2 = Marshal.StringToCoTaskMemUTF8(a2);
            ((delegate* unmanaged[Cdecl]<void*, nint, int, byte*, void>)fn)((void*)ctx, Handle(s, a0), a1, (byte*)p2);
            Marshal.FreeCoTaskMem(p2);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_USBproxy", CallConvs = [typeof(CallConvCdecl)])]
    public static nint THWpostOffice_get_USBproxy(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return Handle(S(self), o.USBproxy);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_UseUSB", CallConvs = [typeof(CallConvCdecl)])]
    public static int THWpostOffice_get_UseUSB(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return Int(o.UseUSB);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_UseGrayBox", CallConvs = [typeof(CallConvCdecl)])]
    public static int THWpostOffice_get_UseGrayBox(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return Int(o.UseGrayBox);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_LastLegalAdr", CallConvs = [typeof(CallConvCdecl)])]
    public static byte THWpostOffice_get_LastLegalAdr(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return o.LastLegalAdr;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_OptionsProgramming", CallConvs = [typeof(CallConvCdecl)])]
    public static byte THWpostOffice_get_OptionsProgramming(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return o.OptionsProgramming;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_set_OptionsProgramming", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_set_OptionsProgramming(nint self, byte value)
    {
        var o = Get<THWpostOffice>(self);
        o.OptionsProgramming = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_SystemConfiguration", CallConvs = [typeof(CallConvCdecl)])]
    public static byte THWpostOffice_get_SystemConfiguration(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return o.SystemConfiguration;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_SendDebugOnConnect", CallConvs = [typeof(CallConvCdecl)])]
    public static int THWpostOffice_get_SendDebugOnConnect(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return Int(o.SendDebugOnConnect);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_set_SendDebugOnConnect", CallConvs = [typeof(CallConvCdecl)])]
    public static void THWpostOffice_set_SendDebugOnConnect(nint self, int value)
    {
        var o = Get<THWpostOffice>(self);
        o.SendDebugOnConnect = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_Initialised", CallConvs = [typeof(CallConvCdecl)])]
    public static int THWpostOffice_get_Initialised(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return Int(o.Initialised);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_THWpostOffice_get_Connected", CallConvs = [typeof(CallConvCdecl)])]
    public static int THWpostOffice_get_Connected(nint self)
    {
        var o = Get<THWpostOffice>(self);
        return Int(o.Connected);
    }

    // ---- TUSBMLproxy (HWpstOfc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_TransmitRaw", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_TransmitRaw(nint self, byte serviceObject, byte* data, int dataLength)
    {
        var o = Get<TUSBMLproxy>(self);
        o.TransmitRaw(serviceObject, Bytes(data, dataLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_Transmit", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_Transmit(nint self, byte service, byte obj, byte* data, int dataLength)
    {
        var o = Get<TUSBMLproxy>(self);
        o.Transmit((UsbService)service, (UsbObject)obj, Bytes(data, dataLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_SimulateReceive", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_SimulateReceive(nint self, byte* frame, int frameLength)
    {
        var o = Get<TUSBMLproxy>(self);
        o.SimulateReceive(Bytes(frame, frameLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_RequestDeviceID", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_RequestDeviceID(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        o.RequestDeviceID();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_SetConnected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_SetConnected(nint self, int value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.SetConnected(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_SetInitialised", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_SetInitialised(nint self, int value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.SetInitialised(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_WndProc", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_WndProc(nint self, uint message, nint wParam, nint* value)
    {
        var o = Get<TUSBMLproxy>(self);
        if (o.WndProc(message, wParam) is not { } result)
            return 0;
        *value = result;
        return 1;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_Poll", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_Poll(nint self, int timeoutMs)
    {
        var o = Get<TUSBMLproxy>(self);
        o.Poll(timeoutMs);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_OptionData", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_OptionData(int systemConfiguration, byte* buffer, int size)
    {
        return Copy(TUSBMLproxy.OptionData(systemConfiguration), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_FormatTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_FormatTelegram(byte* t, int tLength, byte* buffer, int size)
    {
        return CopyText(TUSBMLproxy.FormatTelegram(Bytes(t, tLength)), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_OnInitChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_OnInitChange(nint self, nint callback, void* context)
    {
        var o = Get<TUSBMLproxy>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnInitChange", callback, context, out var slot))
            return;
        o.OnInitChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_OnMLstateChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_OnMLstateChange(nint self, nint callback, void* context)
    {
        var o = Get<TUSBMLproxy>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnMLstateChange", callback, context, out var slot))
            return;
        o.OnMLstateChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_OnNodeAdrChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_OnNodeAdrChange(nint self, nint callback, void* context)
    {
        var o = Get<TUSBMLproxy>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnNodeAdrChange", callback, context, out var slot))
            return;
        o.OnNodeAdrChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_OnConnectedChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_OnConnectedChange(nint self, nint callback, void* context)
    {
        var o = Get<TUSBMLproxy>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnConnectedChange", callback, context, out var slot))
            return;
        o.OnConnectedChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_OnReceive", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_OnReceive(nint self, nint callback, void* context)
    {
        var o = Get<TUSBMLproxy>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReceive", callback, context, out var slot))
            return;
        o.OnReceive += (a0, a1, a2) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d2 = a2)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), (byte)a1, d2, a2.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_Telegram", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_Telegram(nint self, nint callback, void* context)
    {
        var o = Get<TUSBMLproxy>(self);
        var s = S(self);
        if (!s.SetSlot(o, "Telegram", callback, context, out var slot))
            return;
        o.Telegram += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            var p0 = Marshal.StringToCoTaskMemUTF8(a0);
            fixed (byte* d1 = a1)
                ((delegate* unmanaged[Cdecl]<void*, byte*, byte*, int, void>)fn)((void*)ctx, (byte*)p0, d1, a1.Length);
            Marshal.FreeCoTaskMem(p0);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_WDM", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TUSBMLproxy_get_WDM(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return Handle(S(self), o.WDM);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_FirmSWver", CallConvs = [typeof(CallConvCdecl)])]
    public static ushort TUSBMLproxy_get_FirmSWver(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.FirmSWver;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_VersionByte5", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TUSBMLproxy_get_VersionByte5(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.VersionByte5;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_BLHWVersion", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TUSBMLproxy_get_BLHWVersion(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.BLHWVersion;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_MLstate", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TUSBMLproxy_get_MLstate(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.MLstate;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_TxBufFree", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_TxBufFree(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return Int(o.TxBufFree);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_NodeAddress", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TUSBMLproxy_get_NodeAddress(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.NodeAddress;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_Initialising", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_Initialising(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return Int(o.Initialising);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_Initialised", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_Initialised(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return Int(o.Initialised);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_TGinterByteTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static ushort TUSBMLproxy_get_TGinterByteTimeout(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.TGinterByteTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_set_TGinterByteTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_set_TGinterByteTimeout(nint self, ushort value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.TGinterByteTimeout = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_FlashResultTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static ushort TUSBMLproxy_get_FlashResultTimeout(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.FlashResultTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_set_FlashResultTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_set_FlashResultTimeout(nint self, ushort value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.FlashResultTimeout = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_SystemConfiguration", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TUSBMLproxy_get_SystemConfiguration(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.SystemConfiguration;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_InitialiseTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_InitialiseTimeout(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.InitialiseTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_set_InitialiseTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_set_InitialiseTimeout(nint self, int value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.InitialiseTimeout = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_TxBufFreeTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_TxBufFreeTimeout(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.TxBufFreeTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_set_TxBufFreeTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_set_TxBufFreeTimeout(nint self, int value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.TxBufFreeTimeout = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_InfUnsuspendDelay", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_InfUnsuspendDelay(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return o.InfUnsuspendDelay;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_set_InfUnsuspendDelay", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUSBMLproxy_set_InfUnsuspendDelay(nint self, int value)
    {
        var o = Get<TUSBMLproxy>(self);
        o.InfUnsuspendDelay = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUSBMLproxy_get_Connected", CallConvs = [typeof(CallConvCdecl)])]
    public static int TUSBMLproxy_get_Connected(nint self)
    {
        var o = Get<TUSBMLproxy>(self);
        return Int(o.Connected);
    }

    // ---- TMLServerWDM (HWpstOfc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerWDM_SetConnected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerWDM_SetConnected(nint self, int value)
    {
        var o = Get<TMLServerWDM>(self);
        o.SetConnected(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerWDM_Write", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerWDM_Write(nint self, byte* data, int dataLength)
    {
        var o = Get<TMLServerWDM>(self);
        return o.Write(Bytes(data, dataLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerWDM_OnReceive", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerWDM_OnReceive(nint self, nint callback, void* context)
    {
        var o = Get<TMLServerWDM>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReceive", callback, context, out var slot))
            return;
        o.OnReceive += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            fixed (byte* d1 = a1)
                ((delegate* unmanaged[Cdecl]<void*, nint, byte*, int, void>)fn)((void*)ctx, Handle(s, a0), d1, a1.Length);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerWDM_OnDeviceChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLServerWDM_OnDeviceChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLServerWDM>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDeviceChange", callback, context, out var slot))
            return;
        o.OnDeviceChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLServerWDM_get_Connected", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLServerWDM_get_Connected(nint self)
    {
        var o = Get<TMLServerWDM>(self);
        return Int(o.Connected);
    }

    // ---- TMLsystem (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMLsystem>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_IRprocess(nint self, byte* ir, int irLength)
    {
        var o = Get<TMLsystem>(self);
        o.IRprocess(Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_AcceptAddr", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLsystem_AcceptAddr(nint self, byte adr, int allowAll, int allowAllSourceUsers)
    {
        var o = Get<TMLsystem>(self);
        return Int(o.AcceptAddr(adr, allowAll != 0, allowAllSourceUsers != 0));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_SendIRsimul", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_SendIRsimul(nint self, byte destination, byte source, byte code, byte x, int flag)
    {
        var o = Get<TMLsystem>(self);
        o.SendIRsimul(destination, source, code, x, flag != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_Warning", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_Warning(nint self, nint sender, int code, byte* text)
    {
        var o = Get<TMLsystem>(self);
        o.Warning(GetOrNull<object>(sender)!, code, Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_CrashDump", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_CrashDump(nint self)
    {
        var o = Get<TMLsystem>(self);
        o.CrashDump();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLsystem_IsConf1or6WithoutOptionsProgramming(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Int(o.IsConf1or6WithoutOptionsProgramming());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_OnCrashDump", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_OnCrashDump(nint self, nint callback, void* context)
    {
        var o = Get<TMLsystem>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnCrashDump", callback, context, out var slot))
            return;
        o.OnCrashDump += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_SystemConfiguration", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLsystem_get_SystemConfiguration(nint self)
    {
        var o = Get<TMLsystem>(self);
        return o.SystemConfiguration;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_LocalTVavailable", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLsystem_get_LocalTVavailable(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Int(o.LocalTVavailable);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_set_LocalTVavailable", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_set_LocalTVavailable(nint self, int value)
    {
        var o = Get<TMLsystem>(self);
        o.LocalTVavailable = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_ForceType2connections", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLsystem_get_ForceType2connections(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Int(o.ForceType2connections);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_set_ForceType2connections", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLsystem_set_ForceType2connections(nint self, int value)
    {
        var o = Get<TMLsystem>(self);
        o.ForceType2connections = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_DisablePCNavigator", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLsystem_get_DisablePCNavigator(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Int(o.DisablePCNavigator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_InternetSwitch", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLsystem_get_InternetSwitch(nint self)
    {
        var o = Get<TMLsystem>(self);
        return o.InternetSwitch;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_PostOffice", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_PostOffice(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.PostOffice);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_StateStack", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_StateStack(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.StateStack);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_MasterExist", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_MasterExist(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.MasterExist);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_AudioLinkLog", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_AudioLinkLog(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.AudioLinkLog);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_FunctionKey", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_FunctionKey(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.FunctionKey);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_Standby", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_Standby(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.Standby);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_AutoClock", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLsystem_get_AutoClock(nint self)
    {
        var o = Get<TMLsystem>(self);
        return Handle(S(self), o.AutoClock);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLsystem_get_Node", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLsystem_get_Node(nint self)
    {
        var o = Get<TMLsystem>(self);
        return o.Node;
    }

    // ---- TMasterExist (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExist_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMasterExist>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_SendProductInfo", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExist_SendProductInfo(nint self)
    {
        var o = Get<TMasterExist>(self);
        o.SendProductInfo();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_OnPCscreenExist", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExist_OnPCscreenExist(nint self, nint callback, void* context)
    {
        var o = Get<TMasterExist>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnPCscreenExist", callback, context, out var slot))
            return;
        o.OnPCscreenExist += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_get_QueryAM", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMasterExist_get_QueryAM(nint self)
    {
        var o = Get<TMasterExist>(self);
        return Handle(S(self), o.QueryAM);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_get_QueryVM", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMasterExist_get_QueryVM(nint self)
    {
        var o = Get<TMasterExist>(self);
        return Handle(S(self), o.QueryVM);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_get_UserMasterExistQuery", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMasterExist_get_UserMasterExistQuery(nint self)
    {
        var o = Get<TMasterExist>(self);
        return Handle(S(self), o.UserMasterExistQuery);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_get_Serve", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMasterExist_get_Serve(nint self)
    {
        var o = Get<TMasterExist>(self);
        return Handle(S(self), o.Serve);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExist_get_SL", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMasterExist_get_SL(nint self)
    {
        var o = Get<TMasterExist>(self);
        return Handle(S(self), o.SL);
    }

    // ---- TUserMasterExistQuery (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUserMasterExistQuery_Result", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUserMasterExistQuery_Result(nint self, byte address, int exists)
    {
        var o = Get<TUserMasterExistQuery>(self);
        o.Result(address, exists != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUserMasterExistQuery_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUserMasterExistQuery_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TUserMasterExistQuery>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUserMasterExistQuery_Query", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUserMasterExistQuery_Query(nint self, byte address, nint requester)
    {
        var o = Get<TUserMasterExistQuery>(self);
        o.Query(address, GetOrNull<object>(requester)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TUserMasterExistQuery_OnResult", CallConvs = [typeof(CallConvCdecl)])]
    public static void TUserMasterExistQuery_OnResult(nint self, nint callback, void* context)
    {
        var o = Get<TUserMasterExistQuery>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnResult", callback, context, out var slot))
            return;
        o.OnResult += (a0, a1, a2, a3) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, int, nint, void>)fn)((void*)ctx, Handle(s, a0), a1, Int(a2), Handle(s, a3));
        };
    }

    // ---- TMasterExistQuery (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistQuery_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExistQuery_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMasterExistQuery>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistQuery_Query", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExistQuery_Query(nint self, nint requester)
    {
        var o = Get<TMasterExistQuery>(self);
        o.Query(GetOrNull<TMLServerBaseComponent>(requester)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistQuery_get_Destination", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMasterExistQuery_get_Destination(nint self)
    {
        var o = Get<TMasterExistQuery>(self);
        return o.Destination;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistQuery_get_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMasterExistQuery_get_Timeout(nint self)
    {
        var o = Get<TMasterExistQuery>(self);
        return o.Timeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistQuery_set_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExistQuery_set_Timeout(nint self, int value)
    {
        var o = Get<TMasterExistQuery>(self);
        o.Timeout = value;
    }

    // ---- TMasterExistServe (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistServe_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExistServe_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMasterExistServe>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    // ---- TMasterExistSL (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistSL_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMasterExistSL_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMasterExistSL>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistSL_Answer96aTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMasterExistSL_Answer96aTelegram(byte destination, byte sender, byte* buffer, int size)
    {
        return Copy(TMasterExistSL.Answer96aTelegram(destination, sender), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMasterExistSL_Answer96bTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMasterExistSL_Answer96bTelegram(byte destination, byte sender, byte* buffer, int size)
    {
        return Copy(TMasterExistSL.Answer96bTelegram(destination, sender), buffer, size);
    }

    // ---- TFunctionKey (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TFunctionKey_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TFunctionKey>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_RequestKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void TFunctionKey_RequestKey(nint self, nint applicant)
    {
        var o = Get<TFunctionKey>(self);
        o.RequestKey(GetOrNull<TMLServerBaseComponent>(applicant)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_ReleaseKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void TFunctionKey_ReleaseKey(nint self, nint applicant)
    {
        var o = Get<TFunctionKey>(self);
        o.ReleaseKey(GetOrNull<TMLServerBaseComponent>(applicant)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_KeyResponse", CallConvs = [typeof(CallConvCdecl)])]
    public static void TFunctionKey_KeyResponse(nint self, nint sender, int granted)
    {
        var o = Get<TFunctionKey>(self);
        o.KeyResponse(GetOrNull<object>(sender)!, granted != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_OnChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TFunctionKey_OnChange(nint self, nint callback, void* context)
    {
        var o = Get<TFunctionKey>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnChange", callback, context, out var slot))
            return;
        o.OnChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_get_Box", CallConvs = [typeof(CallConvCdecl)])]
    public static int TFunctionKey_get_Box(nint self)
    {
        var o = Get<TFunctionKey>(self);
        return Int(o.Box);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_get_KeyAtPC", CallConvs = [typeof(CallConvCdecl)])]
    public static int TFunctionKey_get_KeyAtPC(nint self)
    {
        var o = Get<TFunctionKey>(self);
        return Int(o.KeyAtPC);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_get_LocalKeyOwner", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TFunctionKey_get_LocalKeyOwner(nint self)
    {
        var o = Get<TFunctionKey>(self);
        return Handle(S(self), o.LocalKeyOwner);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_get_Applicants", CallConvs = [typeof(CallConvCdecl)])]
    public static int TFunctionKey_get_Applicants(nint self, nint* buffer, int size)
    {
        var o = Get<TFunctionKey>(self);
        return CopyHandles(S(self), o.Applicants, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_get_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TFunctionKey_get_Timeout(nint self)
    {
        var o = Get<TFunctionKey>(self);
        return o.Timeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TFunctionKey_set_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TFunctionKey_set_Timeout(nint self, int value)
    {
        var o = Get<TFunctionKey>(self);
        o.Timeout = value;
    }

    // ---- TAudioLinkLog (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLog_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLog_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TAudioLinkLog>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLog_get_Query", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TAudioLinkLog_get_Query(nint self)
    {
        var o = Get<TAudioLinkLog>(self);
        return Handle(S(self), o.Query);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLog_get_Serve", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TAudioLinkLog_get_Serve(nint self)
    {
        var o = Get<TAudioLinkLog>(self);
        return Handle(S(self), o.Serve);
    }

    // ---- TAudioLinkLogQuery (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogQuery_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_RequestLinkLog", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogQuery_RequestLinkLog(nint self, nint requester, byte destination)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        o.RequestLinkLog(GetOrNull<TMLServerBaseComponent>(requester)!, destination);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_QueryTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogQuery_QueryTelegram(byte destination, byte node, int systemConfiguration, byte* buffer, int size)
    {
        return Copy(TAudioLinkLogQuery.QueryTelegram(destination, node, systemConfiguration), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_get_Destination", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TAudioLinkLogQuery_get_Destination(nint self)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        return o.Destination;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_get_Source", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TAudioLinkLogQuery_get_Source(nint self)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        return o.Source;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_get_RecordLock", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogQuery_get_RecordLock(nint self)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        return Int(o.RecordLock);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_get_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogQuery_get_Timeout(nint self)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        return o.Timeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogQuery_set_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogQuery_set_Timeout(nint self, int value)
    {
        var o = Get<TAudioLinkLogQuery>(self);
        o.Timeout = value;
    }

    // ---- TAudioLinkLogServe (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_Activate", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_Activate(nint self, byte source, int recordLock, int* newListeners, int newListenersCount)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.Activate(source, recordLock != 0, newListeners == null ? null : new ReadOnlySpan<int>(newListeners, newListenersCount).ToArray());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_Deactivate", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_Deactivate(nint self, byte destination, byte sender)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.Deactivate(destination, sender);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_Unsuspend", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_Unsuspend(nint self, byte source)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.Unsuspend(source);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_AddListener", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_AddListener(nint self, int address)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.AddListener(address);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_RemoveListener", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_RemoveListener(nint self, int address)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.RemoveListener(address);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_SetSource", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_SetSource(nint self, byte value)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.SetSource(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_SetRecordLock", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_SetRecordLock(nint self, int value)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.SetRecordLock(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_Suspend", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_Suspend(nint self)
    {
        var o = Get<TAudioLinkLogServe>(self);
        o.Suspend();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_OnChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAudioLinkLogServe_OnChange(nint self, nint callback, void* context)
    {
        var o = Get<TAudioLinkLogServe>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnChange", callback, context, out var slot))
            return;
        o.OnChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_get_Active", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogServe_get_Active(nint self)
    {
        var o = Get<TAudioLinkLogServe>(self);
        return Int(o.Active);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_get_Source", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TAudioLinkLogServe_get_Source(nint self)
    {
        var o = Get<TAudioLinkLogServe>(self);
        return o.Source;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_get_RecordLock", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogServe_get_RecordLock(nint self)
    {
        var o = Get<TAudioLinkLogServe>(self);
        return Int(o.RecordLock);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_get_Listeners", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogServe_get_Listeners(nint self, int* buffer, int size)
    {
        var o = Get<TAudioLinkLogServe>(self);
        return Copy(o.Listeners, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAudioLinkLogServe_get_Suspended", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAudioLinkLogServe_get_Suspended(nint self)
    {
        var o = Get<TAudioLinkLogServe>(self);
        return Int(o.Suspended);
    }

    // ---- TStandby (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TStandby_AllStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TStandby_AllStandby(nint self)
    {
        var o = Get<TStandby>(self);
        o.AllStandby();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TStandby_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TStandby_IRprocess(nint self, byte* ir, int irLength)
    {
        var o = Get<TStandby>(self);
        o.IRprocess(Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TStandby_Telegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TStandby_Telegram(byte sender, byte* buffer, int size)
    {
        return Copy(TStandby.Telegram(sender), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TStandby_OnResult", CallConvs = [typeof(CallConvCdecl)])]
    public static void TStandby_OnResult(nint self, nint callback, void* context)
    {
        var o = Get<TStandby>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnResult", callback, context, out var slot))
            return;
        o.OnResult += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    // ---- TAutoClock (MLsystem) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAutoClock_SetEnabled", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAutoClock_SetEnabled(nint self, int value)
    {
        var o = Get<TAutoClock>(self);
        o.SetEnabled(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAutoClock_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAutoClock_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TAutoClock>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAutoClock_RequestClock", CallConvs = [typeof(CallConvCdecl)])]
    public static void TAutoClock_RequestClock(nint self)
    {
        var o = Get<TAutoClock>(self);
        o.RequestClock();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TAutoClock_get_Enabled", CallConvs = [typeof(CallConvCdecl)])]
    public static int TAutoClock_get_Enabled(nint self)
    {
        var o = Get<TAutoClock>(self);
        return Int(o.Enabled);
    }

    // ---- TMLcentralSources (MLctrSrc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_FindByName", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_FindByName(nint self, byte* name)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.FindByName(Text(name)));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_FindBySource", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_FindBySource(nint self, byte source)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.FindBySource(source));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMLcentralSources>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_IRprocess(nint self, byte* ir, int irLength, int* handled)
    {
        var o = Get<TMLcentralSources>(self);
        var handledValue = *handled != 0;
        o.IRprocess(Bytes(ir, irLength), ref handledValue);
        *handled = Int(handledValue);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_BoxReset", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_BoxReset(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        o.BoxReset();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_AllHardStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_AllHardStandby(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        o.AllHardStandby();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_ResetAll", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_ResetAll(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        o.ResetAll();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_GetActiveSource", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLcentralSources_GetActiveSource(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return o.GetActiveSource();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_GetActivator", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLcentralSources_GetActivator(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return o.GetActivator();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_GetBusyDevice", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_GetBusyDevice(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.GetBusyDevice());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_GetBusyState", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLcentralSources_GetBusyState(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return o.GetBusyState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_GetLinkBits", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLcentralSources_GetLinkBits(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return o.GetLinkBits();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnActiveChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnActiveChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnActiveChange", callback, context, out var slot))
            return;
        o.OnActiveChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnActiveSourceChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnActiveSourceChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnActiveSourceChange", callback, context, out var slot))
            return;
        o.OnActiveSourceChange += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnVideoLinkStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnVideoLinkStatus(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnVideoLinkStatus", callback, context, out var slot))
            return;
        o.OnVideoLinkStatus += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, ushort, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnMuteByMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnMuteByMaster(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnMuteByMaster", callback, context, out var slot))
            return;
        o.OnMuteByMaster += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnReplaced", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnReplaced(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReplaced", callback, context, out var slot))
            return;
        o.OnReplaced += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnStandby(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStandby", callback, context, out var slot))
            return;
        o.OnStandby += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnReselected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnReselected(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReselected", callback, context, out var slot))
            return;
        o.OnReselected += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnHardStandbyFail", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnHardStandbyFail(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnHardStandbyFail", callback, context, out var slot))
            return;
        o.OnHardStandbyFail += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnConnectionChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnConnectionChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnConnectionChange", callback, context, out var slot))
            return;
        o.OnConnectionChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnSelectRejected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnSelectRejected(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSelectRejected", callback, context, out var slot))
            return;
        o.OnSelectRejected += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnNetSourceReplaced", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnNetSourceReplaced(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnNetSourceReplaced", callback, context, out var slot))
            return;
        o.OnNetSourceReplaced += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_OnSystemStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_OnSystemStatus(nint self, nint callback, void* context)
    {
        var o = Get<TMLcentralSources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSystemStatus", callback, context, out var slot))
            return;
        o.OnSystemStatus += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Radio", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Radio(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Radio);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Cd", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Cd(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Cd);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Atape", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Atape(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Atape);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Tv", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Tv(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Tv);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Vtape", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Vtape(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Vtape);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Vtape2", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Vtape2(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Vtape2);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Vaux", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Vaux(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Vaux);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Sat", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Sat(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Sat);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Nradio", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Nradio(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Nradio);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Nmusic", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Nmusic(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Nmusic);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Dvd", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Dvd(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Dvd);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Aaux", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_Aaux(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.Aaux);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_DoorCamera", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_DoorCamera(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.DoorCamera);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_ListenIn", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLcentralSources_get_ListenIn(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Handle(S(self), o.ListenIn);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_Devices", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLcentralSources_get_Devices(nint self, nint* buffer, int size)
    {
        var o = Get<TMLcentralSources>(self);
        return CopyHandles(S(self), o.Devices, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_InternetSwitch", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLcentralSources_get_InternetSwitch(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return o.InternetSwitch;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_VideoLinkStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static ushort TMLcentralSources_get_VideoLinkStatus(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return o.VideoLinkStatus;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_MasterReplaced", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLcentralSources_get_MasterReplaced(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Int(o.MasterReplaced);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_get_OriginalCompatibility", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLcentralSources_get_OriginalCompatibility(nint self)
    {
        var o = Get<TMLcentralSources>(self);
        return Int(o.OriginalCompatibility);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLcentralSources_set_OriginalCompatibility", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLcentralSources_set_OriginalCompatibility(nint self, int value)
    {
        var o = Get<TMLcentralSources>(self);
        o.OriginalCompatibility = value != 0;
    }

    // ---- TMLgenericDevice (MLgenDev) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_Reset", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_Reset(nint self, int notify)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Reset(notify != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_ActivateInternalState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_ActivateInternalState(nint self, StateRecord* record)
    {
        var o = Get<TMLgenericDevice>(self);
        o.ActivateInternalState(Record(record)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_Activate", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_Activate(nint self, byte activator)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Activate(activator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_SourceControl", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_SourceControl(nint self, byte key)
    {
        var o = Get<TMLgenericDevice>(self);
        o.SourceControl(key);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_HardStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_HardStandby(nint self, byte p3, byte p4, byte p5)
    {
        var o = Get<TMLgenericDevice>(self);
        o.HardStandby(p3, p4, p5);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_SoftStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_SoftStandby(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.SoftStandby();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_Play", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_Play(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Play();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_Stop", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_Stop(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Stop();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_Wind", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_Wind(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Wind();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_Rewind", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_Rewind(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Rewind();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_StepUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_StepUp(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.StepUp();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_StepDown", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_StepDown(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.StepDown();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_SendKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_SendKey(nint self, byte key)
    {
        var o = Get<TMLgenericDevice>(self);
        o.SendKey(key);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_SendNumber", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_SendNumber(nint self, byte n)
    {
        var o = Get<TMLgenericDevice>(self);
        o.SendNumber(n);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_GetLinkBits", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_GetLinkBits(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.GetLinkBits();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_SetType12", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_SetType12(nint self, byte mode)
    {
        var o = Get<TMLgenericDevice>(self);
        o.SetType12(mode);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_DoStatusChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_DoStatusChange(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        o.DoStatusChange();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TMLgenericDevice>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_TGIRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_TGIRprocess(nint self, byte* ir, int irLength, int* handled)
    {
        var o = Get<TMLgenericDevice>(self);
        var handledValue = *handled != 0;
        o.TGIRprocess(Bytes(ir, irLength), ref handledValue);
        *handled = Int(handledValue);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_IsSourceControlKey", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_IsSourceControlKey(byte key)
    {
        return Int(TMLgenericDevice.IsSourceControlKey(key));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnActiveChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnActiveChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnActiveChange", callback, context, out var slot))
            return;
        o.OnActiveChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnStatusChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnStatusChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStatusChange", callback, context, out var slot))
            return;
        o.OnStatusChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnMuteByMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnMuteByMaster(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnMuteByMaster", callback, context, out var slot))
            return;
        o.OnMuteByMaster += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnReplaced", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnReplaced(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReplaced", callback, context, out var slot))
            return;
        o.OnReplaced += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnStandby(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStandby", callback, context, out var slot))
            return;
        o.OnStandby += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnReselected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnReselected(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReselected", callback, context, out var slot))
            return;
        o.OnReselected += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnHardStandbyFail", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnHardStandbyFail(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnHardStandbyFail", callback, context, out var slot))
            return;
        o.OnHardStandbyFail += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnConnectionChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnConnectionChange(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnConnectionChange", callback, context, out var slot))
            return;
        o.OnConnectionChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnNetSourceReplaced", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnNetSourceReplaced(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnNetSourceReplaced", callback, context, out var slot))
            return;
        o.OnNetSourceReplaced += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnSelectRejected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnSelectRejected(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSelectRejected", callback, context, out var slot))
            return;
        o.OnSelectRejected += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, void>)fn)((void*)ctx, Handle(s, a0), a1);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_OnSystemStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_OnSystemStatus(nint self, nint callback, void* context)
    {
        var o = Get<TMLgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSystemStatus", callback, context, out var slot))
            return;
        o.OnSystemStatus += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Owner", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TMLgenericDevice_get_Owner(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Handle(S(self), o.Owner);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_FriendlyName", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_FriendlyName(nint self, byte* buffer, int size)
    {
        var o = Get<TMLgenericDevice>(self);
        return CopyText(o.FriendlyName, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Source", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_Source(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return (byte)o.Source;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_set_Source", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_set_Source(nint self, byte value)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Source = (MlSource)value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_IrLink", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_IrLink(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.IrLink;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Beo4Key", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_Beo4Key(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.Beo4Key;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_set_Beo4Key", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_set_Beo4Key(nint self, byte value)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Beo4Key = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_IrByte0", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_IrByte0(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.IrByte0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_IrByte2", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_IrByte2(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.IrByte2;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Audio", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_Audio(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.Audio);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_AcceptsNumber", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_AcceptsNumber(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.AcceptsNumber);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_StatusActivity", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_StatusActivity(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.StatusActivity;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_StatusPosition", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_StatusPosition(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.StatusPosition;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_LastDigit", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_LastDigit(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.LastDigit;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_set_LastDigit", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_set_LastDigit(nint self, byte value)
    {
        var o = Get<TMLgenericDevice>(self);
        o.LastDigit = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_StatusMediaPosition", CallConvs = [typeof(CallConvCdecl)])]
    public static ushort TMLgenericDevice_get_StatusMediaPosition(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.StatusMediaPosition;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Type12", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_Type12(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.Type12;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_ListenLink", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_ListenLink(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.ListenLink);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_ListenLocal", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_ListenLocal(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.ListenLocal);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Field63", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_Field63(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.Field63);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Field64", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_Field64(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.Field64);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Field65", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_Field65(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.Field65;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Active", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_Active(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.Active);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Activator", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_Activator(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.Activator;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_StatusText", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_StatusText(nint self, byte* buffer, int size)
    {
        var o = Get<TMLgenericDevice>(self);
        return CopyText(o.StatusText, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_SelectedByIrType2", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_SelectedByIrType2(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return Int(o.SelectedByIrType2);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_InternetSwitch", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_InternetSwitch(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.InternetSwitch;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_LastNetSource", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_LastNetSource(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.LastNetSource;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_RejectCode", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TMLgenericDevice_get_RejectCode(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.RejectCode;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_get_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLgenericDevice_get_Timeout(nint self)
    {
        var o = Get<TMLgenericDevice>(self);
        return o.Timeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLgenericDevice_set_Timeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLgenericDevice_set_Timeout(nint self, int value)
    {
        var o = Get<TMLgenericDevice>(self);
        o.Timeout = value;
    }

    // ---- TMLlistenInDevice (MLgenDev) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLlistenInDevice_ListenIn", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLlistenInDevice_ListenIn(nint self, byte activator)
    {
        var o = Get<TMLlistenInDevice>(self);
        o.ListenIn(activator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLlistenInDevice_ActiveSourceTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLlistenInDevice_ActiveSourceTelegram(byte destination, byte sender, byte* buffer, int size)
    {
        return Copy(TMLlistenInDevice.ActiveSourceTelegram(destination, sender), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLlistenInDevice_get_ActiveSourceTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TMLlistenInDevice_get_ActiveSourceTimeout(nint self)
    {
        var o = Get<TMLlistenInDevice>(self);
        return o.ActiveSourceTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TMLlistenInDevice_set_ActiveSourceTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TMLlistenInDevice_set_ActiveSourceTimeout(nint self, int value)
    {
        var o = Get<TMLlistenInDevice>(self);
        o.ActiveSourceTimeout = value;
    }

    // ---- TPCgenericDevice (PCgenDev) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_UpdateState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_UpdateState(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        o.UpdateState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_BroadcastStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_BroadcastStatus(nint self, byte kind)
    {
        var o = Get<TPCgenericDevice>(self);
        o.BroadcastStatus(kind);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_DoStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_DoStatus(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        o.DoStatus();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TPCgenericDevice>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_IRprocess(nint self, byte* ir, int irLength, int* handled)
    {
        var o = Get<TPCgenericDevice>(self);
        var handledValue = *handled != 0;
        o.IRprocess(Bytes(ir, irLength), ref handledValue);
        *handled = Int(handledValue);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SendPriSystemStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SendPriSystemStatus(nint self, byte destination)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SendPriSystemStatus(destination);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SendSourceStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SendSourceStatus(nint self, byte kind, byte a, byte p4, byte p5, byte p6)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SendSourceStatus(kind, a, p4, p5, p6);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SendAsciiStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SendAsciiStatus(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SendAsciiStatus();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_ActivateLocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_ActivateLocallySelected(nint self, byte activator)
    {
        var o = Get<TPCgenericDevice>(self);
        o.ActivateLocallySelected(activator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_DeactivateLocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_DeactivateLocallySelected(nint self, int byStandby)
    {
        var o = Get<TPCgenericDevice>(self);
        o.DeactivateLocallySelected(byStandby != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_Deblank", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_Deblank(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        o.Deblank();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetDistributingKeepActivator", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetDistributingKeepActivator(nint self, int value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetDistributingKeepActivator(value != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetDistributing", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetDistributing(nint self, int value, byte activator)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetDistributing(value != 0, activator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetActivator", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetActivator(nint self, byte activator)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetActivator(activator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetPosition", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetPosition(nint self, byte position)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetPosition(position);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetDisplayText", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetDisplayText(nint self, byte* text)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetDisplayText(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SendStaticText", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SendStaticText(nint self, byte* header, int headerLength, byte* text)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SendStaticText(Bytes(header, headerLength), Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_StaticTextTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_StaticTextTelegram(nint self, byte* header, int headerLength, byte* text, byte* buffer, int size)
    {
        var o = Get<TPCgenericDevice>(self);
        return Copy(o.StaticTextTelegram(Bytes(header, headerLength), Text(text)), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetNavState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetNavState(nint self, int value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetNavState(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_NavStateEvent", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_NavStateEvent(nint self, int value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.NavStateEvent(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_GetNavState", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_GetNavState(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.GetNavState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SendNavigatorStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SendNavigatorStatus(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SendNavigatorStatus();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_IsAlias", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_IsAlias(byte* name, byte source)
    {
        return Int(TPCgenericDevice.IsAlias(Text(name), source));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_SetSpeakerMode", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_SetSpeakerMode(nint self, byte value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.SetSpeakerMode(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_GetSpeakerMode", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_GetSpeakerMode(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.GetSpeakerMode();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_GetMenuName", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_GetMenuName(nint self, byte* buffer, int size)
    {
        var o = Get<TPCgenericDevice>(self);
        return CopyText(o.GetMenuName(), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_WantedSignalType", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_WantedSignalType(nint registry, byte index)
    {
        return TPCgenericDevice.WantedSignalType(GetOrNull<TMLserverSettings>(registry)!, index);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnDistributingChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnDistributingChange(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDistributingChange", callback, context, out var slot))
            return;
        o.OnDistributingChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnLocallySelectedChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnLocallySelectedChange(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnLocallySelectedChange", callback, context, out var slot))
            return;
        o.OnLocallySelectedChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnStateChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnStateChange(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStateChange", callback, context, out var slot))
            return;
        o.OnStateChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnReselect", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnReselect(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReselect", callback, context, out var slot))
            return;
        o.OnReselect += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnNavigatorActivate", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnNavigatorActivate(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnNavigatorActivate", callback, context, out var slot))
            return;
        o.OnNavigatorActivate += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnStatus(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnStatus", callback, context, out var slot))
            return;
        o.OnStatus += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnKey(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnKey", callback, context, out var slot))
            return;
        o.OnKey += (a0, a1, a2, a3, a4) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, byte, byte, byte, byte, void>)fn)((void*)ctx, Handle(s, a0), a1, a2, a3, a4);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnSelect", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnSelect(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSelect", callback, context, out var slot))
            return;
        o.OnSelect += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_OnDeactivatedByStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_OnDeactivatedByStandby(nint self, nint callback, void* context)
    {
        var o = Get<TPCgenericDevice>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDeactivatedByStandby", callback, context, out var slot))
            return;
        o.OnDeactivatedByStandby += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_Source", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_Source(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.Source;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_Source", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_Source(nint self, byte value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.Source = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_LinkId", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_LinkId(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.LinkId;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_LinkKey", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_LinkKey(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.LinkKey;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_LinkKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_LinkKey(nint self, byte value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.LinkKey = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_IrByte0", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_IrByte0(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.IrByte0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_IrByte2", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_IrByte2(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.IrByte2;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_IrAlways", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_IrAlways(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.IrAlways);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_SendTextStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_SendTextStatus(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.SendTextStatus);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_AutoDeblank", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_AutoDeblank(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.AutoDeblank);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_MasterNode", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_MasterNode(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.MasterNode;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_Audio", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_Audio(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.Audio);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_PositionFromConnect", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_PositionFromConnect(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.PositionFromConnect);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_StatusToRequesterOnly", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_StatusToRequesterOnly(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.StatusToRequesterOnly);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_Requester", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_Requester(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.Requester;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_Distributing", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_Distributing(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.Distributing);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_LocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_LocallySelected(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.LocallySelected);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_Activator", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_Activator(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.Activator;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_State", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_State(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.State;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_Position", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_Position(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.Position;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_PositionStore", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_PositionStore(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.PositionStore;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_PositionStore", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_PositionStore(nint self, byte value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.PositionStore = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_TimeValue", CallConvs = [typeof(CallConvCdecl)])]
    public static ushort TPCgenericDevice_get_TimeValue(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.TimeValue;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_DisplayText", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_DisplayText(nint self, byte* buffer, int size)
    {
        var o = Get<TPCgenericDevice>(self);
        return CopyText(o.DisplayText, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_TextLength", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_TextLength(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.TextLength;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_TextLength", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_TextLength(nint self, byte value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.TextLength = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_TextTwice", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_TextTwice(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.TextTwice);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_TextTwice", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_TextTwice(nint self, int value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.TextTwice = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_NavigatorState", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_NavigatorState(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.NavigatorState;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_SlNavigatorValue", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_SlNavigatorValue(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.SlNavigatorValue;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_ScreenFormat", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_ScreenFormat(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.ScreenFormat;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_WantedSignal", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_WantedSignal(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.WantedSignal;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_WantedSignalChanged", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_WantedSignalChanged(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.WantedSignalChanged;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_LinkConnectSender", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_LinkConnectSender(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.LinkConnectSender;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_LinkConnectSender", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_LinkConnectSender(nint self, byte value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.LinkConnectSender = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_MenuNameKey", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_MenuNameKey(nint self, byte* buffer, int size)
    {
        var o = Get<TPCgenericDevice>(self);
        return CopyText(o.MenuNameKey, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_set_MenuNameKey", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCgenericDevice_set_MenuNameKey(nint self, byte* value)
    {
        var o = Get<TPCgenericDevice>(self);
        o.MenuNameKey = Text(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_IsActive", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCgenericDevice_get_IsActive(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return Int(o.IsActive);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCgenericDevice_get_SpeakerMode", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCgenericDevice_get_SpeakerMode(nint self)
    {
        var o = Get<TPCgenericDevice>(self);
        return o.SpeakerMode;
    }

    // ---- TPCsources (PCsrc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_BusyHandler", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_BusyHandler(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.BusyHandler());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_BusyState", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCsources_BusyState(nint self)
    {
        var o = Get<TPCsources>(self);
        return o.BusyState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_SourceOfLocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCsources_SourceOfLocallySelected(nint self)
    {
        var o = Get<TPCsources>(self);
        return o.SourceOfLocallySelected();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_SourceOfDistributing", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCsources_SourceOfDistributing(nint self)
    {
        var o = Get<TPCsources>(self);
        return o.SourceOfDistributing();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_FindByName", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_FindByName(nint self, byte* name)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.FindByName(Text(name)));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_FindBySource", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_FindBySource(nint self, byte source)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.FindBySource(source));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_SendStandbyTerminated", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_SendStandbyTerminated(nint self, byte destination, byte sender, byte source)
    {
        var o = Get<TPCsources>(self);
        o.SendStandbyTerminated(destination, sender, source);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TPCsources>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_IRprocess(nint self, byte* ir, int irLength, int* handled)
    {
        var o = Get<TPCsources>(self);
        var handledValue = *handled != 0;
        o.IRprocess(Bytes(ir, irLength), ref handledValue);
        *handled = Int(handledValue);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_AllStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_AllStandby(nint self)
    {
        var o = Get<TPCsources>(self);
        o.AllStandby();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_ShutdownDistributingDevice", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_ShutdownDistributingDevice(nint self, byte source)
    {
        var o = Get<TPCsources>(self);
        o.ShutdownDistributingDevice(source);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_SourceName", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCsources_SourceName(byte source, byte* buffer, int size)
    {
        return CopyText(TPCsources.SourceName(source), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnDeviceChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnDeviceChange(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDeviceChange", callback, context, out var slot))
            return;
        o.OnDeviceChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnSelect", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnSelect(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSelect", callback, context, out var slot))
            return;
        o.OnSelect += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnDeactivatedByStandby", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnDeactivatedByStandby(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnDeactivatedByStandby", callback, context, out var slot))
            return;
        o.OnDeactivatedByStandby += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnReselect", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnReselect(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReselect", callback, context, out var slot))
            return;
        o.OnReselect += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnReactivateFromML", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnReactivateFromML(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnReactivateFromML", callback, context, out var slot))
            return;
        o.OnReactivateFromML += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnKeyDenied", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnKeyDenied(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnKeyDenied", callback, context, out var slot))
            return;
        o.OnKeyDenied += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_OnAfterDeviceChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCsources_OnAfterDeviceChange(nint self, nint callback, void* context)
    {
        var o = Get<TPCsources>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnAfterDeviceChange", callback, context, out var slot))
            return;
        o.OnAfterDeviceChange += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_SystemConfiguration", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCsources_get_SystemConfiguration(nint self)
    {
        var o = Get<TPCsources>(self);
        return o.SystemConfiguration;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_WithSl", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCsources_get_WithSl(nint self)
    {
        var o = Get<TPCsources>(self);
        return Int(o.WithSl);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_AudioMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_AudioMaster(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.AudioMaster);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_VideoMaster", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_VideoMaster(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.VideoMaster);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_SLhandler", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_SLhandler(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.SLhandler);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Sound", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Sound(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Sound);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Cd", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Cd(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Cd);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Tv", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Tv(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Tv);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Music", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Music(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Music);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Radio", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Radio(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Radio);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Dvd", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Dvd(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Dvd);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Navigator", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Navigator(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Navigator);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Photo", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Photo(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Photo);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Web", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Web(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Web);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Video", CallConvs = [typeof(CallConvCdecl)])]
    public static nint TPCsources_get_Video(nint self)
    {
        var o = Get<TPCsources>(self);
        return Handle(S(self), o.Video);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_Devices", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCsources_get_Devices(nint self, nint* buffer, int size)
    {
        var o = Get<TPCsources>(self);
        return CopyHandles(S(self), o.Devices, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_AnyDistributing", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCsources_get_AnyDistributing(nint self)
    {
        var o = Get<TPCsources>(self);
        return Int(o.AnyDistributing);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCsources_get_AnyLocallySelected", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCsources_get_AnyLocallySelected(nint self)
    {
        var o = Get<TPCsources>(self);
        return Int(o.AnyLocallySelected);
    }

    // ---- TPCMLmaster (PCsrc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_Administers", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCMLmaster_Administers(nint self, byte source)
    {
        var o = Get<TPCMLmaster>(self);
        return Int(o.Administers(source));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_AddDevice", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_AddDevice(nint self, nint device)
    {
        var o = Get<TPCMLmaster>(self);
        o.AddDevice(GetOrNull<TPCgenericDevice>(device)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_StopAll", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_StopAll(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        o.StopAll();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_Fake_Link_Connect_Command", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_Fake_Link_Connect_Command(nint self, byte source)
    {
        var o = Get<TPCMLmaster>(self);
        o.Fake_Link_Connect_Command(source);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_IRprocess(nint self, byte* ir, int irLength)
    {
        var o = Get<TPCMLmaster>(self);
        o.IRprocess(Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_Shutdown", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_Shutdown(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        o.Shutdown();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_ActivateInternalState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_ActivateInternalState(nint self, byte state, byte requester, byte activator, byte source, byte extra)
    {
        var o = Get<TPCMLmaster>(self);
        o.ActivateInternalState(state, requester, activator, source, extra);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_SendLinkConnectStatus", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_SendLinkConnectStatus(nint self, byte destination, byte source, byte type, byte p5, ushort p6)
    {
        var o = Get<TPCMLmaster>(self);
        o.SendLinkConnectStatus(destination, source, type, p5, p6);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TPCMLmaster>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_OnKeyDenied", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_OnKeyDenied(nint self, nint callback, void* context)
    {
        var o = Get<TPCMLmaster>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnKeyDenied", callback, context, out var slot))
            return;
        o.OnKeyDenied += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_get_Node", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCMLmaster_get_Node(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        return o.Node;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_get_ActiveSourceDefault", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCMLmaster_get_ActiveSourceDefault(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        return o.ActiveSourceDefault;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_set_ActiveSourceDefault", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_set_ActiveSourceDefault(nint self, byte value)
    {
        var o = Get<TPCMLmaster>(self);
        o.ActiveSourceDefault = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_get_ActiveSourceDefaultForce", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCMLmaster_get_ActiveSourceDefaultForce(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        return Int(o.ActiveSourceDefaultForce);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_set_ActiveSourceDefaultForce", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_set_ActiveSourceDefaultForce(nint self, int value)
    {
        var o = Get<TPCMLmaster>(self);
        o.ActiveSourceDefaultForce = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_get_Devices", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCMLmaster_get_Devices(nint self, nint* buffer, int size)
    {
        var o = Get<TPCMLmaster>(self);
        return CopyHandles(S(self), o.Devices, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_get_TimeoutUpdSrcUsers", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCMLmaster_get_TimeoutUpdSrcUsers(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        return o.TimeoutUpdSrcUsers;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_set_TimeoutUpdSrcUsers", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_set_TimeoutUpdSrcUsers(nint self, int value)
    {
        var o = Get<TPCMLmaster>(self);
        o.TimeoutUpdSrcUsers = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_get_TimeoutDisconListeners", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCMLmaster_get_TimeoutDisconListeners(nint self)
    {
        var o = Get<TPCMLmaster>(self);
        return o.TimeoutDisconListeners;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCMLmaster_set_TimeoutDisconListeners", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCMLmaster_set_TimeoutDisconListeners(nint self, int value)
    {
        var o = Get<TPCMLmaster>(self);
        o.TimeoutDisconListeners = value;
    }

    // ---- TPCSLhandler (PCsrc) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_ReadScreenSettings", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_ReadScreenSettings(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        o.ReadScreenSettings();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_Administers", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCSLhandler_Administers(nint self, byte source)
    {
        var o = Get<TPCSLhandler>(self);
        return Int(o.Administers(source));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_AddDevice", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_AddDevice(nint self, nint device)
    {
        var o = Get<TPCSLhandler>(self);
        o.AddDevice(GetOrNull<TPCgenericDevice>(device)!);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_StopAll", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_StopAll(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        o.StopAll();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_SourceConnectStatusTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCSLhandler_SourceConnectStatusTelegram(byte destination, byte source, byte p, byte* buffer, int size)
    {
        return Copy(TPCSLhandler.SourceConnectStatusTelegram(destination, source, p), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_SourceConnectStatusTelegram_2", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCSLhandler_SourceConnectStatusTelegram_2(byte destination, byte source, byte p1, byte p4, byte* buffer, int size)
    {
        return Copy(TPCSLhandler.SourceConnectStatusTelegram(destination, source, p1, p4), buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_SourceOfDistributing", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCSLhandler_SourceOfDistributing(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        return o.SourceOfDistributing();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_ScreenFormat", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_ScreenFormat(nint self, byte code, byte* format, byte* keep)
    {
        var o = Get<TPCSLhandler>(self);
        o.ScreenFormat(code, out *format, out *keep);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TPCSLhandler>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_IRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_IRprocess(nint self, byte* ir, int irLength)
    {
        var o = Get<TPCSLhandler>(self);
        o.IRprocess(Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_ActivateInternalState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_ActivateInternalState(nint self, byte state)
    {
        var o = Get<TPCSLhandler>(self);
        o.ActivateInternalState(state);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_Shutdown", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_Shutdown(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        o.Shutdown();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_OnKeyDenied", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPCSLhandler_OnKeyDenied(nint self, nint callback, void* context)
    {
        var o = Get<TPCSLhandler>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnKeyDenied", callback, context, out var slot))
            return;
        o.OnKeyDenied += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_get_Node", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPCSLhandler_get_Node(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        return o.Node;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_get_PictureFormat", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCSLhandler_get_PictureFormat(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        return o.PictureFormat;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_get_KeepAspectRatio", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCSLhandler_get_KeepAspectRatio(nint self)
    {
        var o = Get<TPCSLhandler>(self);
        return o.KeepAspectRatio;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPCSLhandler_get_Devices", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPCSLhandler_get_Devices(nint self, nint* buffer, int size)
    {
        var o = Get<TPCSLhandler>(self);
        return CopyHandles(S(self), o.Devices, buffer, size);
    }

    // ---- TBOaudio (BOaudio) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetVersion", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetVersion(nint self, int version)
    {
        var o = Get<TBOaudio>(self);
        o.SetVersion(version != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_IsAdjusting", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_IsAdjusting(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.IsAdjusting());
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetDisplayText", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetDisplayText(nint self, byte* text)
    {
        var o = Get<TBOaudio>(self);
        o.SetDisplayText(Text(text));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_TGprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_TGprocess(nint self, byte* tg, int tgLength)
    {
        var o = Get<TBOaudio>(self);
        o.TGprocess(Bytes(tg, tgLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_TGIRprocess", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_TGIRprocess(nint self, byte* ir, int irLength)
    {
        var o = Get<TBOaudio>(self);
        o.TGIRprocess(Bytes(ir, irLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SoundTelegram", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SoundTelegram(nint self, nint sender, byte obj, byte* d, int dLength)
    {
        var o = Get<TBOaudio>(self);
        o.SoundTelegram(GetOrNull<object>(sender)!, (UsbObject)obj, Bytes(d, dLength));
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_Initialize", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_Initialize(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.Initialize();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_Uninitialize", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_Uninitialize(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.Uninitialize();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_RequestSound", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_RequestSound(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.RequestSound();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_RequestHeadphoneSwitch", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_RequestHeadphoneSwitch(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.RequestHeadphoneSwitch();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_VolumeUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_VolumeUp(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.VolumeUp();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_VolumeDn", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_VolumeDn(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.VolumeDn();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_BassUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_BassUp(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.BassUp();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_BassDn", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_BassDn(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.BassDn();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_TrebleUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_TrebleUp(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.TrebleUp();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_TrebleDn", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_TrebleDn(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.TrebleDn();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_BalanceUp", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_BalanceUp(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.BalanceUp();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_BalanceDn", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_BalanceDn(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.BalanceDn();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_VolumeChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_VolumeChange(nint self, byte value)
    {
        var o = Get<TBOaudio>(self);
        o.VolumeChange(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_BalanceChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_BalanceChange(nint self, byte value)
    {
        var o = Get<TBOaudio>(self);
        o.BalanceChange(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_BassChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_BassChange(nint self, byte value)
    {
        var o = Get<TBOaudio>(self);
        o.BassChange(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_TrebleChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_TrebleChange(nint self, byte value)
    {
        var o = Get<TBOaudio>(self);
        o.TrebleChange(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_LoudnessChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_LoudnessChange(nint self, int on)
    {
        var o = Get<TBOaudio>(self);
        o.LoudnessChange(on != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetSound", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetSound(nint self, int volume, int balance, int bass, int treble, int loudness)
    {
        var o = Get<TBOaudio>(self);
        o.SetSound(volume, balance, bass, treble, loudness != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SaveDefaults", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SaveDefaults(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.SaveDefaults();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_LoadDefaults", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_LoadDefaults(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.LoadDefaults();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetSoundSwSource", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetSoundSwSource(nint self, byte source)
    {
        var o = Get<TBOaudio>(self);
        o.SetSoundSwSource(source);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetSoundSw", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetSoundSw(nint self, byte source, byte distribute, byte data, byte mute)
    {
        var o = Get<TBOaudio>(self);
        o.SetSoundSw(source, distribute, data, mute);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetHeadphoneMute", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetHeadphoneMute(nint self, int mute)
    {
        var o = Get<TBOaudio>(self);
        o.SetHeadphoneMute(mute != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetHeadphoneMuteNotify", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetHeadphoneMuteNotify(nint self, int mute)
    {
        var o = Get<TBOaudio>(self);
        o.SetHeadphoneMuteNotify(mute != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetPowerLinkPower", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetPowerLinkPower(nint self, int on)
    {
        var o = Get<TBOaudio>(self);
        o.SetPowerLinkPower(on != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetSpeakerMute", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetSpeakerMute(nint self, int mute)
    {
        var o = Get<TBOaudio>(self);
        o.SetSpeakerMute(mute != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetSpeakerMuteNotify", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetSpeakerMuteNotify(nint self, int mute)
    {
        var o = Get<TBOaudio>(self);
        o.SetSpeakerMuteNotify(mute != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_SetSoundActive", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_SetSoundActive(nint self, int active)
    {
        var o = Get<TBOaudio>(self);
        o.SetSoundActive(active != 0);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_VideoSourceSelected", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_VideoSourceSelected(nint self)
    {
        var o = Get<TBOaudio>(self);
        o.VideoSourceSelected();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_OnHeadphoneSwitch", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_OnHeadphoneSwitch(nint self, nint callback, void* context)
    {
        var o = Get<TBOaudio>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnHeadphoneSwitch", callback, context, out var slot))
            return;
        o.OnHeadphoneSwitch += () =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, void>)fn)((void*)ctx);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_OnSound", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_OnSound(nint self, nint callback, void* context)
    {
        var o = Get<TBOaudio>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSound", callback, context, out var slot))
            return;
        o.OnSound += () =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, void>)fn)((void*)ctx);
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_OnSpeakerMute", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_OnSpeakerMute(nint self, nint callback, void* context)
    {
        var o = Get<TBOaudio>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSpeakerMute", callback, context, out var slot))
            return;
        o.OnSpeakerMute += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_OnHeadphoneMuteChange", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_OnHeadphoneMuteChange(nint self, nint callback, void* context)
    {
        var o = Get<TBOaudio>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnHeadphoneMuteChange", callback, context, out var slot))
            return;
        o.OnHeadphoneMuteChange += (a0, a1) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, int, void>)fn)((void*)ctx, Handle(s, a0), Int(a1));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_OnVolume", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_OnVolume(nint self, nint callback, void* context)
    {
        var o = Get<TBOaudio>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnVolume", callback, context, out var slot))
            return;
        o.OnVolume += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_OnSpeakerVolume", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_OnSpeakerVolume(nint self, nint callback, void* context)
    {
        var o = Get<TBOaudio>(self);
        var s = S(self);
        if (!s.SetSlot(o, "OnSpeakerVolume", callback, context, out var slot))
            return;
        o.OnSpeakerVolume += (a0) =>
        {
            var (fn, ctx) = slot.Get();
            if (fn == 0)
                return;
            ((delegate* unmanaged[Cdecl]<void*, nint, void>)fn)((void*)ctx, Handle(s, a0));
        };
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_Volume", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_Volume(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.Volume;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_Balance", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_Balance(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.Balance;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_Bass", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_Bass(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.Bass;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_Treble", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_Treble(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.Treble;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_Loudness", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_Loudness(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.Loudness);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_VolumeMin", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_VolumeMin(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.VolumeMin;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_VolumeMax", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_VolumeMax(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.VolumeMax;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_BalanceMin", CallConvs = [typeof(CallConvCdecl)])]
    public static sbyte TBOaudio_get_BalanceMin(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.BalanceMin;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_BalanceMax", CallConvs = [typeof(CallConvCdecl)])]
    public static sbyte TBOaudio_get_BalanceMax(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.BalanceMax;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_BassMin", CallConvs = [typeof(CallConvCdecl)])]
    public static sbyte TBOaudio_get_BassMin(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.BassMin;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_BassMax", CallConvs = [typeof(CallConvCdecl)])]
    public static sbyte TBOaudio_get_BassMax(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.BassMax;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_TrebleMin", CallConvs = [typeof(CallConvCdecl)])]
    public static sbyte TBOaudio_get_TrebleMin(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.TrebleMin;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_TrebleMax", CallConvs = [typeof(CallConvCdecl)])]
    public static sbyte TBOaudio_get_TrebleMax(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.TrebleMax;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_UserSound", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_UserSound(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.UserSound);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_set_UserSound", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_set_UserSound(nint self, int value)
    {
        var o = Get<TBOaudio>(self);
        o.UserSound = value != 0;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_SoundSwSource", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_SoundSwSource(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.SoundSwSource;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_SoundSwDistribute", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_SoundSwDistribute(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.SoundSwDistribute;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_SoundSwData", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_SoundSwData(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.SoundSwData;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_SoundSwMute", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_SoundSwMute(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.SoundSwMute;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_HeadphonePlugged", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_HeadphonePlugged(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.HeadphonePlugged);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_HeadphoneMute", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_HeadphoneMute(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.HeadphoneMute);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_PowerLinkPower", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_PowerLinkPower(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.PowerLinkPower);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_SpeakerMute", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_SpeakerMute(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.SpeakerMute);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_SoundActive", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_SoundActive(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.SoundActive);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_Version", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_Version(nint self)
    {
        var o = Get<TBOaudio>(self);
        return Int(o.Version);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_AdjustMode", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TBOaudio_get_AdjustMode(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.AdjustMode;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_DisplayText", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_DisplayText(nint self, byte* buffer, int size)
    {
        var o = Get<TBOaudio>(self);
        return CopyText(o.DisplayText, buffer, size);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_MixerMuteTime", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_MixerMuteTime(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.MixerMuteTime;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_MixerPriority", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_MixerPriority(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.MixerPriority;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_AdjustTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_AdjustTimeout(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.AdjustTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_set_AdjustTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_set_AdjustTimeout(nint self, int value)
    {
        var o = Get<TBOaudio>(self);
        o.AdjustTimeout = value;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_get_DisplayTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static int TBOaudio_get_DisplayTimeout(nint self)
    {
        var o = Get<TBOaudio>(self);
        return o.DisplayTimeout;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TBOaudio_set_DisplayTimeout", CallConvs = [typeof(CallConvCdecl)])]
    public static void TBOaudio_set_DisplayTimeout(nint self, int value)
    {
        var o = Get<TBOaudio>(self);
        o.DisplayTimeout = value;
    }

    // ---- TPLmsgCtr (PLmsgCtr) ----

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_AddBits", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_AddBits(nint self, byte value, byte count)
    {
        var o = Get<TPLmsgCtr>(self);
        o.AddBits(value, count);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_Clear", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_Clear(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.Clear();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_VolToPL", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPLmsgCtr_VolToPL(byte volume)
    {
        return TPLmsgCtr.VolToPL(volume);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_LsToPLAdr", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPLmsgCtr_LsToPLAdr(nint self, byte key)
    {
        var o = Get<TPLmsgCtr>(self);
        return o.LsToPLAdr(key);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_ActivityMap", CallConvs = [typeof(CallConvCdecl)])]
    public static byte TPLmsgCtr_ActivityMap(byte value)
    {
        return TPLmsgCtr.ActivityMap(value);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_CollectSourceState", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_CollectSourceState(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.CollectSourceState();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_BuildVolumeMsg", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_BuildVolumeMsg(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.BuildVolumeMsg();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_BuildSourceMsg", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_BuildSourceMsg(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.BuildSourceMsg();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_TriggerSource", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_TriggerSource(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.TriggerSource();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_TriggerVolume", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_TriggerVolume(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.TriggerVolume();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_SendVolume", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_SendVolume(nint self, byte volume)
    {
        var o = Get<TPLmsgCtr>(self);
        o.SendVolume(volume);
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_Unhook", CallConvs = [typeof(CallConvCdecl)])]
    public static void TPLmsgCtr_Unhook(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        o.Unhook();
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_get_StaticPLAdr", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPLmsgCtr_get_StaticPLAdr(nint self)
    {
        var o = Get<TPLmsgCtr>(self);
        return o.StaticPLAdr;
    }

    [UnmanagedCallersOnly(EntryPoint = "mlsrv_TPLmsgCtr_get_Message", CallConvs = [typeof(CallConvCdecl)])]
    public static int TPLmsgCtr_get_Message(nint self, byte* buffer, int size)
    {
        var o = Get<TPLmsgCtr>(self);
        return Copy(o.Message, buffer, size);
    }
}
