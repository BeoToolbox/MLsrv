/*
 * mlsrv.h - C interface of MLsrv (Master Link server of the B&O BeoPort, rebuild of the ML units of BeoIpcML).
 *
 * One function per public member of the public MLsrv classes (C# dotnet/src/MLsrv = C++ cpp/src/MLsrv), nothing else:
 *   mlsrv_<Class>_<Method>           method (static methods have no self parameter)
 *   mlsrv_<Class>_get_<Property>     property getter, mlsrv_<Class>_set_<Property> property setter
 *   mlsrv_<Class>_<Event>            event: sets the C callback of this event of this object for this context (NULL removes it)
 *   mlsrv_<Class>_<Name>_2           second overload of a method
 *   mlsrv_<Class>_<Property>         property of type Action (VCL event property, TTimer.OnTimer): sets the one C
 *                                    callback of this object (NULL removes it)
 *   mlsrv_<Class>_Create, _Destroy   public constructor (_Create_2 ... for overloads) and release of an object the
 *                                    host made with it; only for objects made by _Create, never for objects reached
 *                                    through properties (they belong to their owner, e.g. the admin). Destroy an
 *                                    object before the objects passed to its _Create. A class that declares the Delphi
 *                                    destructor (method Destroy, e.g. THWpostOffice: closes the box) has no separate
 *                                    _Destroy: mlsrv_<Class>_Destroy is that method and afterwards also frees an object
 *                                    made by mlsrv_<Class>_Create; the _Destroy of a subclass calls it before freeing.
 *   mlsrv_<Enum>_<Member>            public enum of MLsrv: C enum constants, mlsrv_<Enum> is its underlying type
 *   mlsrv_<Class>_<Name>             public constant of a class (#define); a static readonly string[] table is an
 *                                    initializer list for a const char* array
 * Rebuild-specific members of MLsrv (not in the original): TMLserverSettings, TTimer.ProcessTimers, TTimer.NextDue,
 * TUSBMLproxy.Poll and the USB access in TMLServerWDM. A member is declared once, at the class that declares it; a
 * derived handle is passed by a cast (e.g. (mlsrv_TMLgenericDevice*)radio). Overrides are reached that way too.
 *
 * Threads: every call runs synchronously in the thread of the caller. MLsrv has no thread of its own; as the message
 * loop of the original EXE, the host drives it with mlsrv_TTimer_ProcessTimers, mlsrv_TTimer_get_NextDue and
 * mlsrv_TUSBMLproxy_Poll and makes all calls in that one thread (mlsrvcontrol does this, see mlsrvcontrol.h).
 * Callbacks arrive from the thread that drives Poll and ProcessTimers. The time base of ProcessTimers and NextDue is
 * TickCount64: milliseconds of GetTickCount64 (Windows) or CLOCK_MONOTONIC (elsewhere), as .NET Environment.TickCount64.
 *
 * Errors: no exception leaves a function. An mlsrv_ function that catches an exception of MLsrv (where C# throws, e.g.
 * mlsrv_TMLserverAdmin_Start without box: "USB Device not found") returns 0, NULL, -1 (strings and arrays) or nothing
 * and keeps the message for the calling thread: mlsrv_LastError. A call that does not throw clears it. A NULL handle
 * where an object is needed is such an exception (C# NullReferenceException).
 * Callbacks: an mlsrv_ function called inside a callback sets or clears mlsrv_LastError for itself. An exception MLsrv
 * throws while it runs the handlers of an event leaves that event (the remaining callbacks are not called) and the
 * mlsrv_ function that raised it (e.g. Poll, ProcessTimers) returns as above; MLsrv may then be in a half-done state,
 * so this is a programming error as in C#. A callback must not throw or longjmp out of MLsrv.
 *
 * Types: handles are opaque; mlsrv_Object is any handle (C# object). bool is int (0 = false). Strings are UTF-8 and
 * NUL-terminated. A byte array parameter is a pointer plus length.
 * Returned strings and arrays (one pattern for the whole file): int32_t f(..., T* buffer, int32_t size) copies at most
 * size elements to buffer and returns the number of elements of the whole result; for a string that is the number
 * of bytes including the terminating 0 (the copy is always terminated when size > 0). -1 means null. Call with
 * buffer NULL and size 0 to ask for the size. Nullable numbers: int f(..., T* value) returns 0 for null, otherwise 1
 * and the value. ref/out parameters are pointers.
 *
 * Handles stay valid until the _Destroy of the object they were reached from (e.g. mlsrv_TMLserverAdmin_Destroy for
 * the objects of the admin). The settings must live as long as the admin. Call mlsrv_TMLserverAdmin_Dispose (closes the
 * box) before mlsrv_TMLserverAdmin_Destroy. mlsrv_TTimer_Destroy takes the timer out of the running timers.
 */
#ifndef MLSRV_H
#define MLSRV_H

#include <stdint.h>

/* C++ port: export macro of the C interface (shared library mlsrv). */
#if defined(MLSRV_STATIC)
#define MLSRV_API
#elif defined(_WIN32)
#if defined(MLSRV_BUILD)
#define MLSRV_API __declspec(dllexport)
#else
#define MLSRV_API __declspec(dllimport)
#endif
#else
#define MLSRV_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Handles */
typedef struct mlsrv_Object mlsrv_Object;   /* any handle (C# object) */
typedef struct mlsrv_TMLServerBaseComponent mlsrv_TMLServerBaseComponent;
typedef struct mlsrv_TMLServerBaseComponentWithState mlsrv_TMLServerBaseComponentWithState;
typedef struct mlsrv_TMLServerBaseObject mlsrv_TMLServerBaseObject;
typedef struct mlsrv_TMLserverStateStack mlsrv_TMLserverStateStack;
typedef struct mlsrv_TTimer mlsrv_TTimer;
typedef struct mlsrv_TMLserverSettings mlsrv_TMLserverSettings;
typedef struct mlsrv_TMLserverAdmin mlsrv_TMLserverAdmin;
typedef struct mlsrv_THWpostOffice mlsrv_THWpostOffice;
typedef struct mlsrv_TUSBMLproxy mlsrv_TUSBMLproxy;
typedef struct mlsrv_TBLactiveFlash mlsrv_TBLactiveFlash;
typedef struct mlsrv_TMLServerWDM mlsrv_TMLServerWDM;
typedef struct mlsrv_TMLsystem mlsrv_TMLsystem;
typedef struct mlsrv_TMasterExist mlsrv_TMasterExist;
typedef struct mlsrv_TUserMasterExistQuery mlsrv_TUserMasterExistQuery;
typedef struct mlsrv_TMasterExistQuery mlsrv_TMasterExistQuery;
typedef struct mlsrv_TMasterExistServe mlsrv_TMasterExistServe;
typedef struct mlsrv_TMasterExistSL mlsrv_TMasterExistSL;
typedef struct mlsrv_TFunctionKey mlsrv_TFunctionKey;
typedef struct mlsrv_TAudioLinkLog mlsrv_TAudioLinkLog;
typedef struct mlsrv_TAudioLinkLogQuery mlsrv_TAudioLinkLogQuery;
typedef struct mlsrv_TAudioLinkLogServe mlsrv_TAudioLinkLogServe;
typedef struct mlsrv_TStandby mlsrv_TStandby;
typedef struct mlsrv_TAutoClock mlsrv_TAutoClock;
typedef struct mlsrv_TMLcentralSources mlsrv_TMLcentralSources;
typedef struct mlsrv_TMLgenericDevice mlsrv_TMLgenericDevice;
typedef struct mlsrv_TMLlistenInDevice mlsrv_TMLlistenInDevice;
typedef struct mlsrv_TMLradioDevice mlsrv_TMLradioDevice;
typedef struct mlsrv_TMLcdDevice mlsrv_TMLcdDevice;
typedef struct mlsrv_TMLatapeDevice mlsrv_TMLatapeDevice;
typedef struct mlsrv_TMLtvDevice mlsrv_TMLtvDevice;
typedef struct mlsrv_TMLvtapeDevice mlsrv_TMLvtapeDevice;
typedef struct mlsrv_TMLvtape2Device mlsrv_TMLvtape2Device;
typedef struct mlsrv_TMLvauxDevice mlsrv_TMLvauxDevice;
typedef struct mlsrv_TMLsatDevice mlsrv_TMLsatDevice;
typedef struct mlsrv_TMLnradioDevice mlsrv_TMLnradioDevice;
typedef struct mlsrv_TMLnmusicDevice mlsrv_TMLnmusicDevice;
typedef struct mlsrv_TMLdvdDevice mlsrv_TMLdvdDevice;
typedef struct mlsrv_TMLaauxDevice mlsrv_TMLaauxDevice;
typedef struct mlsrv_TMLdoorCameraDevice mlsrv_TMLdoorCameraDevice;
typedef struct mlsrv_TPCgenericDevice mlsrv_TPCgenericDevice;
typedef struct mlsrv_TPCsoundDevice mlsrv_TPCsoundDevice;
typedef struct mlsrv_TPCcdDevice mlsrv_TPCcdDevice;
typedef struct mlsrv_TPCtvDevice mlsrv_TPCtvDevice;
typedef struct mlsrv_TPCmusicDevice mlsrv_TPCmusicDevice;
typedef struct mlsrv_TPCnavigatorDevice mlsrv_TPCnavigatorDevice;
typedef struct mlsrv_TPCPhotoDevice mlsrv_TPCPhotoDevice;
typedef struct mlsrv_TPCWebDevice mlsrv_TPCWebDevice;
typedef struct mlsrv_TPCVideoDevice mlsrv_TPCVideoDevice;
typedef struct mlsrv_TPCradioDevice mlsrv_TPCradioDevice;
typedef struct mlsrv_TPCdvdDevice mlsrv_TPCdvdDevice;
typedef struct mlsrv_TPCsources mlsrv_TPCsources;
typedef struct mlsrv_TPCMLmaster mlsrv_TPCMLmaster;
typedef struct mlsrv_TPCSLhandler mlsrv_TPCSLhandler;
typedef struct mlsrv_TBOaudio mlsrv_TBOaudio;
typedef struct mlsrv_TPLmsgCtr mlsrv_TPLmsgCtr;

/* TStateRecord (C# record, MLsrvSSK): passed by value */
typedef struct mlsrv_TStateRecord
{
    mlsrv_Object* Component;
    uint8_t State;
    uint8_t Activator;
    uint8_t P1;
    uint8_t P2;
    uint8_t P3;
    uint8_t P4;
    uint8_t P5;
} mlsrv_TStateRecord;

/* Message of the exception the last mlsrv_ function of this thread caught (string pattern of this file); -1: that
   call did not throw. Does not change it. */
MLSRV_API int32_t mlsrv_LastError(char* buffer, int32_t size);

/* MlNode (MLsrvTyp) */
typedef uint8_t mlsrv_MlNode;
enum
{
    mlsrv_MlNode_All = 0x80,
    mlsrv_MlNode_Audio = 0x81,
    mlsrv_MlNode_AllSourceUsers = 0x83,
    mlsrv_MlNode_Vm = 0xC0,
    mlsrv_MlNode_Am = 0xC1,
    mlsrv_MlNode_ProductionTest = 0xFD,
    mlsrv_MlNode_IosTest = 0xFE,
    mlsrv_MlNode_MlTool = 0xFF
};

/* MlTelegramType (MLsrvTyp) */
typedef uint8_t mlsrv_MlTelegramType;
enum
{
    mlsrv_MlTelegramType_CommandA = 0x0A,
    mlsrv_MlTelegramType_CommandB = 0x0B,
    mlsrv_MlTelegramType_Status = 0x14,
    mlsrv_MlTelegramType_ReqMenu = 0x28,
    mlsrv_MlTelegramType_InfMenu = 0x2A,
    mlsrv_MlTelegramType_InfSta = 0x2C,
    mlsrv_MlTelegramType_ResDr = 0x2E,
    mlsrv_MlTelegramType_ResDs = 0x2F,
    mlsrv_MlTelegramType_Test = 0x40,
    mlsrv_MlTelegramType_Conf3 = 0x5E
};

/* MlSource (MLsrvTyp) */
typedef uint8_t mlsrv_MlSource;
enum
{
    mlsrv_MlSource_Ma = 0x00,
    mlsrv_MlSource_NonConfSub = 0x01,
    mlsrv_MlSource_VTuner = 0x0A,
    mlsrv_MlSource_VTuner1 = 0x0B,
    mlsrv_MlSource_VTape = 0x14,
    mlsrv_MlSource_VTape1 = 0x15,
    mlsrv_MlSource_VTape2 = 0x16,
    mlsrv_MlSource_VSat = 0x1E,
    mlsrv_MlSource_VSat1 = 0x1F,
    mlsrv_MlSource_VCd = 0x28,
    mlsrv_MlSource_VCd1 = 0x29,
    mlsrv_MlSource_VCd2 = 0x2A,
    mlsrv_MlSource_VAux = 0x32,
    mlsrv_MlSource_VAux1 = 0x33,
    mlsrv_MlSource_VCamera = 0x3C,
    mlsrv_MlSource_VCamcorder = 0x3D,
    mlsrv_MlSource_VDoorCamera = 0x3E,
    mlsrv_MlSource_VPc = 0x46,
    mlsrv_MlSource_VPc1 = 0x47,
    mlsrv_MlSource_ATuner = 0x6E,
    mlsrv_MlSource_ATuner1 = 0x6F,
    mlsrv_MlSource_ATape = 0x78,
    mlsrv_MlSource_ATape1 = 0x79,
    mlsrv_MlSource_NMusic = 0x7A,
    mlsrv_MlSource_ACd = 0x8C,
    mlsrv_MlSource_ACd1 = 0x8D,
    mlsrv_MlSource_AAux = 0x96,
    mlsrv_MlSource_AAux1 = 0x97,
    mlsrv_MlSource_APhono = 0xA0,
    mlsrv_MlSource_NRadio = 0xA1,
    mlsrv_MlSource_SubAll = 0xFF
};

