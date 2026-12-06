/*
 * mlsrvcontrol.h - C interface of MLsrvControl (high-level control of the B&O BeoPort on top of MLsrv).
 *
 * One function per method of TMLserverControl; every command makes the calls the BeoIpc layer of the original BeoIpcML
 * makes for the same BeoPlayer command. Commands are posted to the box thread and return at once; callbacks arrive
 * from the box thread. Strings are UTF-8. int parameters named like a flag are 0 = false, otherwise true.
 *
 * mlsrvcontrol owns the box thread, which drives MLsrv (mlsrv_TTimer_ProcessTimers, mlsrv_TUSBMLproxy_Poll); the
 * functions of mlsrv.h on the objects of mlsrvcontrol_Admin must run in it: post them with mlsrvcontrol_Post
 * (mlsrvcontrol_InvokeRequired tells whether the caller is another thread).
 *
 * Order: mlsrvcontrol_Create, mlsrvcontrol_SetCallbacks, mlsrvcontrol_Connect ... mlsrvcontrol_Disconnect,
 * mlsrvcontrol_Destroy (also disconnects).
 * mlsrvcontrol_Admin gives the low-level handle of mlsrv.h (library mlsrv, which mlsrvcontrol uses) for everything this
 * interface does not offer; it stays valid until mlsrvcontrol_Destroy (mlsrvcontrol_Create) or until the caller
 * destroys it (mlsrvcontrol_CreateFromAdmin).
 *
 * Errors as in mlsrv.h: no exception leaves a function. An mlsrvcontrol_ function that catches an exception (also one
 * of MLsrv, e.g. mlsrvcontrol_Create with a NULL settings) returns 0, NULL or nothing and keeps the message for the
 * calling thread: mlsrvcontrol_LastError; a call that does not throw clears it. An exception in the box thread (a
 * command, the timers, reading the box, an event handler) goes to mlsrvcontrol_ThreadException, as C#
 * TMLserverControl.ThreadException; the box thread goes on. A function posted with mlsrvcontrol_Post checks
 * mlsrv_LastError itself.
 */
#ifndef MLSRVCONTROL_H
#define MLSRVCONTROL_H

#include <stdint.h>

#include "mlsrv.h"

#if defined(MLSRV_STATIC)
#define MLSRVCONTROL_API
#elif defined(_WIN32)
#if defined(MLSRVCONTROL_BUILD)
#define MLSRVCONTROL_API __declspec(dllexport)
#else
#define MLSRVCONTROL_API __declspec(dllimport)
#endif
#else
#define MLSRVCONTROL_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mlsrvcontrol mlsrvcontrol;   /* TMLserverControl */

/* Events of TMLserverControl */
typedef void (*mlsrvcontrol_connected_cb)(void* ctx, int connected);
typedef void (*mlsrvcontrol_source_cb)   (void* ctx, uint8_t source, int position);
typedef void (*mlsrvcontrol_sound_cb)    (void* ctx);
typedef void (*mlsrvcontrol_warning_cb)  (void* ctx, int code, const char* text);
typedef void (*mlsrvcontrol_ThreadException_cb)(void* context, const char* message);

/* Admin with the start values of BeoIpcML (MLsrvRegistrySettingsRead defaults) on the settings of the caller
   (mlsrv_TMLserverSettings_Create, freed by the caller after mlsrvcontrol_Destroy); systemConfiguration 3 as default.
   Starts the box thread. */
MLSRVCONTROL_API mlsrvcontrol* mlsrvcontrol_Create(mlsrv_TMLserverSettings* settings, uint8_t systemConfiguration);
/* Use an admin the caller created with mlsrv_TMLserverAdmin_Create (not started yet). The caller keeps it and frees it
   with mlsrv_TMLserverAdmin_Destroy after mlsrvcontrol_Destroy. Starts the box thread. */
