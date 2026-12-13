#include "pch.h"
#include "DiInternal.h"

DIRECTINPUTFORCEFEEDBACK_API void SetDeviceChangeCallback(DeviceChangeCallback CB) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	g_deviceCallback = CB;
	if (CB) {
		EnsureHiddenWindow(); // notifications must flow before any device is attached
	}
	LogMessage("SetDeviceChangeCallback: Callback %s", CB ? "set" : "cleared");
}
DIRECTINPUTFORCEFEEDBACK_API bool IsUnityInitialized() {
	return g_UnityInitialized;
}
DIRECTINPUTFORCEFEEDBACK_API bool IsDirectInputInitialized() {
	return _DirectInput != nullptr;
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT GetDILastError(char* buffer, int bufferSize) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	if (!buffer) {
		LogMessage("GetDILastError: Buffer pointer is null");
		return E_INVALIDARG;
	}
	if (bufferSize <= 0) {
		LogMessage("GetDILastError: Invalid buffer size (%d)", bufferSize);
		return E_INVALIDARG;
	}
	memset(buffer, 0, bufferSize);
	if (g_LastErrorMessage.empty()) {
		const char* defaultMsg = "No error";
		size_t defaultLen = strlen(defaultMsg);
		if (defaultLen >= (size_t)bufferSize) {
			strncpy_s(buffer, bufferSize, defaultMsg, bufferSize - 1);
			buffer[bufferSize - 1] = '\0';
		}
		else {
			strcpy_s(buffer, bufferSize, defaultMsg);
		}
	}
	else {
		size_t msgLen = g_LastErrorMessage.length();
		if (msgLen >= (size_t)bufferSize) {
			strncpy_s(buffer, bufferSize, g_LastErrorMessage.c_str(), bufferSize - 1);
			buffer[bufferSize - 1] = '\0';
			LogMessage("GetDILastError: Error message truncated (%zu bytes)", msgLen);
		}
		else {
			strcpy_s(buffer, bufferSize, g_LastErrorMessage.c_str());
		}
	}
	return S_OK;
}
// HRESULTs and type codes as 0x%08X; std::to_wstring printed them as signed decimal.
static std::wstring HexString(DWORD value) {
	wchar_t buffer[11];
	swprintf_s(buffer, L"0x%08lX", static_cast<unsigned long>(value));
	return buffer;
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT DEBUG1(LPCSTR guidInstance, SAFEARRAY** DebugData) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		HRESULT hr = E_FAIL;
		std::vector<std::wstring> debugInfo;
		debugInfo.push_back(L"=== DirectInput Force Feedback Debug Information ===");
		SYSTEMTIME st;
		GetLocalTime(&st);
		wchar_t timeStr[100];
		swprintf_s(timeStr, L"Timestamp: %04d-%02d-%02d %02d:%02d:%02d.%03d",
			st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
		debugInfo.push_back(timeStr);
		debugInfo.push_back(L"Unity Status: " + std::wstring(g_UnityInitialized ? L"Initialized" : L"Not Initialized"));
		debugInfo.push_back(L"DirectInput Status: " + std::wstring(_DirectInput ? L"Initialized" : L"Not Initialized"));
		if (!guidInstance) {
			debugInfo.push_back(L"ERROR: Invalid GUID (null)");
			hr = BuildSafeArray(debugInfo, DebugData);
			return hr;
		}
		if (!IsValidGUIDString(guidInstance)) {
			debugInfo.push_back(L"ERROR: Invalid GUID format");
			hr = BuildSafeArray(debugInfo, DebugData);
			return hr;
		}
		std::string GUIDString(guidInstance);
		debugInfo.push_back(L"Device GUID: " + string_to_wstring(GUIDString));
		if (!_ActiveDevices.contains(GUIDString)) {
			debugInfo.push_back(L"ERROR: Device not attached or not active");
			hr = BuildSafeArray(debugInfo, DebugData);
			return hr;
		}
		debugInfo.push_back(L"Device Information:");
		DIDEVICEINSTANCE deviceInstance = {};
		deviceInstance.dwSize = sizeof(DIDEVICEINSTANCE);
		hr = _ActiveDevices[GUIDString]->GetDeviceInfo(&deviceInstance);
		if (SUCCEEDED(hr)) {
			debugInfo.push_back(L"  - Product Name: " + std::wstring(deviceInstance.tszProductName));
			debugInfo.push_back(L"  - Instance Name: " + std::wstring(deviceInstance.tszInstanceName));
			debugInfo.push_back(L"  - Device Type: " + HexString(GET_DIDEVICE_TYPE(deviceInstance.dwDevType)));
			debugInfo.push_back(L"  - Device Subtype: " + HexString(GET_DIDEVICE_SUBTYPE(deviceInstance.dwDevType)));
		}
		else {
			debugInfo.push_back(L"  - Failed to get device information: " + HexString(hr));
		}
		DIDEVCAPS deviceCaps = {};
		deviceCaps.dwSize = sizeof(DIDEVCAPS);
		hr = _ActiveDevices[GUIDString]->GetCapabilities(&deviceCaps);
		if (SUCCEEDED(hr)) {
			debugInfo.push_back(L"Device Capabilities:");
			debugInfo.push_back(L"  - Type: " + HexString(deviceCaps.dwDevType));
			debugInfo.push_back(L"  - Axes: " + std::to_wstring(deviceCaps.dwAxes));
			debugInfo.push_back(L"  - Buttons: " + std::to_wstring(deviceCaps.dwButtons));
			debugInfo.push_back(L"  - POVs: " + std::to_wstring(deviceCaps.dwPOVs));
			debugInfo.push_back(L"  - FFB Sample Period: " + std::to_wstring(deviceCaps.dwFFSamplePeriod) + L" microseconds");
			debugInfo.push_back(L"  - FFB Min Time Resolution: " + std::to_wstring(deviceCaps.dwFFMinTimeResolution) + L" microseconds");
			bool isFFB = (deviceCaps.dwFlags & DIDC_FORCEFEEDBACK) != 0;
			debugInfo.push_back(L"  - Force Feedback: " + std::wstring(isFFB ? L"Available" : L"Not Available"));
		}
		else {
			debugInfo.push_back(L"ERROR: Failed to get device capabilities - " + HexString(hr));
		}
		debugInfo.push_back(L"Force Feedback Axes:");
		if (!_DeviceFFBAxes.contains(GUIDString)) {
			_DeviceFFBAxes[GUIDString].clear();
			hr = _ActiveDevices[GUIDString]->EnumObjects(&_EnumFFBAxisCallback, &GUIDString, DIDFT_ALL);
			if (FAILED(hr)) _DeviceFFBAxes.erase(GUIDString);
		}
		if (!_DeviceFFBAxes.contains(GUIDString) || _DeviceFFBAxes[GUIDString].empty()) {
			debugInfo.push_back(L"  - No FFB axes found");
		}
		else {
			debugInfo.push_back(L"  - Found " + std::to_wstring(_DeviceFFBAxes[GUIDString].size()) + L" FFB axes");
			for (const auto& axis : _DeviceFFBAxes[GUIDString]) {
				wchar_t guidStr[64] = { 0 };
				StringFromGUID2(axis.guidType, guidStr, 64);
				debugInfo.push_back(L"  - Axis: " + std::wstring(axis.tszName) + L" (GUID: " + guidStr + L")");
			}
		}
		debugInfo.push_back(L"Active Force Feedback Effects:");
		if (!_DeviceFFBEffectControl[GUIDString].empty()) {
			debugInfo.push_back(L"  - Found " + std::to_wstring(_DeviceFFBEffectControl[GUIDString].size()) + L" active effects");
			if (_DeviceFFBEffectControl[GUIDString].contains(Effects::Type::ConstantForce)) {
				debugInfo.push_back(L"  - Constant Force effect is active");
				auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][Effects::Type::ConstantForce];
				debugInfo.push_back(L"    Effect Configuration:");
				debugInfo.push_back(L"    - Duration: " + (effectConfig.dwDuration == INFINITE ?
					std::wstring(L"INFINITE") : std::to_wstring(effectConfig.dwDuration)));
				debugInfo.push_back(L"    - Gain: " + std::to_wstring(effectConfig.dwGain));
				debugInfo.push_back(L"    - Sample Period: " + std::to_wstring(effectConfig.dwSamplePeriod));
				debugInfo.push_back(L"    - Axes Count: " + std::to_wstring(effectConfig.cAxes));
				auto* cf = static_cast<DICONSTANTFORCE*>(effectConfig.lpvTypeSpecificParams);
				if (cf) {
					debugInfo.push_back(L"    Constant Force Parameters:");
					debugInfo.push_back(L"    - Magnitude: " + std::to_wstring(cf->lMagnitude) +
						L" (" + std::to_wstring((cf->lMagnitude * 100) / DI_FFNOMINALMAX) + L"%)");
				}
				else {
					debugInfo.push_back(L"    ERROR: Invalid constant force parameters");
				}
				// This report never changes a force.
				DWORD effectStatus = 0;
				hr = _DeviceFFBEffectControl[GUIDString][Effects::Type::ConstantForce]->GetEffectStatus(&effectStatus);
				debugInfo.push_back(L"    - Status: " + (SUCCEEDED(hr)
					? std::wstring((effectStatus & DIEGES_PLAYING) ? L"playing" : L"not playing")
					: L"unknown (" + HexString(hr) + L")"));
			}
			else {
				debugInfo.push_back(L"  - Constant Force effect is not active");
			}
		}
		else {
			debugInfo.push_back(L"  - No active effects found");
		}
		debugInfo.push_back(L"Device Path Information:");
		LPDIRECTINPUTDEVICE8 DIDevice = nullptr;
		if (SUCCEEDED(hr = _DirectInput->CreateDevice(LPCSTRGUIDtoGUID(guidInstance), &DIDevice, NULL))) {
			DIPROPGUIDANDPATH GUIDPath = {};
			GUIDPath.diph.dwSize = sizeof(DIPROPGUIDANDPATH);
			GUIDPath.diph.dwHeaderSize = sizeof(DIPROPHEADER);
			GUIDPath.diph.dwObj = 0;
			GUIDPath.diph.dwHow = static_cast<DWORD>(DIPH_DEVICE);
			if (SUCCEEDED(hr = DIDevice->GetProperty(DIPROP_GUIDANDPATH, &GUIDPath.diph))) {
				debugInfo.push_back(L"  - Path: " + std::wstring(GUIDPath.wszPath));
				if (wcsstr(GUIDPath.wszPath, L"&col01") != 0) {
					debugInfo.push_back(L"  - This is a primary Fanatec device (contains &col01)");
				}
				else if (wcsstr(GUIDPath.wszPath, L"&col02") != 0) {
					debugInfo.push_back(L"  - This is a duplicate Fanatec device (contains &col02)");
				}
			}
			else {
				debugInfo.push_back(L"  - Failed to get device path - " + HexString(hr));
			}
			DIDevice->Release();
		}
		else {
			debugInfo.push_back(L"  - Failed to create temporary device - " + HexString(hr));
		}
		DEBUGDATA.clear();
		for (const auto& line : debugInfo) {
			DEBUGDATA.push_back(line);
		}
		hr = BuildSafeArray(DEBUGDATA, DebugData);
		return hr;
	}
	catch (const std::exception& e) {
		LogMessage("DEBUG1: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("DEBUG1: Unknown exception");
		return E_FAIL;
	}
}
