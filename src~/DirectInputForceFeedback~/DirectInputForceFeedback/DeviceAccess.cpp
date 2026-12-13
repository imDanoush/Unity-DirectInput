#include "pch.h"
#include "DiInternal.h"

// Devices whose last Acquire failed: a loss that lasts is logged once per transition, not every frame.
std::set<DeviceGUID> _LostDevices;
// Returns the Acquire failure, else the first failed effect restart, so an effect that stayed off is not reported as S_OK.
HRESULT ReacquireDeviceAndEffects(const std::string& GUIDString) {
	if (!_ActiveDevices.contains(GUIDString)) {
		return E_FAIL;
	}
	HRESULT hr = _ActiveDevices[GUIDString]->Acquire();
	if (FAILED(hr)) {
		if (_LostDevices.insert(GUIDString).second) {
			LogMessage("ReacquireDeviceAndEffects: Failed to reacquire device %s: 0x%08X (logged again only after it recovers)", GUIDString.c_str(), hr);
		}
		return hr;
	}
	_LostDevices.erase(GUIDString);
	if (hr == DI_NOEFFECT) {
		return S_OK; // already acquired: nothing was unloaded, and Start would rewind effects that are running
	}
	HRESULT hrFirstStartFailure = S_OK;
	if (_DeviceFFBEffectControl.contains(GUIDString)) {
		for (auto& [effectType, effectControl] : _DeviceFFBEffectControl[GUIDString]) {
			// A finite effect (the ramp) is not replayed: restarting a finished one-shot would surprise the user.
			if (effectControl && (_DeviceFFBEffectConfig[GUIDString][effectType].dwDuration == INFINITE ||
				(effectType == Effects::Type::ConstantForce && DeadmanOn(GUIDString)))) {
				// Effects are unloaded when acquisition is lost; Start downloads and restarts them.
				if (effectType == Effects::Type::CustomForce) {
					if (auto playback = _CustomForcePlayback.find(GUIDString); playback != _CustomForcePlayback.end()) {
						std::lock_guard<std::mutex> lock(playback->second->mu);
						playback->second->lastSent = LONG_MIN; // Start restored magnitude 0; the next tick resends the current sample
					}
				}
				if (effectType == Effects::Type::ConstantForce && DeadmanOn(GUIDString)) {
					_ConstantDeadman[GUIDString].startUs = 0; // the next update restarts it with the grace (Start would play the old duration)
					continue;
				}
				HRESULT hrStart = effectControl->Start(1, 0);
				if (FAILED(hrStart)) {
					LogMessage("ReacquireDeviceAndEffects: Failed to restart effect %d: 0x%08X", static_cast<int>(effectType), hrStart);
					if (SUCCEEDED(hrFirstStartFailure)) hrFirstStartFailure = hrStart;
				}
			}
		}
	}
	if (SUCCEEDED(hrFirstStartFailure)) {
		LogMessage("ReacquireDeviceAndEffects: Device and effects reacquired successfully");
	}
	return hrFirstStartFailure;
}
// Shared by GetDeviceState/GetDeviceStateRaw. Polled devices only refresh on Poll; the others return DI_NOEFFECT,
// and a lost device also fails GetDeviceState, so Poll's result is not checked.
static HRESULT ReadDeviceState(const char* caller, const std::string& GUIDString, DIJOYSTATE2& state) {
	LPDIRECTINPUTDEVICE8 device = _ActiveDevices[GUIDString];
	device->Poll();
	HRESULT hr = device->GetDeviceState(sizeof(DIJOYSTATE2), &state);
	if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
		// Restarts the effects the loss unloaded. A failed restart is logged there and must not cost this input frame.
		HRESULT hrReacquire = ReacquireDeviceAndEffects(GUIDString);
		device->Poll();
		hr = device->GetDeviceState(sizeof(DIJOYSTATE2), &state);
		if (FAILED(hr) && _LostDevices.contains(GUIDString)) { // Acquire failed; a failed restart alone falls through to the read error
			SetLastErrorMessage("Failed to reacquire device"); // logged once per loss by ReacquireDeviceAndEffects
			return hrReacquire;
		}
	}
	if (FAILED(hr)) {
		LogMessage("%s: Failed to get device state: 0x%08X", caller, hr);
		SetLastErrorMessage("Failed to get device state");
	}
	return hr;
}

