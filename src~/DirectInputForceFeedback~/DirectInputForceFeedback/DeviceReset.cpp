#include "pch.h"
#include "DiInternal.h"
// ResetFFBDevices. Measured on a Fanatec CSL DD: a constant force a killed
// process left keeps playing, an exclusive grab alone does not end it, DISFFC_RESET does. Own DirectInput and own window: the DLL's
// state and its hidden window (the device-change notifications) stay untouched. No effect is made, so no force is sent.

static BOOL CALLBACK _EnumResetCallback(const DIDEVICEINSTANCE* instance, void* context) {
	static_cast<std::vector<GUID>*>(context)->push_back(instance->guidInstance);
	return DIENUM_CONTINUE;
}

DIRECTINPUTFORCEFEEDBACK_API HRESULT ResetFFBDevices(int* resetCount, int* failedCount) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	if (!resetCount || !failedCount) return E_POINTER;
	*resetCount = 0;
	*failedCount = 0;
	if (!_ActiveDevices.empty()) {   // a reset destroys every effect on the device, this process's own too
		LogMessage("ResetFFBDevices: refused, this process holds %d device(s); call it before CreateDevice", static_cast<int>(_ActiveDevices.size()));
		SetLastErrorMessage("ResetFFBDevices: call it before CreateDevice");
		return E_ILLEGAL_METHOD_CALL;
	}
	LPDIRECTINPUT8 di = nullptr;
	HRESULT hr = DirectInput8Create(GetModuleHandle(NULL), DIRECTINPUT_VERSION, IID_IDirectInput8, (void**)&di, NULL);
	if (FAILED(hr)) {
		LogMessage("ResetFFBDevices: DirectInput8Create failed: 0x%08X", hr);
		SetLastErrorMessage("ResetFFBDevices: DirectInput8Create failed");
		return hr;
	}
	// SetCooperativeLevel (exclusive) needs a top-level window of this process: a hidden one for the reset's life
	HWND window = CreateWindowExW(0, L"STATIC", L"DirectInputForceFeedback.Reset", 0, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandle(NULL), nullptr);
	try {
		std::vector<GUID> devices;
		hr = di->EnumDevices(DI8DEVCLASS_GAMECTRL, &_EnumResetCallback, &devices, DIEDFL_ATTACHEDONLY | DIEDFL_FORCEFEEDBACK);
		if (FAILED(hr)) LogMessage("ResetFFBDevices: EnumDevices failed: 0x%08X", hr);
		for (const GUID& guid : devices) {
			LPDIRECTINPUTDEVICE8 device = nullptr;
			HRESULT r = window ? di->CreateDevice(guid, &device, nullptr) : HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
			if (SUCCEEDED(r)) r = device->SetDataFormat(&c_dfDIJoystick2);
			if (SUCCEEDED(r)) r = device->SetCooperativeLevel(window, DISCL_EXCLUSIVE | DISCL_BACKGROUND);
			if (SUCCEEDED(r)) r = device->Acquire();
			if (SUCCEEDED(r)) r = device->SendForceFeedbackCommand(DISFFC_RESET);
			HRESULT on = SUCCEEDED(r) ? device->SendForceFeedbackCommand(DISFFC_SETACTUATORSON) : r;   // a reset turns the actuators off
			if (device) {
				device->Unacquire();
				device->Release();
			}
			bool done = SUCCEEDED(r) && SUCCEEDED(on);
			LogMessage("ResetFFBDevices: %s: %s (0x%08X, actuators on 0x%08X)", GUID_to_string(guid).c_str(), done ? "reset" : "NOT reset", r, on);
			if (done) ++*resetCount; else ++*failedCount;
		}
	}
	catch (const std::exception& e) {
		LogMessage("ResetFFBDevices: Exception: %s", e.what());
		hr = E_FAIL;
	}
	if (window) DestroyWindow(window);
	di->Release();
	return FAILED(hr) ? hr : S_OK;
}