/* MlPayload (MLsrvTyp) */
typedef uint16_t mlsrv_MlPayload;
enum
{
    mlsrv_MlPayload_MasterPresent = 0x0004,
    mlsrv_MlPayload_StatusText = 0x0006,
    mlsrv_MlPayload_AudioLinkLog = 0x0008,
    mlsrv_MlPayload_Beo4Key = 0x000D,
    mlsrv_MlPayload_StandbySoft = 0x0010,
    mlsrv_MlPayload_StandbyHard = 0x0011,
    mlsrv_MlPayload_IrSimulLow = 0x0020,
    mlsrv_MlPayload_ActiveSourceLog = 0x0030,
    mlsrv_MlPayload_PlayTimer = 0x003C,
    mlsrv_MlPayload_LinkConnectStatus = 0x0044,
    mlsrv_MlPayload_SourceRequest = 0x0045,
    mlsrv_MlPayload_PriSystemStatus = 0x0082,
    mlsrv_MlPayload_SourceStatus = 0x0087
};

/* LinkConnectState (MLsrvTyp) */
typedef uint8_t mlsrv_LinkConnectState;
enum
{
    mlsrv_LinkConnectState_Disconnect = 0x03,
    mlsrv_LinkConnectState_Connected = 0x05,
    mlsrv_LinkConnectState_Replaced = 0x07,
    mlsrv_LinkConnectState_Rejected = 0x09
};

/* SoundSwSource (MLsrvTyp) */
typedef uint8_t mlsrv_SoundSwSource;
enum
{
    mlsrv_SoundSwSource_Off = 0x00,
    mlsrv_SoundSwSource_PcInput = 0x01,
    mlsrv_SoundSwSource_Mix = 0x03,
    mlsrv_SoundSwSource_MasterLink = 0x04
};

/* Beo4Key (MLsrvTyp) */
typedef uint8_t mlsrv_Beo4Key;
enum
{
    mlsrv_Beo4Key_Standby = 0x0C,
    mlsrv_Beo4Key_Mute = 0x0D,
    mlsrv_Beo4Key_Rewind = 0x32,
    mlsrv_Beo4Key_Wind = 0x34,
    mlsrv_Beo4Key_Play = 0x35,
    mlsrv_Beo4Key_Stop = 0x36,
    mlsrv_Beo4Key_Language = 0x46,
    mlsrv_Beo4Key_Exit = 0x7F,
    mlsrv_Beo4Key_Tv = 0x80,
    mlsrv_Beo4Key_Radio = 0x81,
    mlsrv_Beo4Key_VAux = 0x82,
    mlsrv_Beo4Key_AAux = 0x83,
    mlsrv_Beo4Key_VTape = 0x85,
    mlsrv_Beo4Key_Dvd = 0x86,
    mlsrv_Beo4Key_Sat = 0x8A,
    mlsrv_Beo4Key_DoorCam = 0x8D,
    mlsrv_Beo4Key_ATape = 0x91,
    mlsrv_Beo4Key_Cd = 0x92,
    mlsrv_Beo4Key_NRadio = 0x93,
    mlsrv_Beo4Key_NMusic = 0x94,
    mlsrv_Beo4Key_Random = 0xC1,
    mlsrv_Beo4Key_Yellow = 0xD4,
    mlsrv_Beo4Key_Green = 0xD5,
    mlsrv_Beo4Key_Blue = 0xD8,
    mlsrv_Beo4Key_Red = 0xD9
};

/* UsbService (usbdvtp) */
typedef uint8_t mlsrv_UsbService;
enum
{
    mlsrv_UsbService_Inf = 0x00,
    mlsrv_UsbService_Rd = 0x20,
    mlsrv_UsbService_Rds = 0x40,
    mlsrv_UsbService_Str = 0x80,
    mlsrv_UsbService_Stp = 0xA0,
    mlsrv_UsbService_Wr = 0xE0
};

/* UsbObject (usbdvtp) */
typedef uint8_t mlsrv_UsbObject;
enum
{
    mlsrv_UsbObject_Ml = 0x00,
    mlsrv_UsbObject_MlStatus = 0x01,
    mlsrv_UsbObject_Ir = 0x02,
    mlsrv_UsbObject_Sound = 0x03,
    mlsrv_UsbObject_Key = 0x04,
    mlsrv_UsbObject_SoundSw = 0x05,
    mlsrv_UsbObject_HeadPhoneSwitch = 0x06,
    mlsrv_UsbObject_Device = 0x07,
    mlsrv_UsbObject_Regs = 0x08,
    mlsrv_UsbObject_Versions = 0x09,
    mlsrv_UsbObject_PowerLink = 0x0A,
    mlsrv_UsbObject_Volume = 0x0B,
    mlsrv_UsbObject_Bass = 0x0C,
    mlsrv_UsbObject_Treble = 0x0D,
    mlsrv_UsbObject_Balance = 0x0E,
    mlsrv_UsbObject_Loudness = 0x0F,
    mlsrv_UsbObject_Flash = 0x10,
    mlsrv_UsbObject_Debug = 0x11,
    mlsrv_UsbObject_HeadPhoneMute = 0x12,
    mlsrv_UsbObject_DeviceId = 0x13,
    mlsrv_UsbObject_FlashExtended = 0x14,
    mlsrv_UsbObject_PowerState = 0x15,
    mlsrv_UsbObject_Option = 0x16,
    mlsrv_UsbObject_FanControl = 0x19,
    mlsrv_UsbObject_PlLinkData = 0x1A,
    mlsrv_UsbObject_FanStatus = 0x1C,
    mlsrv_UsbObject_UserSound = 0x1D
};

/* ---- TMLServerBaseComponent (MLsrvBas) ---- */
typedef void (*mlsrv_TMLServerBaseComponent_OnDebug_cb)(void* context, mlsrv_Object* arg0, const char* arg1);
MLSRV_API void mlsrv_TMLServerBaseComponent_SetDebug(mlsrv_TMLServerBaseComponent* self, int value);
MLSRV_API void mlsrv_TMLServerBaseComponent_SetDebugDetail(mlsrv_TMLServerBaseComponent* self, int value);
MLSRV_API void mlsrv_TMLServerBaseComponent_DebugOut(mlsrv_TMLServerBaseComponent* self, const char* text);
MLSRV_API void mlsrv_TMLServerBaseComponent_AMexist(mlsrv_TMLServerBaseComponent* self, int exists);
MLSRV_API void mlsrv_TMLServerBaseComponent_VMexist(mlsrv_TMLServerBaseComponent* self, int exists);
MLSRV_API void mlsrv_TMLServerBaseComponent_LinkLogReady(mlsrv_TMLServerBaseComponent* self, uint8_t source, uint8_t a, uint8_t b);
MLSRV_API void mlsrv_TMLServerBaseComponent_LinkLogFail(mlsrv_TMLServerBaseComponent* self);
MLSRV_API void mlsrv_TMLServerBaseComponent_KeyGranted(mlsrv_TMLServerBaseComponent* self);
MLSRV_API void mlsrv_TMLServerBaseComponent_KeyDenied(mlsrv_TMLServerBaseComponent* self);
MLSRV_API void mlsrv_TMLServerBaseComponent_OnDebug(mlsrv_TMLServerBaseComponent* self, mlsrv_TMLServerBaseComponent_OnDebug_cb callback, void* context);
MLSRV_API int32_t mlsrv_TMLServerBaseComponent_get_Name(mlsrv_TMLServerBaseComponent* self, char* buffer, int32_t size);
MLSRV_API void mlsrv_TMLServerBaseComponent_set_Name(mlsrv_TMLServerBaseComponent* self, const char* value);
MLSRV_API int mlsrv_TMLServerBaseComponent_get_DebugEnabled(mlsrv_TMLServerBaseComponent* self);
MLSRV_API int mlsrv_TMLServerBaseComponent_get_DebugDetail(mlsrv_TMLServerBaseComponent* self);
MLSRV_API int mlsrv_TMLServerBaseComponent_get_DebugTimeStamp(mlsrv_TMLServerBaseComponent* self);
MLSRV_API void mlsrv_TMLServerBaseComponent_set_DebugTimeStamp(mlsrv_TMLServerBaseComponent* self, int value);