DIRECTINPUTFORCEFEEDBACK_API HRESULT StartDirectInput() {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	if (_DirectInput != nullptr) {
		LogMessage("DirectInput already initialized");
		return S_OK;
	}
	HRESULT hr = DirectInput8Create(
		GetModuleHandle(NULL),
		DIRECTINPUT_VERSION,
		IID_IDirectInput8,
		(void**)&_DirectInput,
		NULL
	);
	if (FAILED(hr)) {
		LogMessage("Failed to initialize DirectInput: 0x%08X", hr);
		SetLastErrorMessage("Failed to initialize DirectInput");
		return hr;
	}
	LogMessage("DirectInput initialized successfully");
	return S_OK;
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT StopDirectInput() {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	HRESULT hr = S_OK;
	if (_DirectInput == nullptr) {
		LogMessage("StopDirectInput: DirectInput already stopped");
		DestroyHiddenWindow(); // SetDeviceChangeCallback may have created it without DirectInput running
		return S_OK;
	}
	for (const auto& [GUIDString, Device] : _ActiveDevices) {
		hr = StopAllFFBEffects(GUIDString.c_str());
		if (FAILED(hr)) {
			LogMessage("StopDirectInput: Failed to stop FFB effects for device %s: 0x%08X",
				GUIDString.c_str(), hr);
		}
		hr = Device->Unacquire();
		if (FAILED(hr)) {
			LogMessage("StopDirectInput: Failed to unacquire device %s: 0x%08X",
				GUIDString.c_str(), hr);
		}
		Device->Release();
	}
	for (auto& device : _DeviceInstances) {
		SafeStrFree(device.guidInstance);
		SafeStrFree(device.guidProduct);
		SafeStrFree(device.instanceName);
		SafeStrFree(device.productName);
	}
	_DeviceInstances.clear();
	_ActiveDevices.clear();
	_DeviceEnumeratedEffects.clear();
	_DeviceFFBAxes.clear();
	_DeviceFFBEffectConfig.clear();
	_DeviceFFBEffectControl.clear();
	_CustomForcePlayback.clear();
	_LostDevices.clear();
	DestroyHiddenWindow(); // after every device released: the window must outlive the acquisitions
	if (_DirectInput) {
		_DirectInput->Release();
		_DirectInput = nullptr;
	}
	LogMessage("StopDirectInput: DirectInput stopped successfully");
	return S_OK;
}
DIRECTINPUTFORCEFEEDBACK_API DeviceInfo* EnumerateDevices(int& deviceCount) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		HRESULT hr = E_FAIL;
		deviceCount = 0;
		if (_DirectInput == nullptr) {
			LogMessage("EnumerateDevices: DirectInput not initialized");
			SetLastErrorMessage("DirectInput not initialized");
			deviceCount = -1;
			return nullptr;
		}
		for (auto& device : _DeviceInstances) {
			SafeStrFree(device.guidInstance);
			SafeStrFree(device.guidProduct);
			SafeStrFree(device.instanceName);
			SafeStrFree(device.productName);
		}
		_DeviceInstances.clear();
		hr = _DirectInput->EnumDevices(
			DI8DEVCLASS_GAMECTRL,
			_EnumDevicesCallback,
			NULL,
			DIEDFL_ATTACHEDONLY
		);
		if (FAILED(hr)) {
			LogMessage("EnumerateDevices: Failed to enumerate devices: 0x%08X", hr);
			SetLastErrorMessage("Failed to enumerate devices");
			deviceCount = -1;
			return nullptr;
		}
		// shortcut: a second full pass under g_apiLock just for FFBCapable; guidFFDriver != GUID_NULL in the first pass is
		// the same filter under Wine, switch once one FFB wheel and one non-FFB device confirm it on Windows.
		hr = _DirectInput->EnumDevices(
			DI8DEVCLASS_GAMECTRL,
			_EnumDevicesCallbackFFB,
			NULL,
			DIEDFL_ATTACHEDONLY | DIEDFL_FORCEFEEDBACK
		);
		if (FAILED(hr)) {
			// Not fatal: returning no devices here would make the managed rescan detach every attached device.
			LogMessage("EnumerateDevices: Failed to enumerate FFB devices, FFBCapable may be false: 0x%08X", hr);
			SetLastErrorMessage("Failed to enumerate FFB devices");
		}
		if (!_DeviceInstances.empty()) {
			deviceCount = static_cast<int>(_DeviceInstances.size());
			LogMessage("EnumerateDevices: Found %d devices", deviceCount);
			return &_DeviceInstances[0];
		}
		else {
			LogMessage("EnumerateDevices: No devices found");
			return nullptr;
		}
	}
	catch (const std::exception& e) {
		LogMessage("EnumerateDevices: Exception: %s", e.what());
		SetLastErrorMessage(e.what());
		deviceCount = -1;
		return nullptr;
	}
	catch (...) {
		LogMessage("EnumerateDevices: Unknown exception");
		SetLastErrorMessage("Unknown exception in EnumerateDevices");
		deviceCount = -1;
		return nullptr;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT CreateDevice(LPCSTR guidInstance) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		HRESULT hr = E_FAIL;
		if (!g_UnityInitialized) {
			LogMessage("CreateDevice: Unity not initialized");
			SetLastErrorMessage("Unity not initialized");
			return DIERR_UNITYNOTINITIALIZED;
		}
		if (_DirectInput == nullptr) {
			LogMessage("CreateDevice: DirectInput not initialized");
			SetLastErrorMessage("DirectInput not initialized");
			return DIERR_NOTINITIALIZED;
		}
		if (!guidInstance) {
			LogMessage("CreateDevice: Invalid GUID (null)");
			SetLastErrorMessage("Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("CreateDevice: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		DestroyDeviceIfExists(guidInstance);
		std::string GUIDString(guidInstance);
		LogMessage("CreateDevice: Creating device with GUID: %s", GUIDString.c_str());
		LPDIRECTINPUTDEVICE8 DIDevice = nullptr;
		hr = _DirectInput->CreateDevice(LPCSTRGUIDtoGUID(guidInstance), &DIDevice, NULL);
		if (FAILED(hr)) {
			LogMessage("CreateDevice: Failed to create device: 0x%08X", hr);
			SetLastErrorMessage("Failed to create device");
			return hr;
		}
		hr = DIDevice->SetDataFormat(&c_dfDIJoystick2);
		if (FAILED(hr)) {
			LogMessage("CreateDevice: Failed to set data format: 0x%08X", hr);
			DIDevice->Release();
			SetLastErrorMessage("Failed to set data format");
			return hr;
		}
		// The cooperative-level window must be a top-level window of this process (the foreground window
		// can belong to another process) and must stay alive while the device is acquired.
		HWND hWnd = EnsureHiddenWindow();
		if (!hWnd) {
			LogMessage("CreateDevice: Failed to create the hidden window");
			DIDevice->Release();
			SetLastErrorMessage("Failed to create window handle");
			return DIERR_NOWINDOWHANDLE;
		}
		hr = DIDevice->SetCooperativeLevel(hWnd, DISCL_EXCLUSIVE | DISCL_BACKGROUND);
		if (FAILED(hr)) {
			LogMessage("CreateDevice: Failed to set cooperative level: 0x%08X", hr);
			DIDevice->Release();
			SetLastErrorMessage("Failed to set cooperative level");
			return hr;
		}
		hr = DIDevice->Acquire();
		if (FAILED(hr)) {
			LogMessage("CreateDevice: Failed to acquire device: 0x%08X", hr);
			DIDevice->Release();
			SetLastErrorMessage("Failed to acquire device");
			return hr;
		}
		_ActiveDevices[GUIDString] = DIDevice;
		LogMessage("CreateDevice: Device created and acquired successfully");
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("CreateDevice: Exception: %s", e.what());
		SetLastErrorMessage(e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("CreateDevice: Unknown exception");
		SetLastErrorMessage("Unknown exception in CreateDevice");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT DestroyDevice(LPCSTR guidInstance) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("DestroyDevice: Invalid GUID (null)");
			SetLastErrorMessage("Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("DestroyDevice: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		LogMessage("DestroyDevice: Destroying device with GUID: %s", GUIDString.c_str());
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("DestroyDevice: Device not found");
			SetLastErrorMessage("Device not found");
			return E_FAIL;
		}
		HRESULT hr = StopAllFFBEffects(guidInstance);
		if (FAILED(hr)) {
			LogMessage("DestroyDevice: Failed to stop FFB effects: 0x%08X", hr);
		}
		LPDIRECTINPUTDEVICE8 device = _ActiveDevices[GUIDString];
		hr = device->Unacquire();
		if (FAILED(hr)) {
			LogMessage("DestroyDevice: Failed to unacquire device: 0x%08X", hr);
		}
		device->Release();
		StopCustomForcePlayback(GUIDString);
		_ActiveDevices.erase(GUIDString);
		_ConstantDeadman.erase(GUIDString);
		_DeviceFFBAxes.erase(GUIDString);
		_DeviceEnumeratedEffects.erase(GUIDString);
		_LostDevices.erase(GUIDString);
		LogMessage("DestroyDevice: Device destroyed successfully");
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("DestroyDevice: Exception: %s", e.what());
		SetLastErrorMessage(e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("DestroyDevice: Unknown exception");
		SetLastErrorMessage("Unknown exception in DestroyDevice");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT GetDeviceState(LPCSTR guidInstance, FlatJoyState2& deviceState) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("GetDeviceState: Invalid GUID (null)");
			SetLastErrorMessage("Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("GetDeviceState: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("GetDeviceState: Device not found");
			SetLastErrorMessage("Device not found");
			return E_FAIL;
		}
		DIJOYSTATE2 DeviceStateRaw = {};
		HRESULT hr = ReadDeviceState("GetDeviceState", GUIDString, DeviceStateRaw);
		if (FAILED(hr)) {
			return hr;
		}
		deviceState = FlattenDIJOYSTATE2(DeviceStateRaw);
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("GetDeviceState: Exception: %s", e.what());
		SetLastErrorMessage(e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("GetDeviceState: Unknown exception");
		SetLastErrorMessage("Unknown exception in GetDeviceState");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT GetDeviceStateRaw(LPCSTR guidInstance, DIJOYSTATE2& deviceState) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("GetDeviceStateRaw: Invalid GUID (null)");
			SetLastErrorMessage("Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("GetDeviceStateRaw: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("GetDeviceStateRaw: Device not found");
			SetLastErrorMessage("Device not found");
			return E_FAIL;
		}
		HRESULT hr = ReadDeviceState("GetDeviceStateRaw", GUIDString, deviceState);
		if (FAILED(hr)) {
			return hr;
		}
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("GetDeviceStateRaw: Exception: %s", e.what());
		SetLastErrorMessage(e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("GetDeviceStateRaw: Unknown exception");
		SetLastErrorMessage("Unknown exception in GetDeviceStateRaw");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT GetDeviceCapabilities(LPCSTR guidInstance, DIDEVCAPS& deviceCapabilitiesOut) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("GetDeviceCapabilities: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("GetDeviceCapabilities: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("GetDeviceCapabilities: Device not found");
			return E_FAIL;
		}
		DIDEVCAPS DeviceCapabilities = {};
		DeviceCapabilities.dwSize = sizeof(DIDEVCAPS);
		HRESULT hr = _ActiveDevices[GUIDString]->GetCapabilities(&DeviceCapabilities);
		if (FAILED(hr)) {
			LogMessage("GetDeviceCapabilities: Failed to get capabilities: 0x%08X", hr);
			return hr;
		}
		deviceCapabilitiesOut = DeviceCapabilities;
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("GetDeviceCapabilities: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("GetDeviceCapabilities: Unknown exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT SetAutocenter(LPCSTR guidInstance, bool AutocenterState) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("SetAutocenter: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("SetAutocenter: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("SetAutocenter: Device not found");
			return E_FAIL;
		}
		DIPROPDWORD DIPropAutoCenter = {};
		DIPropAutoCenter.diph.dwSize = sizeof(DIPropAutoCenter);
		DIPropAutoCenter.diph.dwHeaderSize = sizeof(DIPROPHEADER);
		DIPropAutoCenter.diph.dwObj = 0;
		DIPropAutoCenter.diph.dwHow = DIPH_DEVICE;
		DIPropAutoCenter.dwData = AutocenterState ? DIPROPAUTOCENTER_ON : DIPROPAUTOCENTER_OFF;
		// Properties other than FF gain can only be changed while the device is not acquired.
		LPDIRECTINPUTDEVICE8 device = _ActiveDevices[GUIDString];
		device->Unacquire();
		HRESULT hr = device->SetProperty(DIPROP_AUTOCENTER, &DIPropAutoCenter.diph);
		HRESULT hrReacquire = ReacquireDeviceAndEffects(GUIDString);
		if (FAILED(hr)) {
			LogMessage("SetAutocenter: Failed to set autocenter: 0x%08X", hr);
			return hr;
		}
		if (FAILED(hrReacquire)) {
			LogMessage("SetAutocenter: Autocenter set but reacquire failed: 0x%08X", hrReacquire);
			return hrReacquire;
		}
		LogMessage("SetAutocenter: Autocenter set to %s", AutocenterState ? "ON" : "OFF");
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("SetAutocenter: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("SetAutocenter: Unknown exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT GetActiveDevices(int* count, const char*** outStrings) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!count || !outStrings) {
			LogMessage("GetActiveDevices: Invalid output parameters");
			return E_POINTER;
		}
		*count = 0;
		*outStrings = nullptr;
		if (_ActiveDevices.empty()) {
			LogMessage("GetActiveDevices: No active devices");
			return S_OK;
		}
		std::vector<std::string> deviceStrings;
		for (const auto& [GUIDString, Device] : _ActiveDevices) {
			deviceStrings.push_back(GUIDString);
		}
		*count = static_cast<int>(deviceStrings.size());
		const char** result = new (std::nothrow) const char* [*count];
		if (!result) {
			LogMessage("GetActiveDevices: Memory allocation failed for string array");
			*count = 0;
			return E_OUTOFMEMORY;
		}
		for (int i = 0; i < *count; i++) {
			result[i] = nullptr;
		}
		for (int i = 0; i < *count; i++) {
			result[i] = SafeStrDup(deviceStrings[i].c_str());
			if (!result[i]) {
				for (int j = 0; j < i; j++) {
					SafeStrFree(const_cast<char*>(result[j]));
				}
				delete[] result;
				*count = 0;
				*outStrings = nullptr;
				LogMessage("GetActiveDevices: Memory allocation failed for string %d", i);
				return E_OUTOFMEMORY;
			}
		}
		*outStrings = result;
		LogMessage("GetActiveDevices: Successfully returned %d devices", *count);
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("GetActiveDevices: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("GetActiveDevices: Unknown exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT EnumerateFFBEffects(LPCSTR guidInstance, int* count, const char*** outStrings) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		*count = 0;
		*outStrings = nullptr;
		if (!guidInstance) {
			LogMessage("EnumerateFFBEffects: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("EnumerateFFBEffects: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("EnumerateFFBEffects: Device not found");
			return E_FAIL;
		}
		_DeviceEnumeratedEffects[GUIDString].clear();
		HRESULT hr = _ActiveDevices[GUIDString]->EnumEffects(&_EnumFFBEffectsCallback, &GUIDString, DIEFT_ALL);
		if (FAILED(hr)) {
			LogMessage("EnumerateFFBEffects: Failed to enumerate effects: 0x%08X", hr);
			return hr;
		}
		std::vector<std::wstring> effectData;
		for (const auto& Effect : _DeviceEnumeratedEffects[GUIDString]) {
			effectData.push_back(Effect.tszName);
		}
		*count = static_cast<int>(effectData.size());
		if (*count == 0) {
			LogMessage("EnumerateFFBEffects: No effects found");
			return S_OK;
		}
		const char** result = new (std::nothrow) const char* [*count];
		if (!result) {
			LogMessage("EnumerateFFBEffects: Memory allocation failed for string array");
			*count = 0;
			return E_OUTOFMEMORY;
		}
		for (int i = 0; i < *count; i++) {
			result[i] = nullptr;
		}
		for (int i = 0; i < *count; ++i) {
			std::string utf8Str = wstring_to_string(effectData[i]);
			result[i] = SafeStrDup(utf8Str.c_str());
			if (!result[i]) {
				for (int j = 0; j < i; ++j)
					SafeStrFree(const_cast<char*>(result[j]));
				delete[] result;
				*count = 0;
				*outStrings = nullptr;
				LogMessage("EnumerateFFBEffects: Memory allocation failed");
				return E_OUTOFMEMORY;
			}
		}
		*outStrings = result;
		LogMessage("EnumerateFFBEffects: Found %d effects", *count);
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("EnumerateFFBEffects: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("EnumerateFFBEffects: Unknown exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT EnumerateFFBAxes(LPCSTR guidInstance, int* count, const char*** outStrings) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		*count = 0;
		*outStrings = nullptr;
		if (!guidInstance) {
			LogMessage("EnumerateFFBAxes: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("EnumerateFFBAxes: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("EnumerateFFBAxes: Device not found");
			return E_FAIL;
		}
		_DeviceFFBAxes[GUIDString].clear();
		HRESULT hr = _ActiveDevices[GUIDString]->EnumObjects(&_EnumFFBAxisCallback, &GUIDString, DIDFT_ALL);
		if (FAILED(hr)) {
			LogMessage("EnumerateFFBAxes: Failed to enumerate axes: 0x%08X", hr);
			_DeviceFFBAxes.erase(GUIDString);
			return hr;
		}
		std::vector<std::wstring> axesData;
		axesData.push_back(L"FFB Axes: " + std::to_wstring(_DeviceFFBAxes[GUIDString].size()));
		for (const auto& ObjectInst : _DeviceFFBAxes[GUIDString]) {
			wchar_t szGUID[64] = { 0 };
			(void)StringFromGUID2(ObjectInst.guidType, szGUID, 64);
			std::wstring guidType(szGUID);
			axesData.push_back(ObjectInst.tszName);
			axesData.push_back(L"dwSize: " + std::to_wstring(ObjectInst.dwSize));
			axesData.push_back(L"guidType: " + guidType);
		}
		*count = static_cast<int>(axesData.size());
		if (*count == 0) {
			LogMessage("EnumerateFFBAxes: No axes found");
			return S_OK;
		}
		const char** result = new (std::nothrow) const char* [*count];
		if (!result) {
			LogMessage("EnumerateFFBAxes: Memory allocation failed for string array");
			*count = 0;
			return E_OUTOFMEMORY;
		}
		for (int i = 0; i < *count; i++) {
			result[i] = nullptr;
		}
		for (int i = 0; i < *count; ++i) {
			std::string utf8Str = wstring_to_string(axesData[i]);
			result[i] = SafeStrDup(utf8Str.c_str());
			if (!result[i]) {
				for (int j = 0; j < i; ++j)
					SafeStrFree(const_cast<char*>(result[j]));
				delete[] result;
				*count = 0;
				*outStrings = nullptr;
				LogMessage("EnumerateFFBAxes: Memory allocation failed");
				return E_OUTOFMEMORY;
			}
		}
		*outStrings = result;
		LogMessage("EnumerateFFBAxes: Found %d axes entries", *count);
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("EnumerateFFBAxes: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("EnumerateFFBAxes: Unknown exception");
		return E_FAIL;
	}
}
// The actuator axes as numbers: EnumerateFFBAxes gives display text only.
// The slot comes from the object's axis TYPE, as CreateFFBEffect does: DIDEVICEOBJECTINSTANCE.dwOfs is the offset in the device's native
// format, not in DIJOYSTATE2 (a Fanatec CSL DD reports its "Wheel Axis", GUID_XAxis, at dwOfs 16). AxisTypeToDIJOFS turns an unknown
// type into X; here an unknown type is 0xFFFFFFFF (no DIJOYSTATE2 slot), so nobody guesses an axis.
static bool HasJoystate2Slot(const GUID& t) {
	return t == GUID_XAxis || t == GUID_YAxis || t == GUID_ZAxis || t == GUID_RxAxis || t == GUID_RyAxis || t == GUID_RzAxis || t == GUID_Slider;
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT GetFFBAxes(LPCSTR guidInstance, DWORD* offsets, DWORD* maxForce, int capacity, int* count) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!count || capacity < 0 || (capacity > 0 && (!offsets || !maxForce))) return E_POINTER;
		*count = 0;
		if (!guidInstance || !IsValidGUIDString(guidInstance)) {
			LogMessage("GetFFBAxes: Invalid GUID");
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("GetFFBAxes: Device not found");
			return E_FAIL;
		}
		_DeviceFFBAxes[GUIDString].clear();
		HRESULT hr = _ActiveDevices[GUIDString]->EnumObjects(&_EnumFFBAxisCallback, &GUIDString, DIDFT_ALL);
		if (FAILED(hr)) {
			LogMessage("GetFFBAxes: Failed to enumerate axes: 0x%08X", hr);
			_DeviceFFBAxes.erase(GUIDString);
			return hr;
		}
		const auto& axes = _DeviceFFBAxes[GUIDString];
		*count = static_cast<int>(axes.size());
		for (int i = 0; i < *count && i < capacity; i++) {
			offsets[i] = HasJoystate2Slot(axes[i].guidType) ? AxisTypeToDIJOFS(axes[i].guidType) : 0xFFFFFFFFu;
			maxForce[i] = axes[i].dwFFMaxForce;  // newtons at the hand; 0 = the device does not say
		}
		return S_OK;
	}
	catch (...) {
		LogMessage("GetFFBAxes: exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API void FreeStringArray(const char** strings, int count) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	if (!strings) {
		LogMessage("FreeStringArray: Null pointer provided");
		return;
	}
	if (count <= 0) {
		LogMessage("FreeStringArray: Invalid count: %d", count);
		delete[] strings;
		return;
	}
	for (int i = 0; i < count; i++) {
		if (strings[i]) {
			SafeStrFree(const_cast<char*>(strings[i]));
		}
	}
	delete[] strings;
	LogMessage("FreeStringArray: Successfully freed %d strings", count);
}
