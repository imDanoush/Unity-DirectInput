#include "pch.h"
#include "DiInternal.h"
// The DLL's shared state.

LPDIRECTINPUT8 _DirectInput = nullptr;
bool g_UnityInitialized = false;
std::string g_LastErrorMessage;
std::vector<DeviceInfo> _DeviceInstances;
std::map<DeviceGUID, LPDIRECTINPUTDEVICE8> _ActiveDevices;
std::map<DeviceGUID, std::vector<DIEFFECTINFO>> _DeviceEnumeratedEffects;
std::map<DeviceGUID, std::vector<DIDEVICEOBJECTINSTANCE>> _DeviceFFBAxes;
std::map<DeviceGUID, std::map<Effects::Type, DIEFFECT>> _DeviceFFBEffectConfig;
std::map<DeviceGUID, std::map<Effects::Type, LPDIRECTINPUTEFFECT>> _DeviceFFBEffectControl;
DeviceChangeCallback g_deviceCallback = nullptr;
std::vector<std::wstring> DEBUGDATA;
std::recursive_mutex g_apiLock;
std::map<DeviceGUID, std::unique_ptr<CustomForcePlayback>> _CustomForcePlayback;
std::map<DeviceGUID, ConstantDeadman> _ConstantDeadman;