/* ---- TMLServerBaseComponentWithState : TMLServerBaseComponent (MLsrvBas) ---- */
#define mlsrv_TMLServerBaseComponentWithState_cStateIdle 0
#define mlsrv_TMLServerBaseComponentWithState_cStateSourceSelect 1
#define mlsrv_TMLServerBaseComponentWithState_cStateSourceUnselect 2
#define mlsrv_TMLServerBaseComponentWithState_cStateListenIn 3
#define mlsrv_TMLServerBaseComponentWithState_cStateSourceControl 4
#define mlsrv_TMLServerBaseComponentWithState_cStateRealHardStandby 5
#define mlsrv_TMLServerBaseComponentWithState_cStateHardStandby 6
#define mlsrv_TMLServerBaseComponentWithState_cStateSoftStandby 7
#define mlsrv_TMLServerBaseComponentWithState_cStateAllStandby 8
#define mlsrv_TMLServerBaseComponentWithState_cStateShutDown 9
#define mlsrv_TMLServerBaseComponentWithState_cSubStateIdle 0
#define mlsrv_TMLServerBaseComponentWithState_cSubStateKeyTransfer 1
#define mlsrv_TMLServerBaseComponentWithState_cSubStateMasterExist 2
#define mlsrv_TMLServerBaseComponentWithState_cSubStateLinkLogQuery 3
#define mlsrv_TMLServerBaseComponentWithState_cSubStateActiveSourceLogQuery 4
#define mlsrv_TMLServerBaseComponentWithState_cSubStateWaitLCSresult 5
#define mlsrv_TMLServerBaseComponentWithState_cSubStateWaitUpdSrcUsers 6
#define mlsrv_TMLServerBaseComponentWithState_cSubStateDisconnectListeners 7
#define mlsrv_TMLServerBaseComponentWithState_cActionBegin 0
#define mlsrv_TMLServerBaseComponentWithState_cActionKeyGranted 1
#define mlsrv_TMLServerBaseComponentWithState_cActionKeyDenied 2
#define mlsrv_TMLServerBaseComponentWithState_cActionMasterExist 3
#define mlsrv_TMLServerBaseComponentWithState_cActionMasterNoExist 4
#define mlsrv_TMLServerBaseComponentWithState_cActionLinkLogReady 5
#define mlsrv_TMLServerBaseComponentWithState_cActionLinkLogFail 6
#define mlsrv_TMLServerBaseComponentWithState_cActionActiveSourceLogReady 7
#define mlsrv_TMLServerBaseComponentWithState_cActionActiveSourceLogFail 8
#define mlsrv_TMLServerBaseComponentWithState_cActionLCSSuccess 9
#define mlsrv_TMLServerBaseComponentWithState_cActionLCSLocked 10
#define mlsrv_TMLServerBaseComponentWithState_cActionLCSFail 11
#define mlsrv_TMLServerBaseComponentWithState_cActionUSUSuccess 12
#define mlsrv_TMLServerBaseComponentWithState_cActionUSUFail 13
#define mlsrv_TMLServerBaseComponentWithState_cActionDisconnectNext 14
#define mlsrv_TMLServerBaseComponentWithState_cActionDisconnectFail 15
#define mlsrv_TMLServerBaseComponentWithState_cActionRecordLock 16
#define mlsrv_TMLServerBaseComponentWithState_StateNames { "Idle", "SourceSelect", "SourceUnselect", "ListenIn", "SourceControl", "RealHardStandby", "HardStandby", "SoftStandby", "AllStandby", "ShutDown" }
typedef void (*mlsrv_TMLServerBaseComponentWithState_OnStateChange_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API void mlsrv_TMLServerBaseComponentWithState_SetState(mlsrv_TMLServerBaseComponentWithState* self, uint8_t state, uint8_t subState);
MLSRV_API void mlsrv_TMLServerBaseComponentWithState_Trigger(mlsrv_TMLServerBaseComponentWithState* self, uint8_t action, uint8_t a, uint8_t b, uint8_t c);
MLSRV_API void mlsrv_TMLServerBaseComponentWithState_ResetState(mlsrv_TMLServerBaseComponentWithState* self);
MLSRV_API int mlsrv_TMLServerBaseComponentWithState_IsBusy(mlsrv_TMLServerBaseComponentWithState* self);
MLSRV_API void mlsrv_TMLServerBaseComponentWithState_ActivateParentState(mlsrv_TMLServerBaseComponentWithState* self, const mlsrv_TStateRecord* record);
MLSRV_API void mlsrv_TMLServerBaseComponentWithState_OnStateChange(mlsrv_TMLServerBaseComponentWithState* self, mlsrv_TMLServerBaseComponentWithState_OnStateChange_cb callback, void* context);
MLSRV_API uint8_t mlsrv_TMLServerBaseComponentWithState_get_State(mlsrv_TMLServerBaseComponentWithState* self);
MLSRV_API uint8_t mlsrv_TMLServerBaseComponentWithState_get_SubState(mlsrv_TMLServerBaseComponentWithState* self);

/* ---- TMLServerBaseObject (MLsrvBas) ---- */
typedef void (*mlsrv_TMLServerBaseObject_OnDebug_cb)(void* context, mlsrv_Object* arg0, const char* arg1);
MLSRV_API void mlsrv_TMLServerBaseObject_SetDebug(mlsrv_TMLServerBaseObject* self, int value);
MLSRV_API void mlsrv_TMLServerBaseObject_SetDebugAll(mlsrv_TMLServerBaseObject* self, int value);
MLSRV_API void mlsrv_TMLServerBaseObject_DWriteLn(mlsrv_TMLServerBaseObject* self, const char* text);
MLSRV_API void mlsrv_TMLServerBaseObject_Destroy(mlsrv_TMLServerBaseObject* self);
MLSRV_API void mlsrv_TMLServerBaseObject_OnDebug(mlsrv_TMLServerBaseObject* self, mlsrv_TMLServerBaseObject_OnDebug_cb callback, void* context);
MLSRV_API int32_t mlsrv_TMLServerBaseObject_get_Name(mlsrv_TMLServerBaseObject* self, char* buffer, int32_t size);
MLSRV_API int mlsrv_TMLServerBaseObject_get_Debug(mlsrv_TMLServerBaseObject* self);
MLSRV_API int mlsrv_TMLServerBaseObject_get_DebugAll(mlsrv_TMLServerBaseObject* self);
MLSRV_API int mlsrv_TMLServerBaseObject_get_DebugTimeStamp(mlsrv_TMLServerBaseObject* self);
MLSRV_API void mlsrv_TMLServerBaseObject_set_DebugTimeStamp(mlsrv_TMLServerBaseObject* self, int value);

/* ---- TMLserverStateStack (MLsrvSSK) ---- */
typedef void (*mlsrv_TMLserverStateStack_OnTimeout_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API mlsrv_TMLserverStateStack* mlsrv_TMLserverStateStack_Create(mlsrv_THWpostOffice* postOffice);
MLSRV_API void mlsrv_TMLserverStateStack_Destroy(mlsrv_TMLserverStateStack* self);
MLSRV_API void mlsrv_TMLserverStateStack_Register(mlsrv_TMLserverStateStack* self, mlsrv_TMLServerBaseComponentWithState* component);
MLSRV_API void mlsrv_TMLserverStateStack_Push(mlsrv_TMLserverStateStack* self, const mlsrv_TStateRecord* record);
MLSRV_API void mlsrv_TMLserverStateStack_PushFront(mlsrv_TMLserverStateStack* self, const mlsrv_TStateRecord* record);
MLSRV_API void mlsrv_TMLserverStateStack_Next(mlsrv_TMLserverStateStack* self);
MLSRV_API void mlsrv_TMLserverStateStack_Clear(mlsrv_TMLserverStateStack* self);
MLSRV_API int32_t mlsrv_TMLserverStateStack_GetText(mlsrv_TMLserverStateStack* self, const char* text, char* buffer, int32_t size);
MLSRV_API int mlsrv_TMLserverStateStack_CanActivate(mlsrv_TMLserverStateStack* self, const mlsrv_TStateRecord* record);
MLSRV_API int mlsrv_TMLserverStateStack_IsBusy(mlsrv_TMLserverStateStack* self);
MLSRV_API mlsrv_TMLServerBaseComponentWithState* mlsrv_TMLserverStateStack_GetBusyComponent(mlsrv_TMLserverStateStack* self);
MLSRV_API void mlsrv_TMLserverStateStack_OnTimeout(mlsrv_TMLserverStateStack* self, mlsrv_TMLserverStateStack_OnTimeout_cb callback, void* context);
MLSRV_API int mlsrv_TMLserverStateStack_get_Enabled(mlsrv_TMLserverStateStack* self);
MLSRV_API void mlsrv_TMLserverStateStack_set_Enabled(mlsrv_TMLserverStateStack* self, int value);
MLSRV_API int32_t mlsrv_TMLserverStateStack_get_Timeout(mlsrv_TMLserverStateStack* self);
MLSRV_API void mlsrv_TMLserverStateStack_set_Timeout(mlsrv_TMLserverStateStack* self, int32_t value);

/* ---- TTimer (ExtCtrls) ---- */
typedef void (*mlsrv_TTimer_OnTimer_cb)(void* context);
MLSRV_API void mlsrv_TTimer_ProcessTimers(int64_t now);
MLSRV_API mlsrv_TTimer* mlsrv_TTimer_Create(void);
MLSRV_API void mlsrv_TTimer_Destroy(mlsrv_TTimer* self);
MLSRV_API int32_t mlsrv_TTimer_get_Interval(mlsrv_TTimer* self);
MLSRV_API void mlsrv_TTimer_set_Interval(mlsrv_TTimer* self, int32_t value);
MLSRV_API int mlsrv_TTimer_get_Enabled(mlsrv_TTimer* self);
MLSRV_API void mlsrv_TTimer_set_Enabled(mlsrv_TTimer* self, int value);
MLSRV_API int32_t mlsrv_TTimer_get_Tag(mlsrv_TTimer* self);
MLSRV_API void mlsrv_TTimer_set_Tag(mlsrv_TTimer* self, int32_t value);
MLSRV_API void mlsrv_TTimer_OnTimer(mlsrv_TTimer* self, mlsrv_TTimer_OnTimer_cb callback, void* context);
MLSRV_API int mlsrv_TTimer_get_NextDue(int64_t* value);

/* ---- TMLserverSettings (MLsrvAdm) ---- */
#define mlsrv_TMLserverSettings_BeoLinkPC "SOFTWARE\\Bang & Olufsen\\BeoLink PC"
#define mlsrv_TMLserverSettings_BeoLinkMedia "Software\\Bang & Olufsen\\BeoLinkMedia"
typedef void (*mlsrv_TMLserverSettings_OnWriteInteger_cb)(void* context, const char* arg0, const char* arg1, int32_t arg2);
typedef void (*mlsrv_TMLserverSettings_OnWriteBinary_cb)(void* context, const char* arg0, const char* arg1, const uint8_t* arg2, int32_t arg2Length);
MLSRV_API void mlsrv_TMLserverSettings_Load(mlsrv_TMLserverSettings* self, const char* key, const char* name, int32_t value);
MLSRV_API int mlsrv_TMLserverSettings_ValueExists(mlsrv_TMLserverSettings* self, const char* key, const char* name);
MLSRV_API int32_t mlsrv_TMLserverSettings_ReadInteger(mlsrv_TMLserverSettings* self, const char* key, const char* name);
MLSRV_API void mlsrv_TMLserverSettings_WriteInteger(mlsrv_TMLserverSettings* self, const char* key, const char* name, int32_t value);
MLSRV_API void mlsrv_TMLserverSettings_Load_2(mlsrv_TMLserverSettings* self, const char* key, const char* name, const uint8_t* value, int32_t valueLength);
MLSRV_API int32_t mlsrv_TMLserverSettings_ReadBinary(mlsrv_TMLserverSettings* self, const char* key, const char* name, uint8_t* buffer, int32_t size);
MLSRV_API void mlsrv_TMLserverSettings_WriteBinary(mlsrv_TMLserverSettings* self, const char* key, const char* name, const uint8_t* value, int32_t valueLength);
MLSRV_API int32_t mlsrv_TMLserverSettings_RegReadInt(mlsrv_TMLserverSettings* self, const char* key, const char* name, int32_t defaultValue);
MLSRV_API int32_t mlsrv_TMLserverSettings_ReadTimeout(mlsrv_TMLserverSettings* self, const char* name, int32_t current, int writeDefault);
MLSRV_API mlsrv_TMLserverSettings* mlsrv_TMLserverSettings_Create(void);
MLSRV_API void mlsrv_TMLserverSettings_Destroy(mlsrv_TMLserverSettings* self);
MLSRV_API void mlsrv_TMLserverSettings_OnWriteInteger(mlsrv_TMLserverSettings* self, mlsrv_TMLserverSettings_OnWriteInteger_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverSettings_OnWriteBinary(mlsrv_TMLserverSettings* self, mlsrv_TMLserverSettings_OnWriteBinary_cb callback, void* context);

/* ---- TMLserverAdmin : TMLServerBaseComponentWithState (MLsrvAdm) ---- */
#define mlsrv_TMLserverAdmin_cAdminStarting 0
#define mlsrv_TMLserverAdmin_cAdminRunning 1
#define mlsrv_TMLserverAdmin_cAdminStopping 2
#define mlsrv_TMLserverAdmin_cAdminStopped 3
typedef void (*mlsrv_TMLserverAdmin_OnStarted_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnStopped_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnBeforeIR_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnBeforeML_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnCrashDump_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnHeadphoneSwitch_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnSubStateChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLserverAdmin_OnStandby_cb)(void* context, mlsrv_Object* arg0);
typedef int (*mlsrv_TMLserverAdmin_set_IRHook_cb)(void* context, mlsrv_Object* arg0, const char* arg1);
typedef int (*mlsrv_TMLserverAdmin_set_MLHook_cb)(void* context, mlsrv_Object* arg0, const char* arg1);
MLSRV_API mlsrv_TMLserverAdmin* mlsrv_TMLserverAdmin_Create(int debug, int debugAll, int useUsb, int useGrayBox, uint16_t delayInitialise, uint8_t konst1, uint8_t lastLegalAdr, int localTVavailable, int forceType2connections, uint8_t systemConfiguration, uint8_t internetSwitch, uint8_t optionsProgramming, int disablePCNavigator, int fKeyBox, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TMLserverAdmin_Destroy(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_Dispose(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_Start(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_Stop(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_TMLServerBaseComponentWithState* mlsrv_TMLserverAdmin_GetBusyObject(mlsrv_TMLserverAdmin* self);
MLSRV_API uint8_t mlsrv_TMLserverAdmin_GetBusyState(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_LoadTimeouts(mlsrv_TMLserverAdmin* self, int writeDefaults);
MLSRV_API void mlsrv_TMLserverAdmin_LoadCompatibility(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_SetCompatabilityEnabled(mlsrv_TMLserverAdmin* self, int32_t value);
MLSRV_API int mlsrv_TMLserverAdmin_WndProc(mlsrv_TMLserverAdmin* self, uint32_t message, intptr_t wParam, intptr_t* value);
MLSRV_API void mlsrv_TMLserverAdmin_PokeReceiveTGML(mlsrv_TMLserverAdmin* self, const char* text);
MLSRV_API void mlsrv_TMLserverAdmin_AnswerProgramStatus(mlsrv_TMLserverAdmin* self, uint8_t destination);
MLSRV_API void mlsrv_TMLserverAdmin_PokeReceiveTGIR(mlsrv_TMLserverAdmin* self, const char* text);
MLSRV_API void mlsrv_TMLserverAdmin_ReceiveTGIR(mlsrv_TMLserverAdmin* self, mlsrv_Object* sender, const uint8_t* ir, int32_t irLength);
MLSRV_API void mlsrv_TMLserverAdmin_UpdateAudio(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_MuteByMaster(mlsrv_TMLserverAdmin* self, int mute);
MLSRV_API void mlsrv_TMLserverAdmin_HandleServiceSolution(mlsrv_TMLserverAdmin* self, const uint8_t* ir, int32_t irLength);
MLSRV_API int32_t mlsrv_TMLserverAdmin_HexTextToBytes(const char* text, int32_t max, uint8_t* buffer, int32_t size);
MLSRV_API void mlsrv_TMLserverAdmin_OnStarted(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnStarted_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnStopped(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnStopped_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnBeforeIR(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnBeforeIR_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnBeforeML(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnBeforeML_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnCrashDump(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnCrashDump_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnHeadphoneSwitch(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnHeadphoneSwitch_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnSubStateChange(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnSubStateChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_OnStandby(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnStandby_cb callback, void* context);
MLSRV_API mlsrv_TMLserverStateStack* mlsrv_TMLserverAdmin_get_StateStack(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_THWpostOffice* mlsrv_TMLserverAdmin_get_PostOffice(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_TMLsystem* mlsrv_TMLserverAdmin_get_MLsystem(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_TMLcentralSources* mlsrv_TMLserverAdmin_get_CentralSources(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_TPCsources* mlsrv_TMLserverAdmin_get_PCsources(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_TBOaudio* mlsrv_TMLserverAdmin_get_BOaudio(mlsrv_TMLserverAdmin* self);
MLSRV_API mlsrv_TPLmsgCtr* mlsrv_TMLserverAdmin_get_PLmsgCtr(mlsrv_TMLserverAdmin* self);
MLSRV_API uint8_t mlsrv_TMLserverAdmin_get_RunState(mlsrv_TMLserverAdmin* self);
MLSRV_API int mlsrv_TMLserverAdmin_get_MutedByMaster(mlsrv_TMLserverAdmin* self);
MLSRV_API int mlsrv_TMLserverAdmin_get_ReplacedByMaster(mlsrv_TMLserverAdmin* self);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_FlsSourceActivationSequence(mlsrv_TMLserverAdmin* self, mlsrv_Object** buffer, int32_t size);
MLSRV_API int mlsrv_TMLserverAdmin_get_PlayTimer(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_set_PlayTimer(mlsrv_TMLserverAdmin* self, int value);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_CompatabilityEnabled(mlsrv_TMLserverAdmin* self);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_CompatabilityAssociation(mlsrv_TMLserverAdmin* self);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled(mlsrv_TMLserverAdmin* self);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_CompatibilityActiveSource(mlsrv_TMLserverAdmin* self);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_VideoMasterOption(mlsrv_TMLserverAdmin* self);
MLSRV_API int mlsrv_TMLserverAdmin_get_AvMode(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_set_IRHook(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_set_IRHook_cb callback, void* context);
MLSRV_API void mlsrv_TMLserverAdmin_set_MLHook(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_set_MLHook_cb callback, void* context);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_DelayUnitialise(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_set_DelayUnitialise(mlsrv_TMLserverAdmin* self, int32_t value);
MLSRV_API int32_t mlsrv_TMLserverAdmin_get_TimeoutState(mlsrv_TMLserverAdmin* self);
MLSRV_API void mlsrv_TMLserverAdmin_set_TimeoutState(mlsrv_TMLserverAdmin* self, int32_t value);

/* ---- THWpostOffice : TMLServerBaseObject (HWpstOfc) ---- */
typedef void (*mlsrv_THWpostOffice_OnInitChanged_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_THWpostOffice_OnMLstateChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_THWpostOffice_OnNodeAdrChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_THWpostOffice_OnIRoptionsProgramming_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_THWpostOffice_OnConnectedChanged_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_THWpostOffice_OnChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_THWpostOffice_OnReceiveTGML_cb)(void* context, mlsrv_Object* arg0, const uint8_t* arg1, int32_t arg1Length);
typedef void (*mlsrv_THWpostOffice_OnReceiveTGIR_cb)(void* context, mlsrv_Object* arg0, const uint8_t* arg1, int32_t arg1Length);
typedef void (*mlsrv_THWpostOffice_OnSound_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1, const uint8_t* arg2, int32_t arg2Length);
typedef void (*mlsrv_THWpostOffice_OnKey_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_THWpostOffice_OnPowerLink_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_THWpostOffice_OnRegsDebug_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1, const uint8_t* arg2, int32_t arg2Length);
typedef void (*mlsrv_THWpostOffice_OnDeviceID_cb)(void* context, mlsrv_Object* arg0, uint32_t arg1);
typedef void (*mlsrv_THWpostOffice_OnFanStatus_cb)(void* context, mlsrv_Object* arg0, const uint8_t* arg1, int32_t arg1Length);
typedef void (*mlsrv_THWpostOffice_OnWarning_cb)(void* context, mlsrv_Object* arg0, int32_t arg1, const char* arg2);
MLSRV_API mlsrv_THWpostOffice* mlsrv_THWpostOffice_Create(int debug, int debugAll, int useUsb, int useGrayBox, uint16_t delayInitialise, uint8_t konst1, uint8_t lastLegalAdr, uint8_t systemConfiguration);
MLSRV_API uint8_t mlsrv_THWpostOffice_GetNodeAddress(mlsrv_THWpostOffice* self);
MLSRV_API void mlsrv_THWpostOffice_TransmitRaw(mlsrv_THWpostOffice* self, uint8_t serviceObject, const uint8_t* data, int32_t dataLength);
MLSRV_API void mlsrv_THWpostOffice_Transmit(mlsrv_THWpostOffice* self, uint8_t service, uint8_t obj, const uint8_t* data, int32_t dataLength);
MLSRV_API void mlsrv_THWpostOffice_TransmitBLActiveTGasText(mlsrv_THWpostOffice* self, uint8_t serviceObject, const char* text);
MLSRV_API void mlsrv_THWpostOffice_TransmitMLasText(mlsrv_THWpostOffice* self, const char* text);
MLSRV_API void mlsrv_THWpostOffice_LogOffFromHardware(mlsrv_THWpostOffice* self);
MLSRV_API void mlsrv_THWpostOffice_Warning(mlsrv_THWpostOffice* self, mlsrv_Object* sender, int32_t code, const char* text);
MLSRV_API void mlsrv_THWpostOffice_SetInitialised(mlsrv_THWpostOffice* self, int value);
MLSRV_API void mlsrv_THWpostOffice_Destroy(mlsrv_THWpostOffice* self);
MLSRV_API void mlsrv_THWpostOffice_SimulateErrors(mlsrv_THWpostOffice* self, int32_t flashFileErrors, int32_t flashErrors);
MLSRV_API void mlsrv_THWpostOffice_OnInitChanged(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnInitChanged_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnMLstateChange(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnMLstateChange_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnNodeAdrChange(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnNodeAdrChange_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnIRoptionsProgramming(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnIRoptionsProgramming_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnConnectedChanged(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnConnectedChanged_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnChange(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnChange_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnReceiveTGML(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnReceiveTGML_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnReceiveTGIR(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnReceiveTGIR_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnSound(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnSound_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnKey(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnKey_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnPowerLink(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnPowerLink_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnRegsDebug(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnRegsDebug_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnDeviceID(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnDeviceID_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnFanStatus(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnFanStatus_cb callback, void* context);
MLSRV_API void mlsrv_THWpostOffice_OnWarning(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnWarning_cb callback, void* context);
MLSRV_API mlsrv_TUSBMLproxy* mlsrv_THWpostOffice_get_USBproxy(mlsrv_THWpostOffice* self);
MLSRV_API int mlsrv_THWpostOffice_get_UseUSB(mlsrv_THWpostOffice* self);
MLSRV_API int mlsrv_THWpostOffice_get_UseGrayBox(mlsrv_THWpostOffice* self);
MLSRV_API uint8_t mlsrv_THWpostOffice_get_LastLegalAdr(mlsrv_THWpostOffice* self);
MLSRV_API uint8_t mlsrv_THWpostOffice_get_OptionsProgramming(mlsrv_THWpostOffice* self);
MLSRV_API void mlsrv_THWpostOffice_set_OptionsProgramming(mlsrv_THWpostOffice* self, uint8_t value);
MLSRV_API uint8_t mlsrv_THWpostOffice_get_SystemConfiguration(mlsrv_THWpostOffice* self);
MLSRV_API int mlsrv_THWpostOffice_get_SendDebugOnConnect(mlsrv_THWpostOffice* self);
MLSRV_API void mlsrv_THWpostOffice_set_SendDebugOnConnect(mlsrv_THWpostOffice* self, int value);
MLSRV_API int mlsrv_THWpostOffice_get_Initialised(mlsrv_THWpostOffice* self);
MLSRV_API int mlsrv_THWpostOffice_get_Connected(mlsrv_THWpostOffice* self);

/* ---- TUSBMLproxy : TMLServerBaseObject (HWpstOfc) ---- */
typedef void (*mlsrv_TUSBMLproxy_OnInitChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TUSBMLproxy_OnMLstateChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TUSBMLproxy_OnNodeAdrChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TUSBMLproxy_OnConnectedChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TUSBMLproxy_OnReceive_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1, const uint8_t* arg2, int32_t arg2Length);
typedef void (*mlsrv_TUSBMLproxy_OnFlashStopAck_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API void mlsrv_TUSBMLproxy_TransmitRaw(mlsrv_TUSBMLproxy* self, uint8_t serviceObject, const uint8_t* data, int32_t dataLength);
MLSRV_API void mlsrv_TUSBMLproxy_Transmit(mlsrv_TUSBMLproxy* self, uint8_t service, uint8_t obj, const uint8_t* data, int32_t dataLength);
MLSRV_API void mlsrv_TUSBMLproxy_SimulateReceive(mlsrv_TUSBMLproxy* self, const uint8_t* frame, int32_t frameLength);
MLSRV_API void mlsrv_TUSBMLproxy_RequestDeviceID(mlsrv_TUSBMLproxy* self);
MLSRV_API void mlsrv_TUSBMLproxy_SetConnected(mlsrv_TUSBMLproxy* self, int value);
MLSRV_API void mlsrv_TUSBMLproxy_SetInitialised(mlsrv_TUSBMLproxy* self, int value);
MLSRV_API int mlsrv_TUSBMLproxy_WndProc(mlsrv_TUSBMLproxy* self, uint32_t message, intptr_t wParam, intptr_t* value);
MLSRV_API void mlsrv_TUSBMLproxy_Poll(mlsrv_TUSBMLproxy* self, int32_t timeoutMs);
MLSRV_API int32_t mlsrv_TUSBMLproxy_OptionData(int32_t systemConfiguration, uint8_t* buffer, int32_t size);
MLSRV_API int32_t mlsrv_TUSBMLproxy_FormatTelegram(const uint8_t* t, int32_t tLength, char* buffer, int32_t size);
MLSRV_API void mlsrv_TUSBMLproxy_OnInitChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnInitChange_cb callback, void* context);
MLSRV_API void mlsrv_TUSBMLproxy_OnMLstateChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnMLstateChange_cb callback, void* context);
MLSRV_API void mlsrv_TUSBMLproxy_OnNodeAdrChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnNodeAdrChange_cb callback, void* context);
MLSRV_API void mlsrv_TUSBMLproxy_OnConnectedChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnConnectedChange_cb callback, void* context);
MLSRV_API void mlsrv_TUSBMLproxy_OnReceive(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnReceive_cb callback, void* context);
MLSRV_API void mlsrv_TUSBMLproxy_OnFlashStopAck(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnFlashStopAck_cb callback, void* context);
MLSRV_API mlsrv_TMLServerWDM* mlsrv_TUSBMLproxy_get_WDM(mlsrv_TUSBMLproxy* self);
MLSRV_API mlsrv_TBLactiveFlash* mlsrv_TUSBMLproxy_get_Flash(mlsrv_TUSBMLproxy* self);
MLSRV_API uint16_t mlsrv_TUSBMLproxy_get_FirmSWver(mlsrv_TUSBMLproxy* self);
MLSRV_API uint8_t mlsrv_TUSBMLproxy_get_VersionByte5(mlsrv_TUSBMLproxy* self);
MLSRV_API uint8_t mlsrv_TUSBMLproxy_get_BLHWVersion(mlsrv_TUSBMLproxy* self);
MLSRV_API uint8_t mlsrv_TUSBMLproxy_get_MLstate(mlsrv_TUSBMLproxy* self);
MLSRV_API int mlsrv_TUSBMLproxy_get_TxBufFree(mlsrv_TUSBMLproxy* self);
MLSRV_API uint8_t mlsrv_TUSBMLproxy_get_NodeAddress(mlsrv_TUSBMLproxy* self);
MLSRV_API int mlsrv_TUSBMLproxy_get_Initialising(mlsrv_TUSBMLproxy* self);
MLSRV_API int mlsrv_TUSBMLproxy_get_Initialised(mlsrv_TUSBMLproxy* self);
MLSRV_API uint16_t mlsrv_TUSBMLproxy_get_TGinterByteTimeout(mlsrv_TUSBMLproxy* self);
MLSRV_API void mlsrv_TUSBMLproxy_set_TGinterByteTimeout(mlsrv_TUSBMLproxy* self, uint16_t value);
MLSRV_API uint16_t mlsrv_TUSBMLproxy_get_FlashResultTimeout(mlsrv_TUSBMLproxy* self);
MLSRV_API void mlsrv_TUSBMLproxy_set_FlashResultTimeout(mlsrv_TUSBMLproxy* self, uint16_t value);
MLSRV_API uint8_t mlsrv_TUSBMLproxy_get_SystemConfiguration(mlsrv_TUSBMLproxy* self);
MLSRV_API int32_t mlsrv_TUSBMLproxy_get_InitialiseTimeout(mlsrv_TUSBMLproxy* self);
MLSRV_API void mlsrv_TUSBMLproxy_set_InitialiseTimeout(mlsrv_TUSBMLproxy* self, int32_t value);
MLSRV_API int32_t mlsrv_TUSBMLproxy_get_TxBufFreeTimeout(mlsrv_TUSBMLproxy* self);
MLSRV_API void mlsrv_TUSBMLproxy_set_TxBufFreeTimeout(mlsrv_TUSBMLproxy* self, int32_t value);
MLSRV_API int32_t mlsrv_TUSBMLproxy_get_InfUnsuspendDelay(mlsrv_TUSBMLproxy* self);
MLSRV_API void mlsrv_TUSBMLproxy_set_InfUnsuspendDelay(mlsrv_TUSBMLproxy* self, int32_t value);
MLSRV_API int mlsrv_TUSBMLproxy_get_Connected(mlsrv_TUSBMLproxy* self);

/* ---- TBLactiveFlash : TMLServerBaseObject (HWpstOfc) ---- */
typedef void (*mlsrv_TBLactiveFlash_OnMessage_cb)(void* context, mlsrv_Object* arg0, const char* arg1);
typedef void (*mlsrv_TBLactiveFlash_OnError_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
typedef int (*mlsrv_TBLactiveFlash_set_OnFlashEnd_cb)(void* context, mlsrv_Object* arg0, int32_t arg1);
MLSRV_API void mlsrv_TBLactiveFlash_FlashHex(mlsrv_TBLactiveFlash* self, const char* fileName, uint16_t baseAddress, int extended);
MLSRV_API void mlsrv_TBLactiveFlash_FlashCancel(mlsrv_TBLactiveFlash* self);
MLSRV_API void mlsrv_TBLactiveFlash_OnMessage(mlsrv_TBLactiveFlash* self, mlsrv_TBLactiveFlash_OnMessage_cb callback, void* context);
MLSRV_API void mlsrv_TBLactiveFlash_OnError(mlsrv_TBLactiveFlash* self, mlsrv_TBLactiveFlash_OnError_cb callback, void* context);
MLSRV_API void mlsrv_TBLactiveFlash_set_OnFlashEnd(mlsrv_TBLactiveFlash* self, mlsrv_TBLactiveFlash_set_OnFlashEnd_cb callback, void* context);

/* ---- TMLServerWDM : TMLServerBaseObject (HWpstOfc) ---- */
#define mlsrv_TMLServerWDM_VendorId 0x0CD4
#define mlsrv_TMLServerWDM_ProductId 0x0101
typedef void (*mlsrv_TMLServerWDM_OnReceive_cb)(void* context, mlsrv_Object* arg0, const uint8_t* arg1, int32_t arg1Length);
typedef void (*mlsrv_TMLServerWDM_OnDeviceChange_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API mlsrv_TMLServerWDM* mlsrv_TMLServerWDM_Create(void);
MLSRV_API void mlsrv_TMLServerWDM_Destroy(mlsrv_TMLServerWDM* self);
MLSRV_API void mlsrv_TMLServerWDM_SetConnected(mlsrv_TMLServerWDM* self, int value);
MLSRV_API int32_t mlsrv_TMLServerWDM_Write(mlsrv_TMLServerWDM* self, const uint8_t* data, int32_t dataLength);
MLSRV_API void mlsrv_TMLServerWDM_OnReceive(mlsrv_TMLServerWDM* self, mlsrv_TMLServerWDM_OnReceive_cb callback, void* context);
MLSRV_API void mlsrv_TMLServerWDM_OnDeviceChange(mlsrv_TMLServerWDM* self, mlsrv_TMLServerWDM_OnDeviceChange_cb callback, void* context);
MLSRV_API int mlsrv_TMLServerWDM_get_Connected(mlsrv_TMLServerWDM* self);

/* ---- TMLsystem (MLsystem) ---- */
typedef void (*mlsrv_TMLsystem_OnCrashDump_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API mlsrv_TMLsystem* mlsrv_TMLsystem_Create(int standbyDebug, mlsrv_THWpostOffice* postOffice, mlsrv_TMLserverStateStack* stateStack, int32_t systemConfiguration, int disablePCNavigator, int fKeyBox, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TMLsystem_Destroy(mlsrv_TMLsystem* self);
MLSRV_API void mlsrv_TMLsystem_TGprocess(mlsrv_TMLsystem* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TMLsystem_IRprocess(mlsrv_TMLsystem* self, const uint8_t* ir, int32_t irLength);
MLSRV_API int mlsrv_TMLsystem_AcceptAddr(mlsrv_TMLsystem* self, uint8_t adr, int allowAll, int allowAllSourceUsers);
MLSRV_API void mlsrv_TMLsystem_SendIRsimul(mlsrv_TMLsystem* self, uint8_t destination, uint8_t source, uint8_t code, uint8_t x, int flag);
MLSRV_API void mlsrv_TMLsystem_Warning(mlsrv_TMLsystem* self, mlsrv_Object* sender, int32_t code, const char* text);
MLSRV_API void mlsrv_TMLsystem_CrashDump(mlsrv_TMLsystem* self);
MLSRV_API int mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming(mlsrv_TMLsystem* self);
MLSRV_API void mlsrv_TMLsystem_OnCrashDump(mlsrv_TMLsystem* self, mlsrv_TMLsystem_OnCrashDump_cb callback, void* context);
MLSRV_API uint8_t mlsrv_TMLsystem_get_SystemConfiguration(mlsrv_TMLsystem* self);
MLSRV_API int mlsrv_TMLsystem_get_LocalTVavailable(mlsrv_TMLsystem* self);
MLSRV_API void mlsrv_TMLsystem_set_LocalTVavailable(mlsrv_TMLsystem* self, int value);
MLSRV_API int mlsrv_TMLsystem_get_ForceType2connections(mlsrv_TMLsystem* self);
MLSRV_API void mlsrv_TMLsystem_set_ForceType2connections(mlsrv_TMLsystem* self, int value);
MLSRV_API int mlsrv_TMLsystem_get_DisablePCNavigator(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_THWpostOffice* mlsrv_TMLsystem_get_PostOffice(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_TMLserverStateStack* mlsrv_TMLsystem_get_StateStack(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_TMasterExist* mlsrv_TMLsystem_get_MasterExist(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_TAudioLinkLog* mlsrv_TMLsystem_get_AudioLinkLog(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_TFunctionKey* mlsrv_TMLsystem_get_FunctionKey(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_TStandby* mlsrv_TMLsystem_get_Standby(mlsrv_TMLsystem* self);
MLSRV_API mlsrv_TAutoClock* mlsrv_TMLsystem_get_AutoClock(mlsrv_TMLsystem* self);
MLSRV_API uint8_t mlsrv_TMLsystem_get_Node(mlsrv_TMLsystem* self);

/* ---- TMasterExist (MLsystem) ---- */
typedef void (*mlsrv_TMasterExist_OnPCscreenExist_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
MLSRV_API void mlsrv_TMasterExist_Destroy(mlsrv_TMasterExist* self);
MLSRV_API void mlsrv_TMasterExist_TGprocess(mlsrv_TMasterExist* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TMasterExist_SendProductInfo(mlsrv_TMasterExist* self);
MLSRV_API void mlsrv_TMasterExist_OnPCscreenExist(mlsrv_TMasterExist* self, mlsrv_TMasterExist_OnPCscreenExist_cb callback, void* context);
MLSRV_API mlsrv_TMasterExistQuery* mlsrv_TMasterExist_get_QueryAM(mlsrv_TMasterExist* self);
MLSRV_API mlsrv_TMasterExistQuery* mlsrv_TMasterExist_get_QueryVM(mlsrv_TMasterExist* self);
MLSRV_API mlsrv_TUserMasterExistQuery* mlsrv_TMasterExist_get_UserMasterExistQuery(mlsrv_TMasterExist* self);
MLSRV_API mlsrv_TMasterExistServe* mlsrv_TMasterExist_get_Serve(mlsrv_TMasterExist* self);
MLSRV_API mlsrv_TMasterExistSL* mlsrv_TMasterExist_get_SL(mlsrv_TMasterExist* self);

/* ---- TUserMasterExistQuery : TMLServerBaseComponent (MLsystem) ---- */
typedef void (*mlsrv_TUserMasterExistQuery_OnResult_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1, int arg2, mlsrv_Object* arg3);
MLSRV_API void mlsrv_TUserMasterExistQuery_Destroy(mlsrv_TUserMasterExistQuery* self);
MLSRV_API void mlsrv_TUserMasterExistQuery_Result(mlsrv_TUserMasterExistQuery* self, uint8_t address, int exists);
MLSRV_API void mlsrv_TUserMasterExistQuery_TGprocess(mlsrv_TUserMasterExistQuery* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TUserMasterExistQuery_Query(mlsrv_TUserMasterExistQuery* self, uint8_t address, mlsrv_Object* requester);
MLSRV_API void mlsrv_TUserMasterExistQuery_OnResult(mlsrv_TUserMasterExistQuery* self, mlsrv_TUserMasterExistQuery_OnResult_cb callback, void* context);

/* ---- TMasterExistQuery (MLsystem) ---- */
MLSRV_API void mlsrv_TMasterExistQuery_Destroy(mlsrv_TMasterExistQuery* self);
MLSRV_API void mlsrv_TMasterExistQuery_TGprocess(mlsrv_TMasterExistQuery* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TMasterExistQuery_Query(mlsrv_TMasterExistQuery* self, mlsrv_TMLServerBaseComponent* requester);
MLSRV_API uint8_t mlsrv_TMasterExistQuery_get_Destination(mlsrv_TMasterExistQuery* self);
MLSRV_API int32_t mlsrv_TMasterExistQuery_get_Timeout(mlsrv_TMasterExistQuery* self);
MLSRV_API void mlsrv_TMasterExistQuery_set_Timeout(mlsrv_TMasterExistQuery* self, int32_t value);

/* ---- TMasterExistServe (MLsystem) ---- */
MLSRV_API void mlsrv_TMasterExistServe_Destroy(mlsrv_TMasterExistServe* self);
MLSRV_API void mlsrv_TMasterExistServe_TGprocess(mlsrv_TMasterExistServe* self, const uint8_t* tg, int32_t tgLength);

/* ---- TMasterExistSL (MLsystem) ---- */
MLSRV_API void mlsrv_TMasterExistSL_Destroy(mlsrv_TMasterExistSL* self);
MLSRV_API void mlsrv_TMasterExistSL_TGprocess(mlsrv_TMasterExistSL* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API int32_t mlsrv_TMasterExistSL_Answer96aTelegram(uint8_t destination, uint8_t sender, uint8_t* buffer, int32_t size);
MLSRV_API int32_t mlsrv_TMasterExistSL_Answer96bTelegram(uint8_t destination, uint8_t sender, uint8_t* buffer, int32_t size);

/* ---- TFunctionKey (MLsystem) ---- */
typedef void (*mlsrv_TFunctionKey_OnChange_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API void mlsrv_TFunctionKey_Destroy(mlsrv_TFunctionKey* self);
MLSRV_API void mlsrv_TFunctionKey_TGprocess(mlsrv_TFunctionKey* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TFunctionKey_RequestKey(mlsrv_TFunctionKey* self, mlsrv_TMLServerBaseComponent* applicant);
MLSRV_API void mlsrv_TFunctionKey_ReleaseKey(mlsrv_TFunctionKey* self, mlsrv_TMLServerBaseComponent* applicant);
MLSRV_API void mlsrv_TFunctionKey_KeyResponse(mlsrv_TFunctionKey* self, mlsrv_Object* sender, int granted);
MLSRV_API void mlsrv_TFunctionKey_OnChange(mlsrv_TFunctionKey* self, mlsrv_TFunctionKey_OnChange_cb callback, void* context);
MLSRV_API int mlsrv_TFunctionKey_get_Box(mlsrv_TFunctionKey* self);
MLSRV_API int mlsrv_TFunctionKey_get_KeyAtPC(mlsrv_TFunctionKey* self);
MLSRV_API mlsrv_TMLServerBaseComponent* mlsrv_TFunctionKey_get_LocalKeyOwner(mlsrv_TFunctionKey* self);
MLSRV_API int32_t mlsrv_TFunctionKey_get_Timeout(mlsrv_TFunctionKey* self);
MLSRV_API void mlsrv_TFunctionKey_set_Timeout(mlsrv_TFunctionKey* self, int32_t value);

/* ---- TAudioLinkLog (MLsystem) ---- */
MLSRV_API void mlsrv_TAudioLinkLog_Destroy(mlsrv_TAudioLinkLog* self);
MLSRV_API void mlsrv_TAudioLinkLog_TGprocess(mlsrv_TAudioLinkLog* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API mlsrv_TAudioLinkLogQuery* mlsrv_TAudioLinkLog_get_Query(mlsrv_TAudioLinkLog* self);
MLSRV_API mlsrv_TAudioLinkLogServe* mlsrv_TAudioLinkLog_get_Serve(mlsrv_TAudioLinkLog* self);

/* ---- TAudioLinkLogQuery (MLsystem) ---- */
MLSRV_API void mlsrv_TAudioLinkLogQuery_Destroy(mlsrv_TAudioLinkLogQuery* self);
MLSRV_API void mlsrv_TAudioLinkLogQuery_TGprocess(mlsrv_TAudioLinkLogQuery* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TAudioLinkLogQuery_RequestLinkLog(mlsrv_TAudioLinkLogQuery* self, mlsrv_TMLServerBaseComponent* requester, uint8_t destination);
MLSRV_API int32_t mlsrv_TAudioLinkLogQuery_QueryTelegram(uint8_t destination, uint8_t node, int32_t systemConfiguration, uint8_t* buffer, int32_t size);
MLSRV_API uint8_t mlsrv_TAudioLinkLogQuery_get_Destination(mlsrv_TAudioLinkLogQuery* self);
MLSRV_API uint8_t mlsrv_TAudioLinkLogQuery_get_Source(mlsrv_TAudioLinkLogQuery* self);
MLSRV_API int mlsrv_TAudioLinkLogQuery_get_RecordLock(mlsrv_TAudioLinkLogQuery* self);
MLSRV_API int32_t mlsrv_TAudioLinkLogQuery_get_Timeout(mlsrv_TAudioLinkLogQuery* self);
MLSRV_API void mlsrv_TAudioLinkLogQuery_set_Timeout(mlsrv_TAudioLinkLogQuery* self, int32_t value);

/* ---- TAudioLinkLogServe (MLsystem) ---- */
typedef void (*mlsrv_TAudioLinkLogServe_OnChange_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API void mlsrv_TAudioLinkLogServe_Destroy(mlsrv_TAudioLinkLogServe* self);
MLSRV_API void mlsrv_TAudioLinkLogServe_TGprocess(mlsrv_TAudioLinkLogServe* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TAudioLinkLogServe_Activate(mlsrv_TAudioLinkLogServe* self, uint8_t source, int recordLock, const int32_t* newListeners, int32_t newListenersCount);
MLSRV_API void mlsrv_TAudioLinkLogServe_Deactivate(mlsrv_TAudioLinkLogServe* self, uint8_t destination, uint8_t sender);
MLSRV_API void mlsrv_TAudioLinkLogServe_Unsuspend(mlsrv_TAudioLinkLogServe* self, uint8_t source);
MLSRV_API void mlsrv_TAudioLinkLogServe_AddListener(mlsrv_TAudioLinkLogServe* self, int32_t address);
MLSRV_API void mlsrv_TAudioLinkLogServe_RemoveListener(mlsrv_TAudioLinkLogServe* self, int32_t address);
MLSRV_API void mlsrv_TAudioLinkLogServe_SetSource(mlsrv_TAudioLinkLogServe* self, uint8_t value);
MLSRV_API void mlsrv_TAudioLinkLogServe_SetRecordLock(mlsrv_TAudioLinkLogServe* self, int value);
MLSRV_API void mlsrv_TAudioLinkLogServe_Suspend(mlsrv_TAudioLinkLogServe* self);
MLSRV_API void mlsrv_TAudioLinkLogServe_OnChange(mlsrv_TAudioLinkLogServe* self, mlsrv_TAudioLinkLogServe_OnChange_cb callback, void* context);
MLSRV_API int mlsrv_TAudioLinkLogServe_get_Active(mlsrv_TAudioLinkLogServe* self);
MLSRV_API uint8_t mlsrv_TAudioLinkLogServe_get_Source(mlsrv_TAudioLinkLogServe* self);
MLSRV_API int mlsrv_TAudioLinkLogServe_get_RecordLock(mlsrv_TAudioLinkLogServe* self);
MLSRV_API int32_t mlsrv_TAudioLinkLogServe_get_Listeners(mlsrv_TAudioLinkLogServe* self, int32_t* buffer, int32_t size);
MLSRV_API int mlsrv_TAudioLinkLogServe_get_Suspended(mlsrv_TAudioLinkLogServe* self);

/* ---- TStandby : TMLServerBaseComponentWithState (MLsystem) ---- */
typedef void (*mlsrv_TStandby_OnResult_cb)(void* context, mlsrv_Object* arg0, int arg1);
MLSRV_API void mlsrv_TStandby_Destroy(mlsrv_TStandby* self);
MLSRV_API void mlsrv_TStandby_AllStandby(mlsrv_TStandby* self);
MLSRV_API void mlsrv_TStandby_IRprocess(mlsrv_TStandby* self, const uint8_t* ir, int32_t irLength);
MLSRV_API int32_t mlsrv_TStandby_Telegram(uint8_t sender, uint8_t* buffer, int32_t size);
MLSRV_API void mlsrv_TStandby_OnResult(mlsrv_TStandby* self, mlsrv_TStandby_OnResult_cb callback, void* context);

/* ---- TAutoClock : TMLServerBaseComponent (MLsystem) ---- */
MLSRV_API void mlsrv_TAutoClock_Destroy(mlsrv_TAutoClock* self);
MLSRV_API void mlsrv_TAutoClock_SetEnabled(mlsrv_TAutoClock* self, int value);
MLSRV_API void mlsrv_TAutoClock_TGprocess(mlsrv_TAutoClock* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TAutoClock_RequestClock(mlsrv_TAutoClock* self);
MLSRV_API int mlsrv_TAutoClock_get_Enabled(mlsrv_TAutoClock* self);

/* ---- TMLcentralSources : TMLServerBaseComponentWithState (MLctrSrc) ---- */
typedef void (*mlsrv_TMLcentralSources_OnActiveChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLcentralSources_OnActiveSourceChange_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
typedef void (*mlsrv_TMLcentralSources_OnVideoLinkStatus_cb)(void* context, mlsrv_Object* arg0, uint16_t arg1);
typedef void (*mlsrv_TMLcentralSources_OnMuteByMaster_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_TMLcentralSources_OnReplaced_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_TMLcentralSources_OnStandby_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLcentralSources_OnReselected_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLcentralSources_OnHardStandbyFail_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLcentralSources_OnConnectionChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLcentralSources_OnSelectRejected_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
typedef void (*mlsrv_TMLcentralSources_OnNetSourceReplaced_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
typedef void (*mlsrv_TMLcentralSources_OnSystemStatus_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API mlsrv_TMLcentralSources* mlsrv_TMLcentralSources_Create(uint8_t internetSwitch, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLcentralSources_Destroy(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLgenericDevice* mlsrv_TMLcentralSources_FindByName(mlsrv_TMLcentralSources* self, const char* name);
MLSRV_API mlsrv_TMLgenericDevice* mlsrv_TMLcentralSources_FindBySource(mlsrv_TMLcentralSources* self, uint8_t source);
MLSRV_API void mlsrv_TMLcentralSources_TGprocess(mlsrv_TMLcentralSources* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TMLcentralSources_IRprocess(mlsrv_TMLcentralSources* self, const uint8_t* ir, int32_t irLength, int* handled);
MLSRV_API void mlsrv_TMLcentralSources_BoxReset(mlsrv_TMLcentralSources* self);
MLSRV_API void mlsrv_TMLcentralSources_AllHardStandby(mlsrv_TMLcentralSources* self);
MLSRV_API void mlsrv_TMLcentralSources_ResetAll(mlsrv_TMLcentralSources* self);
MLSRV_API uint8_t mlsrv_TMLcentralSources_GetActiveSource(mlsrv_TMLcentralSources* self);
MLSRV_API uint8_t mlsrv_TMLcentralSources_GetActivator(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLgenericDevice* mlsrv_TMLcentralSources_GetBusyDevice(mlsrv_TMLcentralSources* self);
MLSRV_API uint8_t mlsrv_TMLcentralSources_GetBusyState(mlsrv_TMLcentralSources* self);
MLSRV_API uint8_t mlsrv_TMLcentralSources_GetLinkBits(mlsrv_TMLcentralSources* self);
MLSRV_API void mlsrv_TMLcentralSources_OnActiveChange(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnActiveChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnActiveSourceChange(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnActiveSourceChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnVideoLinkStatus(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnVideoLinkStatus_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnMuteByMaster(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnMuteByMaster_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnReplaced(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnReplaced_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnStandby(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnStandby_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnReselected(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnReselected_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnHardStandbyFail(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnHardStandbyFail_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnConnectionChange(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnConnectionChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnSelectRejected(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnSelectRejected_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnNetSourceReplaced(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnNetSourceReplaced_cb callback, void* context);
MLSRV_API void mlsrv_TMLcentralSources_OnSystemStatus(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnSystemStatus_cb callback, void* context);
MLSRV_API mlsrv_TMLradioDevice* mlsrv_TMLcentralSources_get_Radio(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLcdDevice* mlsrv_TMLcentralSources_get_Cd(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLatapeDevice* mlsrv_TMLcentralSources_get_Atape(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLtvDevice* mlsrv_TMLcentralSources_get_Tv(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLvtapeDevice* mlsrv_TMLcentralSources_get_Vtape(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLvtape2Device* mlsrv_TMLcentralSources_get_Vtape2(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLvauxDevice* mlsrv_TMLcentralSources_get_Vaux(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLsatDevice* mlsrv_TMLcentralSources_get_Sat(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLnradioDevice* mlsrv_TMLcentralSources_get_Nradio(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLnmusicDevice* mlsrv_TMLcentralSources_get_Nmusic(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLdvdDevice* mlsrv_TMLcentralSources_get_Dvd(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLaauxDevice* mlsrv_TMLcentralSources_get_Aaux(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLdoorCameraDevice* mlsrv_TMLcentralSources_get_DoorCamera(mlsrv_TMLcentralSources* self);
MLSRV_API mlsrv_TMLlistenInDevice* mlsrv_TMLcentralSources_get_ListenIn(mlsrv_TMLcentralSources* self);
MLSRV_API int32_t mlsrv_TMLcentralSources_get_Devices(mlsrv_TMLcentralSources* self, mlsrv_TMLgenericDevice** buffer, int32_t size);
MLSRV_API uint8_t mlsrv_TMLcentralSources_get_InternetSwitch(mlsrv_TMLcentralSources* self);
MLSRV_API uint16_t mlsrv_TMLcentralSources_get_VideoLinkStatus(mlsrv_TMLcentralSources* self);
MLSRV_API int mlsrv_TMLcentralSources_get_MasterReplaced(mlsrv_TMLcentralSources* self);
MLSRV_API int mlsrv_TMLcentralSources_get_OriginalCompatibility(mlsrv_TMLcentralSources* self);
MLSRV_API void mlsrv_TMLcentralSources_set_OriginalCompatibility(mlsrv_TMLcentralSources* self, int value);

/* ---- TMLgenericDevice : TMLServerBaseComponentWithState (MLgenDev) ---- */
#define mlsrv_TMLgenericDevice_ActivatorNames { "Unknown", "IR", "Timer", "Application" }
typedef void (*mlsrv_TMLgenericDevice_OnActiveChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLgenericDevice_OnStatusChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLgenericDevice_OnMuteByMaster_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_TMLgenericDevice_OnReplaced_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_TMLgenericDevice_OnStandby_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLgenericDevice_OnReselected_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLgenericDevice_OnHardStandbyFail_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLgenericDevice_OnConnectionChange_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TMLgenericDevice_OnNetSourceReplaced_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
typedef void (*mlsrv_TMLgenericDevice_OnSelectRejected_cb)(void* context, mlsrv_Object* arg0, uint8_t arg1);
typedef void (*mlsrv_TMLgenericDevice_OnSystemStatus_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API mlsrv_TMLgenericDevice* mlsrv_TMLgenericDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLgenericDevice_Destroy(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_Reset(mlsrv_TMLgenericDevice* self, int notify);
MLSRV_API void mlsrv_TMLgenericDevice_ActivateInternalState(mlsrv_TMLgenericDevice* self, const mlsrv_TStateRecord* record);
MLSRV_API void mlsrv_TMLgenericDevice_Activate(mlsrv_TMLgenericDevice* self, uint8_t activator);
MLSRV_API void mlsrv_TMLgenericDevice_SourceControl(mlsrv_TMLgenericDevice* self, uint8_t key);
MLSRV_API void mlsrv_TMLgenericDevice_HardStandby(mlsrv_TMLgenericDevice* self, uint8_t p3, uint8_t p4, uint8_t p5);
MLSRV_API void mlsrv_TMLgenericDevice_SoftStandby(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_Play(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_Stop(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_Wind(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_Rewind(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_StepUp(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_StepDown(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_SendKey(mlsrv_TMLgenericDevice* self, uint8_t key);
MLSRV_API void mlsrv_TMLgenericDevice_SendNumber(mlsrv_TMLgenericDevice* self, uint8_t n);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_GetLinkBits(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_SetType12(mlsrv_TMLgenericDevice* self, uint8_t mode);
MLSRV_API void mlsrv_TMLgenericDevice_DoStatusChange(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_TGprocess(mlsrv_TMLgenericDevice* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TMLgenericDevice_TGIRprocess(mlsrv_TMLgenericDevice* self, const uint8_t* ir, int32_t irLength, int* handled);
MLSRV_API int mlsrv_TMLgenericDevice_IsSourceControlKey(uint8_t key);
MLSRV_API void mlsrv_TMLgenericDevice_OnActiveChange(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnActiveChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnStatusChange(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnStatusChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnMuteByMaster(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnMuteByMaster_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnReplaced(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnReplaced_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnStandby(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnStandby_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnReselected(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnReselected_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnHardStandbyFail(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnHardStandbyFail_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnConnectionChange(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnConnectionChange_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnNetSourceReplaced(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnNetSourceReplaced_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnSelectRejected(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnSelectRejected_cb callback, void* context);
MLSRV_API void mlsrv_TMLgenericDevice_OnSystemStatus(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnSystemStatus_cb callback, void* context);
MLSRV_API mlsrv_TMLcentralSources* mlsrv_TMLgenericDevice_get_Owner(mlsrv_TMLgenericDevice* self);
MLSRV_API int32_t mlsrv_TMLgenericDevice_get_FriendlyName(mlsrv_TMLgenericDevice* self, char* buffer, int32_t size);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_Source(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_set_Source(mlsrv_TMLgenericDevice* self, uint8_t value);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_IrLink(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_Beo4Key(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_set_Beo4Key(mlsrv_TMLgenericDevice* self, uint8_t value);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_IrByte0(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_IrByte2(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_Audio(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_AcceptsNumber(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_StatusActivity(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_StatusPosition(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_LastDigit(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_set_LastDigit(mlsrv_TMLgenericDevice* self, uint8_t value);
MLSRV_API uint16_t mlsrv_TMLgenericDevice_get_StatusMediaPosition(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_Type12(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_ListenLink(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_ListenLocal(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_Field63(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_Field64(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_Field65(mlsrv_TMLgenericDevice* self);
MLSRV_API int mlsrv_TMLgenericDevice_get_Active(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_Activator(mlsrv_TMLgenericDevice* self);
MLSRV_API int32_t mlsrv_TMLgenericDevice_get_StatusText(mlsrv_TMLgenericDevice* self, char* buffer, int32_t size);
MLSRV_API int mlsrv_TMLgenericDevice_get_SelectedByIrType2(mlsrv_TMLgenericDevice* self);
MLSRV_API int32_t mlsrv_TMLgenericDevice_get_InternetSwitch(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_LastNetSource(mlsrv_TMLgenericDevice* self);
MLSRV_API uint8_t mlsrv_TMLgenericDevice_get_RejectCode(mlsrv_TMLgenericDevice* self);
MLSRV_API int32_t mlsrv_TMLgenericDevice_get_Timeout(mlsrv_TMLgenericDevice* self);
MLSRV_API void mlsrv_TMLgenericDevice_set_Timeout(mlsrv_TMLgenericDevice* self, int32_t value);

/* ---- TMLlistenInDevice : TMLgenericDevice (MLgenDev) ---- */
MLSRV_API mlsrv_TMLlistenInDevice* mlsrv_TMLlistenInDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLlistenInDevice_Destroy(mlsrv_TMLlistenInDevice* self);
MLSRV_API void mlsrv_TMLlistenInDevice_ListenIn(mlsrv_TMLlistenInDevice* self, uint8_t activator);
MLSRV_API int32_t mlsrv_TMLlistenInDevice_ActiveSourceTelegram(uint8_t destination, uint8_t sender, uint8_t* buffer, int32_t size);
MLSRV_API int32_t mlsrv_TMLlistenInDevice_get_ActiveSourceTimeout(mlsrv_TMLlistenInDevice* self);
MLSRV_API void mlsrv_TMLlistenInDevice_set_ActiveSourceTimeout(mlsrv_TMLlistenInDevice* self, int32_t value);

/* ---- TMLradioDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLradioDevice* mlsrv_TMLradioDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLradioDevice_Destroy(mlsrv_TMLradioDevice* self);

/* ---- TMLcdDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLcdDevice* mlsrv_TMLcdDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLcdDevice_Destroy(mlsrv_TMLcdDevice* self);

/* ---- TMLatapeDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLatapeDevice* mlsrv_TMLatapeDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLatapeDevice_Destroy(mlsrv_TMLatapeDevice* self);

/* ---- TMLtvDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLtvDevice* mlsrv_TMLtvDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLtvDevice_Destroy(mlsrv_TMLtvDevice* self);

/* ---- TMLvtapeDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLvtapeDevice* mlsrv_TMLvtapeDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLvtapeDevice_Destroy(mlsrv_TMLvtapeDevice* self);

/* ---- TMLvtape2Device : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLvtape2Device* mlsrv_TMLvtape2Device_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLvtape2Device_Destroy(mlsrv_TMLvtape2Device* self);

/* ---- TMLvauxDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLvauxDevice* mlsrv_TMLvauxDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLvauxDevice_Destroy(mlsrv_TMLvauxDevice* self);

/* ---- TMLsatDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLsatDevice* mlsrv_TMLsatDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLsatDevice_Destroy(mlsrv_TMLsatDevice* self);

/* ---- TMLnradioDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLnradioDevice* mlsrv_TMLnradioDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLnradioDevice_Destroy(mlsrv_TMLnradioDevice* self);

/* ---- TMLnmusicDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLnmusicDevice* mlsrv_TMLnmusicDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLnmusicDevice_Destroy(mlsrv_TMLnmusicDevice* self);

/* ---- TMLdvdDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLdvdDevice* mlsrv_TMLdvdDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLdvdDevice_Destroy(mlsrv_TMLdvdDevice* self);

/* ---- TMLaauxDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLaauxDevice* mlsrv_TMLaauxDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLaauxDevice_Destroy(mlsrv_TMLaauxDevice* self);

/* ---- TMLdoorCameraDevice : TMLgenericDevice (MLsysDev) ---- */
MLSRV_API mlsrv_TMLdoorCameraDevice* mlsrv_TMLdoorCameraDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system);
MLSRV_API void mlsrv_TMLdoorCameraDevice_Destroy(mlsrv_TMLdoorCameraDevice* self);

/* ---- TPCgenericDevice : TMLServerBaseComponent (PCgenDev) ---- */
typedef void (*mlsrv_TPCgenericDevice_OnDistributingChange_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCgenericDevice_OnLocallySelectedChange_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCgenericDevice_OnStateChange_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCgenericDevice_OnReselect_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCgenericDevice_OnNavigatorActivate_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCgenericDevice_OnStatus_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCgenericDevice_OnKey_cb)(void* context, mlsrv_TPCgenericDevice* arg0, uint8_t arg1, uint8_t arg2, uint8_t arg3, uint8_t arg4);
typedef void (*mlsrv_TPCgenericDevice_OnSelect_cb)(void* context, mlsrv_TPCgenericDevice* arg0, int arg1);
typedef void (*mlsrv_TPCgenericDevice_OnDeactivatedByStandby_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
MLSRV_API void mlsrv_TPCgenericDevice_Destroy(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_UpdateState(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_BroadcastStatus(mlsrv_TPCgenericDevice* self, uint8_t kind);
MLSRV_API void mlsrv_TPCgenericDevice_DoStatus(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_TGprocess(mlsrv_TPCgenericDevice* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TPCgenericDevice_IRprocess(mlsrv_TPCgenericDevice* self, const uint8_t* ir, int32_t irLength, int* handled);
MLSRV_API void mlsrv_TPCgenericDevice_SendPriSystemStatus(mlsrv_TPCgenericDevice* self, uint8_t destination);
MLSRV_API void mlsrv_TPCgenericDevice_SendSourceStatus(mlsrv_TPCgenericDevice* self, uint8_t kind, uint8_t a, uint8_t p4, uint8_t p5, uint8_t p6);
MLSRV_API void mlsrv_TPCgenericDevice_SendAsciiStatus(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_ActivateLocallySelected(mlsrv_TPCgenericDevice* self, uint8_t activator);
MLSRV_API void mlsrv_TPCgenericDevice_DeactivateLocallySelected(mlsrv_TPCgenericDevice* self, int byStandby);
MLSRV_API void mlsrv_TPCgenericDevice_Deblank(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_SetDistributingKeepActivator(mlsrv_TPCgenericDevice* self, int value);
MLSRV_API void mlsrv_TPCgenericDevice_SetDistributing(mlsrv_TPCgenericDevice* self, int value, uint8_t activator);
MLSRV_API void mlsrv_TPCgenericDevice_SetActivator(mlsrv_TPCgenericDevice* self, uint8_t activator);
MLSRV_API void mlsrv_TPCgenericDevice_SetPosition(mlsrv_TPCgenericDevice* self, uint8_t position);
MLSRV_API void mlsrv_TPCgenericDevice_SetDisplayText(mlsrv_TPCgenericDevice* self, const char* text);
MLSRV_API void mlsrv_TPCgenericDevice_SendStaticText(mlsrv_TPCgenericDevice* self, const uint8_t* header, int32_t headerLength, const char* text);
MLSRV_API int32_t mlsrv_TPCgenericDevice_StaticTextTelegram(mlsrv_TPCgenericDevice* self, const uint8_t* header, int32_t headerLength, const char* text, uint8_t* buffer, int32_t size);
MLSRV_API void mlsrv_TPCgenericDevice_SetNavState(mlsrv_TPCgenericDevice* self, int32_t value);
MLSRV_API void mlsrv_TPCgenericDevice_NavStateEvent(mlsrv_TPCgenericDevice* self, int32_t value);
MLSRV_API int32_t mlsrv_TPCgenericDevice_GetNavState(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_SendNavigatorStatus(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_IsAlias(const char* name, uint8_t source);
MLSRV_API void mlsrv_TPCgenericDevice_SetSpeakerMode(mlsrv_TPCgenericDevice* self, uint8_t value);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_GetSpeakerMode(mlsrv_TPCgenericDevice* self);
MLSRV_API int32_t mlsrv_TPCgenericDevice_GetMenuName(mlsrv_TPCgenericDevice* self, char* buffer, int32_t size);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_WantedSignalType(mlsrv_TMLserverSettings* registry, uint8_t index);
MLSRV_API void mlsrv_TPCgenericDevice_OnDistributingChange(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnDistributingChange_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnLocallySelectedChange(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnLocallySelectedChange_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnStateChange(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnStateChange_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnReselect(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnReselect_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnNavigatorActivate(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnNavigatorActivate_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnStatus(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnStatus_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnKey(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnKey_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnSelect(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnSelect_cb callback, void* context);
MLSRV_API void mlsrv_TPCgenericDevice_OnDeactivatedByStandby(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnDeactivatedByStandby_cb callback, void* context);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_Source(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_set_Source(mlsrv_TPCgenericDevice* self, uint8_t value);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_LinkId(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_LinkKey(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_set_LinkKey(mlsrv_TPCgenericDevice* self, uint8_t value);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_IrByte0(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_IrByte2(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_IrAlways(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_SendTextStatus(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_AutoDeblank(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_MasterNode(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_Audio(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_PositionFromConnect(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_StatusToRequesterOnly(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_Requester(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_Distributing(mlsrv_TPCgenericDevice* self);
MLSRV_API int mlsrv_TPCgenericDevice_get_LocallySelected(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_Activator(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_State(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_Position(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_PositionStore(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_set_PositionStore(mlsrv_TPCgenericDevice* self, uint8_t value);
MLSRV_API uint16_t mlsrv_TPCgenericDevice_get_TimeValue(mlsrv_TPCgenericDevice* self);
MLSRV_API int32_t mlsrv_TPCgenericDevice_get_DisplayText(mlsrv_TPCgenericDevice* self, char* buffer, int32_t size);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_TextLength(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_set_TextLength(mlsrv_TPCgenericDevice* self, uint8_t value);
MLSRV_API int mlsrv_TPCgenericDevice_get_TextTwice(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_set_TextTwice(mlsrv_TPCgenericDevice* self, int value);
MLSRV_API int32_t mlsrv_TPCgenericDevice_get_NavigatorState(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_SlNavigatorValue(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_ScreenFormat(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_WantedSignal(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_WantedSignalChanged(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_LinkConnectSender(mlsrv_TPCgenericDevice* self);
MLSRV_API void mlsrv_TPCgenericDevice_set_LinkConnectSender(mlsrv_TPCgenericDevice* self, uint8_t value);
MLSRV_API int32_t mlsrv_TPCgenericDevice_get_MenuNameKey(mlsrv_TPCgenericDevice* self, char* buffer, int32_t size);
MLSRV_API void mlsrv_TPCgenericDevice_set_MenuNameKey(mlsrv_TPCgenericDevice* self, const char* value);
MLSRV_API int mlsrv_TPCgenericDevice_get_IsActive(mlsrv_TPCgenericDevice* self);
MLSRV_API uint8_t mlsrv_TPCgenericDevice_get_SpeakerMode(mlsrv_TPCgenericDevice* self);

/* ---- TPCsoundDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCsoundDevice* mlsrv_TPCsoundDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCsoundDevice_Destroy(mlsrv_TPCsoundDevice* self);

/* ---- TPCcdDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCcdDevice* mlsrv_TPCcdDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCcdDevice_Destroy(mlsrv_TPCcdDevice* self);

/* ---- TPCtvDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCtvDevice* mlsrv_TPCtvDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCtvDevice_Destroy(mlsrv_TPCtvDevice* self);

/* ---- TPCmusicDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCmusicDevice* mlsrv_TPCmusicDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCmusicDevice_Destroy(mlsrv_TPCmusicDevice* self);

/* ---- TPCnavigatorDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCnavigatorDevice* mlsrv_TPCnavigatorDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCnavigatorDevice_Destroy(mlsrv_TPCnavigatorDevice* self);

/* ---- TPCPhotoDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCPhotoDevice* mlsrv_TPCPhotoDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCPhotoDevice_Destroy(mlsrv_TPCPhotoDevice* self);

/* ---- TPCWebDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCWebDevice* mlsrv_TPCWebDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCWebDevice_Destroy(mlsrv_TPCWebDevice* self);

/* ---- TPCVideoDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCVideoDevice* mlsrv_TPCVideoDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCVideoDevice_Destroy(mlsrv_TPCVideoDevice* self);

/* ---- TPCradioDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCradioDevice* mlsrv_TPCradioDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCradioDevice_Destroy(mlsrv_TPCradioDevice* self);

/* ---- TPCdvdDevice : TPCgenericDevice (PCsysDev) ---- */
MLSRV_API mlsrv_TPCdvdDevice* mlsrv_TPCdvdDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCdvdDevice_Destroy(mlsrv_TPCdvdDevice* self);

/* ---- TPCsources : TMLServerBaseComponentWithState (PCsrc) ---- */
typedef void (*mlsrv_TPCsources_OnDeviceChange_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCsources_OnSelect_cb)(void* context, mlsrv_TPCgenericDevice* arg0, int arg1);
typedef void (*mlsrv_TPCsources_OnDeactivatedByStandby_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCsources_OnReselect_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCsources_OnReactivateFromML_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCsources_OnKeyDenied_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
typedef void (*mlsrv_TPCsources_OnAfterDeviceChange_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
MLSRV_API mlsrv_TPCsources* mlsrv_TPCsources_Create(int debug, mlsrv_TMLsystem* system, int localTvAvailable, int withSl, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCsources_Destroy(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TMLServerBaseComponentWithState* mlsrv_TPCsources_BusyHandler(mlsrv_TPCsources* self);
MLSRV_API uint8_t mlsrv_TPCsources_BusyState(mlsrv_TPCsources* self);
MLSRV_API uint8_t mlsrv_TPCsources_SourceOfLocallySelected(mlsrv_TPCsources* self);
MLSRV_API uint8_t mlsrv_TPCsources_SourceOfDistributing(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCgenericDevice* mlsrv_TPCsources_FindByName(mlsrv_TPCsources* self, const char* name);
MLSRV_API mlsrv_TPCgenericDevice* mlsrv_TPCsources_FindBySource(mlsrv_TPCsources* self, uint8_t source);
MLSRV_API void mlsrv_TPCsources_SendStandbyTerminated(mlsrv_TPCsources* self, uint8_t destination, uint8_t sender, uint8_t source);
MLSRV_API void mlsrv_TPCsources_TGprocess(mlsrv_TPCsources* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TPCsources_IRprocess(mlsrv_TPCsources* self, const uint8_t* ir, int32_t irLength, int* handled);
MLSRV_API void mlsrv_TPCsources_AllStandby(mlsrv_TPCsources* self);
MLSRV_API void mlsrv_TPCsources_ShutdownDistributingDevice(mlsrv_TPCsources* self, uint8_t source);
MLSRV_API int32_t mlsrv_TPCsources_SourceName(uint8_t source, char* buffer, int32_t size);
MLSRV_API void mlsrv_TPCsources_OnDeviceChange(mlsrv_TPCsources* self, mlsrv_TPCsources_OnDeviceChange_cb callback, void* context);
MLSRV_API void mlsrv_TPCsources_OnSelect(mlsrv_TPCsources* self, mlsrv_TPCsources_OnSelect_cb callback, void* context);
MLSRV_API void mlsrv_TPCsources_OnDeactivatedByStandby(mlsrv_TPCsources* self, mlsrv_TPCsources_OnDeactivatedByStandby_cb callback, void* context);
MLSRV_API void mlsrv_TPCsources_OnReselect(mlsrv_TPCsources* self, mlsrv_TPCsources_OnReselect_cb callback, void* context);
MLSRV_API void mlsrv_TPCsources_OnReactivateFromML(mlsrv_TPCsources* self, mlsrv_TPCsources_OnReactivateFromML_cb callback, void* context);
MLSRV_API void mlsrv_TPCsources_OnKeyDenied(mlsrv_TPCsources* self, mlsrv_TPCsources_OnKeyDenied_cb callback, void* context);
MLSRV_API void mlsrv_TPCsources_OnAfterDeviceChange(mlsrv_TPCsources* self, mlsrv_TPCsources_OnAfterDeviceChange_cb callback, void* context);
MLSRV_API int mlsrv_TPCsources_get_WithSl(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCMLmaster* mlsrv_TPCsources_get_AudioMaster(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCMLmaster* mlsrv_TPCsources_get_VideoMaster(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCSLhandler* mlsrv_TPCsources_get_SLhandler(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCsoundDevice* mlsrv_TPCsources_get_Sound(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCcdDevice* mlsrv_TPCsources_get_Cd(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCtvDevice* mlsrv_TPCsources_get_Tv(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCmusicDevice* mlsrv_TPCsources_get_Music(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCradioDevice* mlsrv_TPCsources_get_Radio(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCdvdDevice* mlsrv_TPCsources_get_Dvd(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCnavigatorDevice* mlsrv_TPCsources_get_Navigator(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCPhotoDevice* mlsrv_TPCsources_get_Photo(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCWebDevice* mlsrv_TPCsources_get_Web(mlsrv_TPCsources* self);
MLSRV_API mlsrv_TPCVideoDevice* mlsrv_TPCsources_get_Video(mlsrv_TPCsources* self);
MLSRV_API int32_t mlsrv_TPCsources_get_Devices(mlsrv_TPCsources* self, mlsrv_TPCgenericDevice** buffer, int32_t size);
MLSRV_API int mlsrv_TPCsources_get_AnyDistributing(mlsrv_TPCsources* self);
MLSRV_API int mlsrv_TPCsources_get_AnyLocallySelected(mlsrv_TPCsources* self);

/* ---- TPCMLmaster : TMLServerBaseComponentWithState (PCsrc) ---- */
typedef void (*mlsrv_TPCMLmaster_OnKeyDenied_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
MLSRV_API mlsrv_TPCMLmaster* mlsrv_TPCMLmaster_Create(mlsrv_TPCsources* owner, int debug, mlsrv_TMLsystem* system, uint8_t node);
MLSRV_API void mlsrv_TPCMLmaster_Destroy(mlsrv_TPCMLmaster* self);
MLSRV_API int mlsrv_TPCMLmaster_Administers(mlsrv_TPCMLmaster* self, uint8_t source);
MLSRV_API void mlsrv_TPCMLmaster_AddDevice(mlsrv_TPCMLmaster* self, mlsrv_TPCgenericDevice* device);
MLSRV_API void mlsrv_TPCMLmaster_StopAll(mlsrv_TPCMLmaster* self);
MLSRV_API void mlsrv_TPCMLmaster_Fake_Link_Connect_Command(mlsrv_TPCMLmaster* self, uint8_t source);
MLSRV_API void mlsrv_TPCMLmaster_IRprocess(mlsrv_TPCMLmaster* self, const uint8_t* ir, int32_t irLength);
MLSRV_API void mlsrv_TPCMLmaster_Shutdown(mlsrv_TPCMLmaster* self);
MLSRV_API void mlsrv_TPCMLmaster_ActivateInternalState(mlsrv_TPCMLmaster* self, uint8_t state, uint8_t requester, uint8_t activator, uint8_t source, uint8_t extra);
MLSRV_API void mlsrv_TPCMLmaster_SendLinkConnectStatus(mlsrv_TPCMLmaster* self, uint8_t destination, uint8_t source, uint8_t type, uint8_t p5, uint16_t p6);
MLSRV_API void mlsrv_TPCMLmaster_TGprocess(mlsrv_TPCMLmaster* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TPCMLmaster_OnKeyDenied(mlsrv_TPCMLmaster* self, mlsrv_TPCMLmaster_OnKeyDenied_cb callback, void* context);
MLSRV_API uint8_t mlsrv_TPCMLmaster_get_Node(mlsrv_TPCMLmaster* self);
MLSRV_API uint8_t mlsrv_TPCMLmaster_get_ActiveSourceDefault(mlsrv_TPCMLmaster* self);
MLSRV_API void mlsrv_TPCMLmaster_set_ActiveSourceDefault(mlsrv_TPCMLmaster* self, uint8_t value);
MLSRV_API int mlsrv_TPCMLmaster_get_ActiveSourceDefaultForce(mlsrv_TPCMLmaster* self);
MLSRV_API void mlsrv_TPCMLmaster_set_ActiveSourceDefaultForce(mlsrv_TPCMLmaster* self, int value);
MLSRV_API int32_t mlsrv_TPCMLmaster_get_Devices(mlsrv_TPCMLmaster* self, mlsrv_TPCgenericDevice** buffer, int32_t size);
MLSRV_API int32_t mlsrv_TPCMLmaster_get_TimeoutUpdSrcUsers(mlsrv_TPCMLmaster* self);
MLSRV_API void mlsrv_TPCMLmaster_set_TimeoutUpdSrcUsers(mlsrv_TPCMLmaster* self, int32_t value);
MLSRV_API int32_t mlsrv_TPCMLmaster_get_TimeoutDisconListeners(mlsrv_TPCMLmaster* self);
MLSRV_API void mlsrv_TPCMLmaster_set_TimeoutDisconListeners(mlsrv_TPCMLmaster* self, int32_t value);

/* ---- TPCSLhandler : TMLServerBaseComponentWithState (PCsrc) ---- */
typedef void (*mlsrv_TPCSLhandler_OnKeyDenied_cb)(void* context, mlsrv_TPCgenericDevice* arg0);
MLSRV_API mlsrv_TPCSLhandler* mlsrv_TPCSLhandler_Create(mlsrv_TPCsources* owner, mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPCSLhandler_Destroy(mlsrv_TPCSLhandler* self);
MLSRV_API void mlsrv_TPCSLhandler_ReadScreenSettings(mlsrv_TPCSLhandler* self);
MLSRV_API int mlsrv_TPCSLhandler_Administers(mlsrv_TPCSLhandler* self, uint8_t source);
MLSRV_API void mlsrv_TPCSLhandler_AddDevice(mlsrv_TPCSLhandler* self, mlsrv_TPCgenericDevice* device);
MLSRV_API void mlsrv_TPCSLhandler_StopAll(mlsrv_TPCSLhandler* self);
MLSRV_API int32_t mlsrv_TPCSLhandler_SourceConnectStatusTelegram(uint8_t destination, uint8_t source, uint8_t p, uint8_t* buffer, int32_t size);
MLSRV_API int32_t mlsrv_TPCSLhandler_SourceConnectStatusTelegram_2(uint8_t destination, uint8_t source, uint8_t p1, uint8_t p4, uint8_t* buffer, int32_t size);
MLSRV_API uint8_t mlsrv_TPCSLhandler_SourceOfDistributing(mlsrv_TPCSLhandler* self);
MLSRV_API void mlsrv_TPCSLhandler_ScreenFormat(mlsrv_TPCSLhandler* self, uint8_t code, uint8_t* format, uint8_t* keep);
MLSRV_API void mlsrv_TPCSLhandler_TGprocess(mlsrv_TPCSLhandler* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TPCSLhandler_IRprocess(mlsrv_TPCSLhandler* self, const uint8_t* ir, int32_t irLength);
MLSRV_API void mlsrv_TPCSLhandler_ActivateInternalState(mlsrv_TPCSLhandler* self, uint8_t state);
MLSRV_API void mlsrv_TPCSLhandler_Shutdown(mlsrv_TPCSLhandler* self);
MLSRV_API void mlsrv_TPCSLhandler_OnKeyDenied(mlsrv_TPCSLhandler* self, mlsrv_TPCSLhandler_OnKeyDenied_cb callback, void* context);
MLSRV_API uint8_t mlsrv_TPCSLhandler_get_Node(mlsrv_TPCSLhandler* self);
MLSRV_API int32_t mlsrv_TPCSLhandler_get_PictureFormat(mlsrv_TPCSLhandler* self);
MLSRV_API int32_t mlsrv_TPCSLhandler_get_KeepAspectRatio(mlsrv_TPCSLhandler* self);
MLSRV_API int32_t mlsrv_TPCSLhandler_get_Devices(mlsrv_TPCSLhandler* self, mlsrv_TPCgenericDevice** buffer, int32_t size);

/* ---- TBOaudio (BOaudio) ---- */
typedef void (*mlsrv_TBOaudio_OnHeadphoneSwitch_cb)(void* context);
typedef void (*mlsrv_TBOaudio_OnSound_cb)(void* context);
typedef void (*mlsrv_TBOaudio_OnSpeakerMute_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_TBOaudio_OnHeadphoneMuteChange_cb)(void* context, mlsrv_Object* arg0, int arg1);
typedef void (*mlsrv_TBOaudio_OnVolume_cb)(void* context, mlsrv_Object* arg0);
typedef void (*mlsrv_TBOaudio_OnSpeakerVolume_cb)(void* context, mlsrv_Object* arg0);
MLSRV_API mlsrv_TBOaudio* mlsrv_TBOaudio_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TBOaudio_Destroy(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_SetVersion(mlsrv_TBOaudio* self, int version);
MLSRV_API int mlsrv_TBOaudio_IsAdjusting(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_SetDisplayText(mlsrv_TBOaudio* self, const char* text);
MLSRV_API void mlsrv_TBOaudio_TGprocess(mlsrv_TBOaudio* self, const uint8_t* tg, int32_t tgLength);
MLSRV_API void mlsrv_TBOaudio_TGIRprocess(mlsrv_TBOaudio* self, const uint8_t* ir, int32_t irLength);
MLSRV_API void mlsrv_TBOaudio_SoundTelegram(mlsrv_TBOaudio* self, mlsrv_Object* sender, uint8_t obj, const uint8_t* d, int32_t dLength);
MLSRV_API void mlsrv_TBOaudio_Initialize(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_Uninitialize(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_RequestSound(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_RequestHeadphoneSwitch(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_VolumeUp(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_VolumeDn(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_BassUp(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_BassDn(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_TrebleUp(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_TrebleDn(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_BalanceUp(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_BalanceDn(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_VolumeChange(mlsrv_TBOaudio* self, uint8_t value);
MLSRV_API void mlsrv_TBOaudio_BalanceChange(mlsrv_TBOaudio* self, uint8_t value);
MLSRV_API void mlsrv_TBOaudio_BassChange(mlsrv_TBOaudio* self, uint8_t value);
MLSRV_API void mlsrv_TBOaudio_TrebleChange(mlsrv_TBOaudio* self, uint8_t value);
MLSRV_API void mlsrv_TBOaudio_LoudnessChange(mlsrv_TBOaudio* self, int on);
MLSRV_API void mlsrv_TBOaudio_SetSound(mlsrv_TBOaudio* self, int32_t volume, int32_t balance, int32_t bass, int32_t treble, int loudness);
MLSRV_API void mlsrv_TBOaudio_SaveDefaults(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_LoadDefaults(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_SetSoundSwSource(mlsrv_TBOaudio* self, uint8_t source);
MLSRV_API void mlsrv_TBOaudio_SetSoundSw(mlsrv_TBOaudio* self, uint8_t source, uint8_t distribute, uint8_t data, uint8_t mute);
MLSRV_API void mlsrv_TBOaudio_SetHeadphoneMute(mlsrv_TBOaudio* self, int mute);
MLSRV_API void mlsrv_TBOaudio_SetHeadphoneMuteNotify(mlsrv_TBOaudio* self, int mute);
MLSRV_API void mlsrv_TBOaudio_SetPowerLinkPower(mlsrv_TBOaudio* self, int on);
MLSRV_API void mlsrv_TBOaudio_SetSpeakerMute(mlsrv_TBOaudio* self, int mute);
MLSRV_API void mlsrv_TBOaudio_SetSpeakerMuteNotify(mlsrv_TBOaudio* self, int mute);
MLSRV_API void mlsrv_TBOaudio_SetSoundActive(mlsrv_TBOaudio* self, int active);
MLSRV_API void mlsrv_TBOaudio_VideoSourceSelected(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_OnHeadphoneSwitch(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnHeadphoneSwitch_cb callback, void* context);
MLSRV_API void mlsrv_TBOaudio_OnSound(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnSound_cb callback, void* context);
MLSRV_API void mlsrv_TBOaudio_OnSpeakerMute(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnSpeakerMute_cb callback, void* context);
MLSRV_API void mlsrv_TBOaudio_OnHeadphoneMuteChange(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnHeadphoneMuteChange_cb callback, void* context);
MLSRV_API void mlsrv_TBOaudio_OnVolume(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnVolume_cb callback, void* context);
MLSRV_API void mlsrv_TBOaudio_OnSpeakerVolume(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnSpeakerVolume_cb callback, void* context);
MLSRV_API int32_t mlsrv_TBOaudio_get_Volume(mlsrv_TBOaudio* self);
MLSRV_API int32_t mlsrv_TBOaudio_get_Balance(mlsrv_TBOaudio* self);
MLSRV_API int32_t mlsrv_TBOaudio_get_Bass(mlsrv_TBOaudio* self);
MLSRV_API int32_t mlsrv_TBOaudio_get_Treble(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_Loudness(mlsrv_TBOaudio* self);
MLSRV_API uint8_t mlsrv_TBOaudio_get_VolumeMin(mlsrv_TBOaudio* self);
MLSRV_API uint8_t mlsrv_TBOaudio_get_VolumeMax(mlsrv_TBOaudio* self);
MLSRV_API int8_t mlsrv_TBOaudio_get_BalanceMin(mlsrv_TBOaudio* self);
MLSRV_API int8_t mlsrv_TBOaudio_get_BalanceMax(mlsrv_TBOaudio* self);
MLSRV_API int8_t mlsrv_TBOaudio_get_BassMin(mlsrv_TBOaudio* self);
MLSRV_API int8_t mlsrv_TBOaudio_get_BassMax(mlsrv_TBOaudio* self);
MLSRV_API int8_t mlsrv_TBOaudio_get_TrebleMin(mlsrv_TBOaudio* self);
MLSRV_API int8_t mlsrv_TBOaudio_get_TrebleMax(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_UserSound(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_set_UserSound(mlsrv_TBOaudio* self, int value);
MLSRV_API uint8_t mlsrv_TBOaudio_get_SoundSwSource(mlsrv_TBOaudio* self);
MLSRV_API uint8_t mlsrv_TBOaudio_get_SoundSwDistribute(mlsrv_TBOaudio* self);
MLSRV_API uint8_t mlsrv_TBOaudio_get_SoundSwData(mlsrv_TBOaudio* self);
MLSRV_API uint8_t mlsrv_TBOaudio_get_SoundSwMute(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_HeadphonePlugged(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_HeadphoneMute(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_PowerLinkPower(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_SpeakerMute(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_SoundActive(mlsrv_TBOaudio* self);
MLSRV_API int mlsrv_TBOaudio_get_Version(mlsrv_TBOaudio* self);
MLSRV_API uint8_t mlsrv_TBOaudio_get_AdjustMode(mlsrv_TBOaudio* self);
MLSRV_API int32_t mlsrv_TBOaudio_get_DisplayText(mlsrv_TBOaudio* self, char* buffer, int32_t size);
MLSRV_API int32_t mlsrv_TBOaudio_get_MixerMuteTime(mlsrv_TBOaudio* self);
MLSRV_API int32_t mlsrv_TBOaudio_get_MixerPriority(mlsrv_TBOaudio* self);
MLSRV_API int32_t mlsrv_TBOaudio_get_AdjustTimeout(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_set_AdjustTimeout(mlsrv_TBOaudio* self, int32_t value);
MLSRV_API int32_t mlsrv_TBOaudio_get_DisplayTimeout(mlsrv_TBOaudio* self);
MLSRV_API void mlsrv_TBOaudio_set_DisplayTimeout(mlsrv_TBOaudio* self, int32_t value);

/* ---- TPLmsgCtr (PLmsgCtr) ---- */
MLSRV_API mlsrv_TPLmsgCtr* mlsrv_TPLmsgCtr_Create(mlsrv_TMLserverAdmin* owner, mlsrv_TBOaudio* audio, mlsrv_TPCsources* pcSources, mlsrv_TMLcentralSources* central, mlsrv_TMLserverSettings* registry);
MLSRV_API void mlsrv_TPLmsgCtr_Destroy(mlsrv_TPLmsgCtr* self);
MLSRV_API void mlsrv_TPLmsgCtr_AddBits(mlsrv_TPLmsgCtr* self, uint8_t value, uint8_t count);
MLSRV_API void mlsrv_TPLmsgCtr_Clear(mlsrv_TPLmsgCtr* self);
MLSRV_API uint8_t mlsrv_TPLmsgCtr_VolToPL(uint8_t volume);
MLSRV_API uint8_t mlsrv_TPLmsgCtr_LsToPLAdr(mlsrv_TPLmsgCtr* self, uint8_t key);
MLSRV_API uint8_t mlsrv_TPLmsgCtr_ActivityMap(uint8_t value);
MLSRV_API void mlsrv_TPLmsgCtr_CollectSourceState(mlsrv_TPLmsgCtr* self);
MLSRV_API void mlsrv_TPLmsgCtr_BuildVolumeMsg(mlsrv_TPLmsgCtr* self);
MLSRV_API void mlsrv_TPLmsgCtr_BuildSourceMsg(mlsrv_TPLmsgCtr* self);
MLSRV_API void mlsrv_TPLmsgCtr_TriggerSource(mlsrv_TPLmsgCtr* self);
MLSRV_API void mlsrv_TPLmsgCtr_TriggerVolume(mlsrv_TPLmsgCtr* self);
MLSRV_API void mlsrv_TPLmsgCtr_SendVolume(mlsrv_TPLmsgCtr* self, uint8_t volume);
MLSRV_API void mlsrv_TPLmsgCtr_Unhook(mlsrv_TPLmsgCtr* self);
MLSRV_API int32_t mlsrv_TPLmsgCtr_get_StaticPLAdr(mlsrv_TPLmsgCtr* self);
MLSRV_API int32_t mlsrv_TPLmsgCtr_get_Message(mlsrv_TPLmsgCtr* self, uint8_t* buffer, int32_t size);

#ifdef __cplusplus
}
#endif

#endif
