/*
 * mlsrv.h - C interface of MLsrv.Native (Master Link server of the B&O BeoPort, rebuild of the ML units of BeoIpcML).
 *
 * One function per method the BeoIpc layer of the original BeoIpcML calls in the ML units; classes are opaque handles.
 * Every call is posted to the box thread and returns at once. Callbacks arrive from the box thread.
 * Strings are UTF-8. int parameters named like a flag are 0 = false, otherwise true.
 *
 * Order: mlsrv_Create, mlsrv_SettingWrite / mlsrv_SetCallbacks, mlsrv_Start ... mlsrv_Stop, wait about 400 ms,
 * mlsrv_Destroy. Handles of devices stay valid until mlsrv_Destroy. A NULL device handle is ignored.
 */
#ifndef MLSRV_H
#define MLSRV_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mlsrv_admin    mlsrv_admin;     /* TMLserverAdmin   */
typedef struct mlsrv_device   mlsrv_device;    /* TMLgenericDevice */
typedef struct mlsrv_pcdevice mlsrv_pcdevice;  /* TPCgenericDevice */

/* Events (rebuild-specific: replace the Delphi events) */
typedef void (*mlsrv_connected_cb)(void* ctx, int connected);
typedef void (*mlsrv_source_cb)   (void* ctx, uint8_t source);
typedef void (*mlsrv_sound_cb)    (void* ctx);
typedef void (*mlsrv_warning_cb)  (void* ctx, int code, const char* text);
typedef void (*mlsrv_telegram_cb) (void* ctx, const char* direction, const uint8_t* data, int length);

/* TMLserverAdmin */
mlsrv_admin* mlsrv_Create(int debug, int debugAll, int useUsb, int useGrayBox, uint16_t delayInitialise,
                          uint8_t lastLegalAdr, int localTvAvailable, int forceType2, uint8_t systemConfiguration,
                          uint8_t internetSwitch, uint8_t optionsProgramming, int disablePcNavigator, int fKeyBox);
void mlsrv_Destroy(mlsrv_admin* admin);
void mlsrv_Start(mlsrv_admin* admin);
void mlsrv_Stop(mlsrv_admin* admin);
void mlsrv_SetCompatabilityEnabled(mlsrv_admin* admin, int value);
void mlsrv_PokeReceiveTGIR(mlsrv_admin* admin, const char* hex);   /* "XX XX XX XX" */
void mlsrv_PokeReceiveTGML(mlsrv_admin* admin, const char* hex);
/* Rebuild-specific, instead of the Registry; before mlsrv_Start. key e.g. "SOFTWARE\\Bang & Olufsen\\BeoLink PC",
   name e.g. "DefaultVolume". */
void mlsrv_SettingWrite(mlsrv_admin* admin, const char* key, const char* name, int value);
void mlsrv_SetCallbacks(mlsrv_admin* admin, void* ctx, mlsrv_connected_cb connected, mlsrv_source_cb source,
                        mlsrv_sound_cb sound, mlsrv_warning_cb warning, mlsrv_telegram_cb telegram);

/* THWpostOffice */
int  mlsrv_Connected(mlsrv_admin* admin);
int  mlsrv_Initialised(mlsrv_admin* admin);
void mlsrv_TransmitMLasText(mlsrv_admin* admin, const char* hex);

/* TMLsystem, TStandby, TMasterExist */
int  mlsrv_IsConf1or6WithoutOptionsProgramming(mlsrv_admin* admin);
void mlsrv_AllStandby(mlsrv_admin* admin);
void mlsrv_SendProductInfo(mlsrv_admin* admin);

/* TMLcentralSources */
mlsrv_device* mlsrv_FindBySource(mlsrv_admin* admin, uint8_t source);   /* NULL: not in this SystemConfiguration */
uint8_t mlsrv_GetActiveSource(mlsrv_admin* admin);
uint8_t mlsrv_GetActivator(mlsrv_admin* admin);
void    mlsrv_ListenIn(mlsrv_admin* admin, uint8_t activator);

