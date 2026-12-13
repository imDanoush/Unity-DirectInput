#include "pch.h"
#include "DiInternal.h"

char* SafeStrDup(const char* source) {
	if (!source) {
		LogMessage("SafeStrDup: Source string is null");
		return nullptr;
	}
	size_t len = strlen(source);
	if (len == 0) {
		LogMessage("SafeStrDup: Source string is empty");
	}
	char* result = new (std::nothrow) char[len + 1];
	if (!result) {
		LogMessage("SafeStrDup: Memory allocation failed for string: %s", source);
		return nullptr;
	}
	memcpy(result, source, len);
	result[len] = '\0';
	return result;
}
void SafeStrFree(char* str) {
	if (str) {
		delete[] str;
	}
}
bool IsValidGUIDString(LPCSTR guidString) {
	return diffb::IsValidGuidString(guidString);
}

HRESULT BuildSafeArray(std::vector<std::wstring> sourceData, SAFEARRAY** SafeArrayData) {
	HRESULT hr = E_FAIL;
	try {
		const LONG dataEntries = static_cast<LONG>(sourceData.size());
		CComSafeArray<BSTR> safeArray(dataEntries);
		for (LONG i = 0; i < dataEntries; i++) {
			CComBSTR bstr = ToBstr(sourceData[i]);
			if (FAILED(hr = safeArray.SetAt(i, bstr.Detach(), FALSE))) {
				LogMessage("BuildSafeArray: Failed to set array element: 0x%08X", hr);
				AtlThrow(hr);
			}
		}
		*SafeArrayData = safeArray.Detach();
		return S_OK;
	}
	catch (const CAtlException& e) {
		LogMessage("BuildSafeArray: CAtlException: 0x%08X", static_cast<HRESULT>(e));
		return e;
	}
	catch (const std::exception& e) {
		LogMessage("BuildSafeArray: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("BuildSafeArray: Unknown exception");
		return E_FAIL;
	}
}
std::wstring string_to_wstring(const std::string& str) {
	if (str.empty()) return std::wstring();
	DWORD flags = MB_ERR_INVALID_CHARS;
	int size_needed = MultiByteToWideChar(CP_UTF8, flags, str.c_str(), (int)str.size(), NULL, 0);
	if (size_needed <= 0) {
		DWORD error = GetLastError();
		LogMessage("string_to_wstring: Conversion failed (error: %d)", error);
		return std::wstring();
	}
	std::wstring wstrTo(size_needed, 0);
	int result = MultiByteToWideChar(CP_UTF8, flags, str.c_str(), (int)str.size(),
		&wstrTo[0], size_needed);
	if (result == 0) {
		DWORD error = GetLastError();
		LogMessage("string_to_wstring: Conversion failed (error: %d)", error);
		return std::wstring();
	}
	return wstrTo;
}
std::string wstring_to_string(const std::wstring& wstr) {
	if (wstr.empty()) return std::string();
	DWORD flags = WC_ERR_INVALID_CHARS;
	int size_needed = WideCharToMultiByte(CP_UTF8, flags, wstr.c_str(), (int)wstr.size(),
		NULL, 0, NULL, NULL);
	if (size_needed <= 0) {
		DWORD error = GetLastError();
		LogMessage("wstring_to_string: Conversion failed (error: %d)", error);
		return std::string();
	}
	std::string strTo(size_needed, 0);
	int result = WideCharToMultiByte(CP_UTF8, flags, wstr.c_str(), (int)wstr.size(),
		&strTo[0], size_needed, NULL, NULL);
	if (result == 0) {
		DWORD error = GetLastError();
		LogMessage("wstring_to_string: Conversion failed (error: %d)", error);
		return std::string();
	}
	return strTo;
}
std::string GUID_to_string(GUID guidInstance) {
	OLECHAR guidStr[64] = { 0 };
	HRESULT hr = StringFromGUID2(guidInstance, guidStr, 64);
	if (hr == 0) {
		LogMessage("GUID_to_string: StringFromGUID2 failed");
		return "";
	}
	std::string result = wstring_to_string(guidStr);
	if (result.empty() && guidInstance != GUID_NULL) {
		LogMessage("GUID_to_string: Conversion to UTF-8 failed");
	}
	return result;
}
GUID LPCSTRGUIDtoGUID(LPCSTR guidInstance) {
	GUID deviceGuid = GUID_NULL;
	if (!guidInstance) {
		LogMessage("LPCSTRGUIDtoGUID: Invalid GUID string (null)");
		return deviceGuid;
	}
	if (!IsValidGUIDString(guidInstance)) {
		LogMessage("LPCSTRGUIDtoGUID: Invalid GUID format: %s", guidInstance);
		return deviceGuid;
	}
	int wcharCount = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		guidInstance, -1, NULL, 0);
	if (wcharCount <= 0) {
		DWORD error = GetLastError();
		LogMessage("LPCSTRGUIDtoGUID: MultiByteToWideChar failed (error: %d)", error);
		return deviceGuid;
	}
	std::vector<wchar_t> wideGuid(wcharCount);
	int result = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
		guidInstance, -1, wideGuid.data(), wcharCount);
	if (result == 0) {
		DWORD error = GetLastError();
		LogMessage("LPCSTRGUIDtoGUID: MultiByteToWideChar conversion failed (error: %d)", error);
		return deviceGuid;
	}
	HRESULT hr = CLSIDFromString(wideGuid.data(), &deviceGuid);
	if (FAILED(hr)) {
		LogMessage("LPCSTRGUIDtoGUID: CLSIDFromString failed: 0x%08X", hr);
	}
	return deviceGuid;
}
FlatJoyState2 FlattenDIJOYSTATE2(DIJOYSTATE2 DeviceState) {
	FlatJoyState2 state = {};
	for (int i = 0; i < 64; i++) {
		if (DeviceState.rgbButtons[i] & 0x80)
			state.buttonsA |= (unsigned long long)1 << i;
	}
	for (int i = 64; i < 128; i++) {
		if (DeviceState.rgbButtons[i] & 0x80)
			state.buttonsB |= (unsigned long long)1 << (i - 64);
	}
	using diffb::ClampToUInt16;
	state.lX = ClampToUInt16(DeviceState.lX);
	state.lY = ClampToUInt16(DeviceState.lY);
	state.lZ = ClampToUInt16(DeviceState.lZ);
	state.lU = ClampToUInt16(DeviceState.rglSlider[0]);
	state.lV = ClampToUInt16(DeviceState.rglSlider[1]);
	state.lRx = ClampToUInt16(DeviceState.lRx);
	state.lRy = ClampToUInt16(DeviceState.lRy);
	state.lRz = ClampToUInt16(DeviceState.lRz);
	state.lVX = ClampToUInt16(DeviceState.lVX);
	state.lVY = ClampToUInt16(DeviceState.lVY);
	state.lVZ = ClampToUInt16(DeviceState.lVZ);
	state.lVU = ClampToUInt16(DeviceState.rglVSlider[0]);
	state.lVV = ClampToUInt16(DeviceState.rglVSlider[1]);
	state.lVRx = ClampToUInt16(DeviceState.lVRx);
	state.lVRy = ClampToUInt16(DeviceState.lVRy);
	state.lVRz = ClampToUInt16(DeviceState.lVRz);
	state.lAX = ClampToUInt16(DeviceState.lAX);
	state.lAY = ClampToUInt16(DeviceState.lAY);
	state.lAZ = ClampToUInt16(DeviceState.lAZ);
	state.lAU = ClampToUInt16(DeviceState.rglASlider[0]);
	state.lAV = ClampToUInt16(DeviceState.rglASlider[1]);
	state.lARx = ClampToUInt16(DeviceState.lARx);
	state.lARy = ClampToUInt16(DeviceState.lARy);
	state.lARz = ClampToUInt16(DeviceState.lARz);
	state.lFX = ClampToUInt16(DeviceState.lFX);
	state.lFY = ClampToUInt16(DeviceState.lFY);
	state.lFZ = ClampToUInt16(DeviceState.lFZ);
	state.lFU = ClampToUInt16(DeviceState.rglFSlider[0]);
	state.lFV = ClampToUInt16(DeviceState.rglFSlider[1]);
	state.lFRx = ClampToUInt16(DeviceState.lFRx);
	state.lFRy = ClampToUInt16(DeviceState.lFRy);
	state.lFRz = ClampToUInt16(DeviceState.lFRz);
	for (int i = 0; i < 4; i++) {
		state.rgdwPOV |= static_cast<uint16_t>(diffb::PovToDpadBits(DeviceState.rgdwPOV[i]) << (i * 4));
	}
	return state;
}
bool GUIDMatch(LPCSTR guidInstance, LPDIRECTINPUTDEVICE8 Device) {
	if (!guidInstance || !Device) {
		LogMessage("GUIDMatch: Invalid parameters");
		return false;
	}
	DIDEVICEINSTANCE deviceInfo = { sizeof(DIDEVICEINSTANCE) };
	HRESULT hr = Device->GetDeviceInfo(&deviceInfo);
	if (FAILED(hr)) {
		LogMessage("GUIDMatch: Failed to get device info: 0x%08X", hr);
		return false;
	}
	GUID instanceGuid = LPCSTRGUIDtoGUID(guidInstance);
	return (deviceInfo.guidInstance == instanceGuid);
}
GUID Device2GUID(LPDIRECTINPUTDEVICE8 Device) {
	GUID result = GUID_NULL;
	if (!Device) {
		LogMessage("Device2GUID: Invalid device (null)");
		return result;
	}
	DIDEVICEINSTANCE deviceInfo = { sizeof(DIDEVICEINSTANCE) };
	HRESULT hr = Device->GetDeviceInfo(&deviceInfo);
	if (FAILED(hr)) {
		LogMessage("Device2GUID: Failed to get device info: 0x%08X", hr);
		return result;
	}
	return deviceInfo.guidInstance;
}
inline CComBSTR ToBstr(const std::wstring& s) {
	if (s.empty()) {
		return CComBSTR();
	}
	return CComBSTR(static_cast<int>(s.size()), s.data());
}
void DestroyDeviceIfExists(LPCSTR guidInstance) {
	if (!guidInstance) {
		LogMessage("DestroyDeviceIfExists: Invalid GUID (null)");
		return;
	}
	std::string GUIDString(guidInstance);
	if (!_ActiveDevices.contains(GUIDString)) {
		return;
	}
	LogMessage("DestroyDeviceIfExists: Destroying existing device: %s", GUIDString.c_str());
	DestroyDevice(guidInstance);
}
DWORD AxisTypeToDIJOFS(GUID axisType) {
	if (axisType == GUID_XAxis) {
		return DIJOFS_X;
	}
	else if (axisType == GUID_YAxis) {
		return DIJOFS_Y;
	}
	else if (axisType == GUID_ZAxis) {
		return DIJOFS_Z;
	}
	else if (axisType == GUID_RxAxis) {
		return DIJOFS_RX;
	}
	else if (axisType == GUID_RyAxis) {
		return DIJOFS_RY;
	}
	else if (axisType == GUID_RzAxis) {
		return DIJOFS_RZ;
	}
	else if (axisType == GUID_Slider) {
		LogMessage("AxisTypeToDIJOFS: GUID_Slider detected; mapping to DIJOFS_SLIDER(0) as default");
		return DIJOFS_SLIDER(0);
	}
	LogMessage("AxisTypeToDIJOFS: Unrecognized axis GUID; defaulting to DIJOFS_X which may cause incorrect FFB axis targeting");
	return DIJOFS_X;
}
GUID EffectTypeToGUID(Effects::Type effectType) {
	switch (effectType) {
	case Effects::Type::ConstantForce:
		return GUID_ConstantForce;
	case Effects::Type::RampForce:
		return GUID_RampForce;
	case Effects::Type::Square:
		return GUID_Square;
	case Effects::Type::Sine:
		return GUID_Sine;
	case Effects::Type::Triangle:
		return GUID_Triangle;
	case Effects::Type::SawtoothUp:
		return GUID_SawtoothUp;
	case Effects::Type::SawtoothDown:
		return GUID_SawtoothDown;
	case Effects::Type::Spring:
		return GUID_Spring;
	case Effects::Type::Damper:
		return GUID_Damper;
	case Effects::Type::Inertia:
		return GUID_Inertia;
	case Effects::Type::Friction:
		return GUID_Friction;
	case Effects::Type::CustomForce:
		return GUID_CustomForce;
	default:
		LogMessage("EffectTypeToGUID: Unknown effect type: %d", static_cast<int>(effectType));
		return GUID_Unknown;
	}
}
bool IsDuplicateHID(const DIDEVICEINSTANCE* DIDI) {
	if (!DIDI) {
		LogMessage("IsDuplicateHID: Invalid device instance (null)");
		return true;
	}
	// A failed probe keeps the device: listing a possible duplicate beats hiding the real wheel.
	HRESULT hr;
	LPDIRECTINPUTDEVICE8 DIDevice = nullptr;
	if (FAILED(hr = _DirectInput->CreateDevice(DIDI->guidInstance, &DIDevice, NULL))) {
		LogMessage("IsDuplicateHID: Failed to create device, keeping it: 0x%08X", hr);
		return false;
	}
	DIPROPGUIDANDPATH GUIDPath = {};
	GUIDPath.diph.dwSize = sizeof(DIPROPGUIDANDPATH);
	GUIDPath.diph.dwHeaderSize = sizeof(DIPROPHEADER);
	GUIDPath.diph.dwObj = 0;
	GUIDPath.diph.dwHow = DIPH_DEVICE;
	if (FAILED(hr = DIDevice->GetProperty(DIPROP_GUIDANDPATH, &GUIDPath.diph))) {
		LogMessage("IsDuplicateHID: Failed to get device path, keeping it: 0x%08X", hr);
		DIDevice->Release();
		return false;
	}
	DIDevice->Release();
	if (wcsstr(GUIDPath.wszPath, L"&col02") != 0) {
		LogMessage("IsDuplicateHID: Duplicate device detected (contains &col02)");
		return true;
	}
	return false;
}