MLSRVCONTROL_API mlsrvcontrol* mlsrvcontrol_CreateFromAdmin(mlsrv_TMLserverAdmin* admin);
MLSRVCONTROL_API void mlsrvcontrol_Destroy(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_SetCallbacks(mlsrvcontrol* control, void* ctx, mlsrvcontrol_connected_cb connected,
                                                mlsrvcontrol_source_cb source, mlsrvcontrol_sound_cb sound,
                                                mlsrvcontrol_warning_cb warning);
/* Exception in the box thread (TMLserverControl.ThreadException): message (UTF-8). Arrives from the box thread; NULL
   removes the callback. */
MLSRVCONTROL_API void mlsrvcontrol_ThreadException(mlsrvcontrol* control, mlsrvcontrol_ThreadException_cb callback, void* context);
/* Message of the exception the last mlsrvcontrol_ function of this thread caught (string pattern of mlsrv.h: bytes
   including the terminating 0); -1: that call did not throw. Does not change it. */
MLSRVCONTROL_API int32_t mlsrvcontrol_LastError(char* buffer, int32_t size);
/* The low-level server (mlsrv.h). */
MLSRVCONTROL_API mlsrv_TMLserverAdmin* mlsrvcontrol_Admin(mlsrvcontrol* control);

/* Put fn(ctx) into the box queue; callable from any thread, returns at once. For calls of mlsrv.h on the admin. */
MLSRVCONTROL_API void mlsrvcontrol_Post(mlsrvcontrol* control, void (*fn)(void* ctx), void* ctx);
/* 1: the caller is not the box thread, so calls of mlsrv.h must go through mlsrvcontrol_Post. */
MLSRVCONTROL_API int  mlsrvcontrol_InvokeRequired(mlsrvcontrol* control);

/* Start the box thread and the server; 1 once the box is connected, 0 after timeoutMs. Blocks. */
MLSRVCONTROL_API int  mlsrvcontrol_Connect(mlsrvcontrol* control, int timeoutMs);
/* Stop the server (at most 400 ms as BeoIpcML) and close the box. Blocks. */
MLSRVCONTROL_API void mlsrvcontrol_Disconnect(mlsrvcontrol* control);
/* TMLserverControl.Dispose: Disconnect; without Connect only end the box thread. The object stays until
   mlsrvcontrol_Destroy (which calls it too). */
MLSRVCONTROL_API void mlsrvcontrol_Dispose(mlsrvcontrol* control);

/* Properties */
MLSRVCONTROL_API int     mlsrvcontrol_Connected(mlsrvcontrol* control);
MLSRVCONTROL_API uint8_t mlsrvcontrol_ActiveSource(mlsrvcontrol* control);   /* 0 = none */
MLSRVCONTROL_API uint8_t mlsrvcontrol_Position(mlsrvcontrol* control);       /* 0xFF = unknown */
MLSRVCONTROL_API int     mlsrvcontrol_Volume(mlsrvcontrol* control);
MLSRVCONTROL_API int     mlsrvcontrol_Bass(mlsrvcontrol* control);
MLSRVCONTROL_API int     mlsrvcontrol_Treble(mlsrvcontrol* control);
MLSRVCONTROL_API int     mlsrvcontrol_Balance(mlsrvcontrol* control);
MLSRVCONTROL_API int     mlsrvcontrol_Loudness(mlsrvcontrol* control);
MLSRVCONTROL_API int     mlsrvcontrol_Muted(mlsrvcontrol* control);
MLSRVCONTROL_API int     mlsrvcontrol_LocalSelected(mlsrvcontrol* control);

/* Commands */
MLSRVCONTROL_API int  mlsrvcontrol_Play(mlsrvcontrol* control, uint8_t source);   /* 0: source does not exist */
MLSRVCONTROL_API void mlsrvcontrol_Number(mlsrvcontrol* control, uint8_t number);
MLSRVCONTROL_API void mlsrvcontrol_Key(mlsrvcontrol* control, uint8_t key);
MLSRVCONTROL_API void mlsrvcontrol_Standby(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_AllStandby(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_Local(mlsrvcontrol* control, int on);
MLSRVCONTROL_API void mlsrvcontrol_VolumeUp(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_VolumeDown(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_BassUp(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_BassDown(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_TrebleUp(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_TrebleDown(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_BalanceLeft(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_BalanceRight(mlsrvcontrol* control);
MLSRVCONTROL_API void mlsrvcontrol_SetLoudness(mlsrvcontrol* control, int on);
MLSRVCONTROL_API void mlsrvcontrol_Mute(mlsrvcontrol* control);
/* Store the sound values as start values (TBOaudio.SaveDefaults). */
MLSRVCONTROL_API void mlsrvcontrol_SaveDefaults(mlsrvcontrol* control);

#ifdef __cplusplus
}
#endif

#endif
