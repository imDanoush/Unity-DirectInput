#include "pch.h"
#include "DiInternal.h"

BOOL CALLBACK _EnumDevicesCallback(const DIDEVICEINSTANCE* DIDI, void* pContext) {
	try {
		if (!DIDI) {
			LogMessage("_EnumDevicesCallback: Invalid device instance (null)");
			return DIENUM_STOP;
		}
		DeviceInfo di = { 0 };
		di.deviceType = DIDI->dwDevType;
		std::string GIStr = GUID_to_string(DIDI->guidInstance);
		std::string GPStr = GUID_to_string(DIDI->guidProduct);
		std::string INStr = wstring_to_string(DIDI->tszInstanceName);
		std::string PNStr = wstring_to_string(DIDI->tszProductName);
		if (GIStr.empty() || GPStr.empty()) {
			LogMessage("_EnumDevicesCallback: Invalid GUID strings");
			return DIENUM_CONTINUE;
		}
		di.guidInstance = SafeStrDup(GIStr.c_str());
		di.guidProduct = SafeStrDup(GPStr.c_str());
		di.instanceName = SafeStrDup(INStr.c_str());
		di.productName = SafeStrDup(PNStr.c_str());
		if (!di.guidInstance || !di.guidProduct ||
			!di.instanceName || !di.productName) {
			SafeStrFree(di.guidInstance);
			SafeStrFree(di.guidProduct);
			SafeStrFree(di.instanceName);
			SafeStrFree(di.productName);
			LogMessage("_EnumDevicesCallback: Memory allocation failed");
			return DIENUM_STOP;
		}
		di.FFBCapable = false;
		if (LOWORD(DIDI->guidProduct.Data1) == 0x0EB7) {
			if (IsDuplicateHID(DIDI)) {
				LogMessage("_EnumDevicesCallback: Skipping duplicate Fanatec device: %s",
					di.instanceName);
				SafeStrFree(di.guidInstance);
				SafeStrFree(di.guidProduct);
				SafeStrFree(di.instanceName);
				SafeStrFree(di.productName);
				return DIENUM_CONTINUE;
			}
		}
		_DeviceInstances.push_back(di);
		LogMessage("_EnumDevicesCallback: Found device: %s", di.instanceName);
		return DIENUM_CONTINUE;
	}
	catch (const std::exception& e) {
		LogMessage("_EnumDevicesCallback: Exception: %s", e.what());
		return DIENUM_STOP;
	}
	catch (...) {
		LogMessage("_EnumDevicesCallback: Unknown exception");
		return DIENUM_STOP;
	}
}
BOOL CALLBACK _EnumDevicesCallbackFFB(const DIDEVICEINSTANCE* DIDI, void* pContext) {
	try {
		std::string GUIDStr = GUID_to_string(DIDI->guidInstance);
		for (auto& di : _DeviceInstances) {
			if (di.guidInstance == GUIDStr) {
				di.FFBCapable = true;
				LogMessage("_EnumDevicesCallbackFFB: Device %s is FFB capable", di.instanceName);
			}
		}
		return DIENUM_CONTINUE;
	}
	catch (const std::exception& e) {
		LogMessage("_EnumDevicesCallbackFFB: Exception: %s", e.what());
		return DIENUM_STOP;
	}
	catch (...) {
		LogMessage("_EnumDevicesCallbackFFB: Unknown exception");
		return DIENUM_STOP;
	}
}
BOOL CALLBACK _EnumFFBEffectsCallback(LPCDIEFFECTINFO EffectInfo, LPVOID pvRef) {
	try {
		std::string GUIDString = *reinterpret_cast<std::string*>(pvRef);
		_DeviceEnumeratedEffects[GUIDString].push_back(*EffectInfo);
		LogMessage("_EnumFFBEffectsCallback: Found effect: %S", EffectInfo->tszName);
		return DIENUM_CONTINUE;
	}
	catch (const std::exception& e) {
		LogMessage("_EnumFFBEffectsCallback: Exception: %s", e.what());
		return DIENUM_STOP;
	}
	catch (...) {
		LogMessage("_EnumFFBEffectsCallback: Unknown exception");
		return DIENUM_STOP;
	}
}
BOOL CALLBACK _EnumFFBAxisCallback(const DIDEVICEOBJECTINSTANCE* ObjectInst, LPVOID pvRef) {
	try {
		std::string GUIDString = *reinterpret_cast<std::string*>(pvRef);
		if ((ObjectInst->dwFlags & DIDOI_FFACTUATOR) != 0 && (ObjectInst->dwType & DIDFT_AXIS) != 0) { // actuators on axis objects only (FFConst, SDL)
			_DeviceFFBAxes[GUIDString].push_back(*ObjectInst);
			LogMessage("_EnumFFBAxisCallback: Found FFB axis: %S", ObjectInst->tszName);
		}
		return DIENUM_CONTINUE;
	}
	catch (const std::exception& e) {
		LogMessage("_EnumFFBAxisCallback: Exception: %s", e.what());
		return DIENUM_STOP;
	}
	catch (...) {
		LogMessage("_EnumFFBAxisCallback: Unknown exception");
		return DIENUM_STOP;
	}
}