/* TMLgenericDevice */
int     mlsrv_Active(mlsrv_device* device);
void    mlsrv_Activate(mlsrv_device* device, uint8_t activator);
void    mlsrv_HardStandby(mlsrv_device* device, uint8_t p3, uint8_t p4, uint8_t p5);
void    mlsrv_SendKey(mlsrv_device* device, uint8_t key);
void    mlsrv_SendNumber(mlsrv_device* device, uint8_t n);
void    mlsrv_Play(mlsrv_device* device);
void    mlsrv_Stop_(mlsrv_device* device);   /* TMLgenericDevice.Stop */
void    mlsrv_Wind(mlsrv_device* device);
void    mlsrv_Rewind(mlsrv_device* device);
void    mlsrv_StepUp(mlsrv_device* device);
void    mlsrv_StepDown(mlsrv_device* device);
uint8_t mlsrv_GetLinkBits(mlsrv_device* device);
void    mlsrv_SetType12(mlsrv_device* device, uint8_t mode);
uint8_t mlsrv_StatusPosition(mlsrv_device* device);

/* TPCgenericDevice */
mlsrv_pcdevice* mlsrv_PcDevice(mlsrv_admin* admin, const char* name);   /* TPCsources.FindByName; NULL: not found */
int  mlsrv_LocallySelected(mlsrv_pcdevice* device);
void mlsrv_ActivateLocallySelected(mlsrv_pcdevice* device, uint8_t activator);
void mlsrv_DeactivateLocallySelected(mlsrv_pcdevice* device, int byStandby);
void mlsrv_SetDistributingKeepActivator(mlsrv_pcdevice* device, int value);
void mlsrv_SetPosition(mlsrv_pcdevice* device, uint8_t position);
void mlsrv_SetDisplayText(mlsrv_pcdevice* device, const char* text);
void mlsrv_SendStaticText(mlsrv_pcdevice* device, const uint8_t* header, int headerLength, const char* text);
void mlsrv_SendNavigatorStatus(mlsrv_pcdevice* device);
void mlsrv_SetSpeakerMode(mlsrv_pcdevice* device, uint8_t mode);

/* TBOaudio */
void mlsrv_VolumeUp(mlsrv_admin* admin);
void mlsrv_VolumeDn(mlsrv_admin* admin);
void mlsrv_VolumeChange(mlsrv_admin* admin, uint8_t value);
void mlsrv_BalanceChange(mlsrv_admin* admin, uint8_t value);
void mlsrv_BassChange(mlsrv_admin* admin, uint8_t value);
void mlsrv_TrebleChange(mlsrv_admin* admin, uint8_t value);
void mlsrv_LoudnessChange(mlsrv_admin* admin, int on);
void mlsrv_SetSound(mlsrv_admin* admin, int volume, int balance, int bass, int treble, int loudness);
void mlsrv_SetSoundSwSource(mlsrv_admin* admin, uint8_t source);
void mlsrv_SetSpeakerMute(mlsrv_admin* admin, int mute);
void mlsrv_SetSpeakerMuteNotify(mlsrv_admin* admin, int mute);
void mlsrv_SetHeadphoneMute(mlsrv_admin* admin, int mute);
void mlsrv_SetPowerLinkPower(mlsrv_admin* admin, int on);
void mlsrv_VideoSourceSelected(mlsrv_admin* admin);
int  mlsrv_Volume(mlsrv_admin* admin);
int  mlsrv_Balance(mlsrv_admin* admin);
int  mlsrv_Bass(mlsrv_admin* admin);
int  mlsrv_Treble(mlsrv_admin* admin);
int  mlsrv_Loudness(mlsrv_admin* admin);
int  mlsrv_SpeakerMute(mlsrv_admin* admin);

#ifdef __cplusplus
}
#endif

#endif
