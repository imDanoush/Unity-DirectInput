#pragma once
// Shared by the DLL's source files, which are split by responsibility. A name used by more than one file is
// declared here. The files: DiState (the shared state), CustomForcePlayback, Helpers, UnityPlugin, Logging, HiddenWindow,
// DeviceAccess (start / enumerate / create / poll), Effects (create / update / stop), Diagnostics, EnumCallbacks.
// The export names and the struct field order are the contract with
// DirectInputManager.cs. Renaming an export or reordering a field breaks Unity and the Explorer.
#include <algorithm>
#include <cstdio>
#include <limits>
#include <cstdlib>
#include "DirectInputForceFeedback.h"
#include "DirectInputHelpers.h"
#include <strsafe.h>
#include <dbt.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

extern LPDIRECTINPUT8 _DirectInput;
extern bool g_UnityInitialized;
extern std::string g_LastErrorMessage;
typedef std::string DeviceGUID;
extern std::vector<DeviceInfo> _DeviceInstances;
extern std::map<DeviceGUID, LPDIRECTINPUTDEVICE8> _ActiveDevices;
extern std::map<DeviceGUID, std::vector<DIEFFECTINFO>> _DeviceEnumeratedEffects;
extern std::map<DeviceGUID, std::vector<DIDEVICEOBJECTINSTANCE>> _DeviceFFBAxes;
extern std::map<DeviceGUID, std::map<Effects::Type, DIEFFECT>> _DeviceFFBEffectConfig;
extern std::map<DeviceGUID, std::map<Effects::Type, LPDIRECTINPUTEFFECT>> _DeviceFFBEffectControl;
extern std::vector<std::wstring> DEBUGDATA;
// Managed code enumerates from a thread-pool thread while the main thread polls; one lock serialises every
// export that touches DirectInput state. Recursive so a WM_DEVICECHANGE callback that re-enters the API on the window's thread cannot deadlock.
extern std::recursive_mutex g_apiLock;

// A device may enumerate GUID_CustomForce and still reject the download. The sample buffer is then played
// by a constant-force effect, which every force-feedback wheel implements. The wait is at least 1 ms:
// shortcut: sub-millisecond sample periods are stretched to 1 ms, replace when a device can play them itself.
struct CustomForcePlayback {
	std::atomic<bool> stop{ false };
	HANDLE stopEvent = nullptr;
	std::mutex mu;
	std::vector<LONG> samples;
	DWORD periodUs = 1000;
	LPDIRECTINPUTEFFECT effect = nullptr;
	DICONSTANTFORCE constant{};
	LONG lastSent = LONG_MIN;
	int currentIndex = -1;
	HRESULT nativeFailure = 0;
	std::thread thread;
	~CustomForcePlayback() {
		stop.store(true, std::memory_order_release);
		if (stopEvent) SetEvent(stopEvent);
		if (thread.joinable()) thread.join();
		if (stopEvent) CloseHandle(stopEvent);
	}
};
extern std::map<DeviceGUID, std::unique_ptr<CustomForcePlayback>> _CustomForcePlayback;
// The constant force's device-side dead-man. While graceUs > 0, each
// UpdateConstantForce gives the effect a duration of (the time since it started + graceUs), so the device itself ends the force when the
// updates stop (the caller killed or stalled); without an entry the effect stays INFINITE, as before. startUs 0 = start it at the next update.
struct ConstantDeadman { DWORD graceUs = 0; uint64_t startUs = 0, lastUpdateUs = 0; };
extern std::map<DeviceGUID, ConstantDeadman> _ConstantDeadman;
static const uint64_t kDeadmanRestartUs = 3600ull * 1000000ull; // a DWORD duration holds ~71 min of microseconds: restart each hour
inline bool DeadmanOn(const DeviceGUID& guid) { auto it = _ConstantDeadman.find(guid); return it != _ConstantDeadman.end() && it->second.graceUs > 0; }

// Were file-local in the one .cpp; each is defined in the file named.
uint64_t QpcMicroseconds();                                  // CustomForcePlayback.cpp
DWORD PlaybackPeriodUs(DWORD periodUs);                      // CustomForcePlayback.cpp
void StopCustomForcePlayback(const std::string& guid);       // CustomForcePlayback.cpp
HRESULT StartCustomForcePlayback(const std::string& GUIDString, LPDIRECTINPUTDEVICE8 device, DIEFFECT& effect, DICUSTOMFORCE* customForce, HRESULT nativeHr); // CustomForcePlayback.cpp
void SetLastErrorMessage(const char* message);               // Logging.cpp
HWND EnsureHiddenWindow();                                   // HiddenWindow.cpp
void DestroyHiddenWindow();                                  // HiddenWindow.cpp
extern std::set<DeviceGUID> _LostDevices;                    // DeviceAccess.cpp
HRESULT ReacquireDeviceAndEffects(const std::string& GUIDString); // DeviceAccess.cpp
