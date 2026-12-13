#include "pch.h"
#include "DiInternal.h"

// Shared by the Update* exports: reacquires and retries once when the device lost (exclusive) acquisition. Without exclusive
// acquisition SetParameters keeps the values but returns DI_DOWNLOADSKIPPED, a success code, so that counts as a loss too.
// Returns the real HRESULT, success codes included, so the caller can see a force that did not reach the device.
static HRESULT SetEffectParameters(const char* caller, const std::string& GUIDString, Effects::Type effectType, DWORD flags) {
	LPDIRECTINPUTEFFECT effect = _DeviceFFBEffectControl[GUIDString][effectType];
	DIEFFECT& effectConfig = _DeviceFFBEffectConfig[GUIDString][effectType];
	HRESULT hr = effect->SetParameters(&effectConfig, flags);
	if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED || hr == static_cast<HRESULT>(DIERR_NOTEXCLUSIVEACQUIRED) || hr == DI_DOWNLOADSKIPPED) {
		hr = ReacquireDeviceAndEffects(GUIDString);
		if (SUCCEEDED(hr)) {
			hr = effect->SetParameters(&effectConfig, flags);
		}
	}
	if (FAILED(hr) && !_LostDevices.contains(GUIDString)) { // a failed Acquire was already logged once
		LogMessage("%s: Failed to update effect parameters: 0x%08X", caller, hr);
	}
	return hr; // no per-call log on success: this runs once per effect per frame
}

DIRECTINPUTFORCEFEEDBACK_API HRESULT CreateFFBEffect(LPCSTR guidInstance, Effects::Type effectType) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("CreateFFBEffect: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("CreateFFBEffect: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("CreateFFBEffect: Device not found for GUID: %s", GUIDString.c_str());
			return E_FAIL;
		}
		LPDIRECTINPUTDEVICE8 device = _ActiveDevices[GUIDString];
		if (!device) {
			LogMessage("CreateFFBEffect: Device handle is null for GUID: %s", GUIDString.c_str());
			_ActiveDevices.erase(GUIDString);
			return E_HANDLE;
		}
		if (_DeviceFFBEffectControl[GUIDString].contains(effectType)) {
			LogMessage("CreateFFBEffect: Effect already exists");
			return E_ABORT;
		}
		if (!_DeviceFFBAxes.contains(GUIDString)) {
			_DeviceFFBAxes[GUIDString].clear();
			HRESULT hr = _ActiveDevices[GUIDString]->EnumObjects(&_EnumFFBAxisCallback, &GUIDString, DIDFT_ALL);
			if (FAILED(hr)) {
				LogMessage("CreateFFBEffect: Failed to enumerate FFB axes: 0x%08X", hr);
				_DeviceFFBAxes.erase(GUIDString);
				return hr;
			}
		}
		int FFBAxesCount = static_cast<int>(_DeviceFFBAxes[GUIDString].size());
		if (FFBAxesCount == 0) {
			LogMessage("CreateFFBEffect: No FFB axes found");
			return E_FAIL;
		}
		DWORD* FFBAxes = new DWORD[FFBAxesCount];
		LONG* FFBDirections = new LONG[FFBAxesCount];
		for (int idx = 0; idx < FFBAxesCount; idx++) {
			FFBAxes[idx] = AxisTypeToDIJOFS(_DeviceFFBAxes[GUIDString][idx].guidType);
		}
		// Unit vector along the first actuator (see DirectInputHelpers.h).
		diffb::FillDefaultDirection(FFBDirections, FFBAxesCount, static_cast<LONG>(DI_FFNOMINALMAX));
		DICONSTANTFORCE* constantForce = nullptr;
		DICONDITION* conditions = nullptr;
		DIRAMPFORCE* rampForce = nullptr;
		DIPERIODIC* periodicForce = nullptr;
		DICUSTOMFORCE* customForce = nullptr;
		LPDIRECTINPUTEFFECT effectControl = nullptr;
		DIEFFECT effect = {};
		effect.dwSize = sizeof(DIEFFECT);
		effect.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
		effect.dwDuration = INFINITE;
		effect.dwSamplePeriod = 0;
		effect.dwGain = DI_FFNOMINALMAX;
		effect.dwTriggerButton = DIEB_NOTRIGGER;
		effect.dwTriggerRepeatInterval = 0;
		effect.cAxes = FFBAxesCount;
		effect.rgdwAxes = FFBAxes;
		effect.rglDirection = FFBDirections;
		effect.lpEnvelope = nullptr;
		effect.dwStartDelay = 0;
		LONG* forceData = nullptr;
		HRESULT hr = E_FAIL;
		DIDEVCAPS deviceCaps = {};
		deviceCaps.dwSize = sizeof(DIDEVCAPS);
		switch (effectType) {
		case Effects::Type::ConstantForce:
			constantForce = new DICONSTANTFORCE();
			constantForce->lMagnitude = 0;
			effect.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
			effect.lpvTypeSpecificParams = constantForce;
			LogMessage("CreateFFBEffect: Creating Constant Force effect");
			break;
		case Effects::Type::Spring:
		case Effects::Type::Damper:
		case Effects::Type::Friction:
		case Effects::Type::Inertia:
			conditions = new DICONDITION[FFBAxesCount];
			ZeroMemory(conditions, sizeof(DICONDITION) * FFBAxesCount);
			effect.cbTypeSpecificParams = sizeof(DICONDITION) * FFBAxesCount;
			effect.lpvTypeSpecificParams = conditions;
			LogMessage("CreateFFBEffect: Creating Condition effect (type %d)", static_cast<int>(effectType));
			break;
		case Effects::Type::Sine:
		case Effects::Type::Square:
		case Effects::Type::Triangle:
		case Effects::Type::SawtoothUp:
		case Effects::Type::SawtoothDown:
			periodicForce = new DIPERIODIC();
			ZeroMemory(periodicForce, sizeof(DIPERIODIC));
			periodicForce->dwMagnitude = 0;
			periodicForce->lOffset = 0;
			periodicForce->dwPhase = 0;
			periodicForce->dwPeriod = 30000;
			effect.cbTypeSpecificParams = sizeof(DIPERIODIC);
			effect.lpvTypeSpecificParams = periodicForce;
			LogMessage("CreateFFBEffect: Creating Periodic effect (type %d)", static_cast<int>(effectType));
			break;
		case Effects::Type::RampForce:
			rampForce = new DIRAMPFORCE();
			ZeroMemory(rampForce, sizeof(DIRAMPFORCE));
			rampForce->lStart = 0;
			rampForce->lEnd = 0;
			effect.dwDuration = DI_SECONDS; // a ramp cannot be INFINITE; UpdateRampForce sets the real duration
			effect.cbTypeSpecificParams = sizeof(DIRAMPFORCE);
			effect.lpvTypeSpecificParams = rampForce;
			LogMessage("CreateFFBEffect: Creating Ramp Force effect");
			break;
		case Effects::Type::CustomForce:
			customForce = new DICUSTOMFORCE();
			hr = _ActiveDevices[GUIDString]->GetCapabilities(&deviceCaps);
			if (FAILED(hr)) {
				LogMessage("CreateFFBEffect: Failed to get device capabilities: 0x%08X", hr);
				delete[] FFBAxes;
				delete[] FFBDirections;
				delete customForce;
				return hr;
			}
			ZeroMemory(customForce, sizeof(DICUSTOMFORCE));
			customForce->cChannels = 1;
			customForce->dwSamplePeriod = deviceCaps.dwFFSamplePeriod;
			customForce->cSamples = 10;
			forceData = new LONG[customForce->cSamples];
			for (DWORD i = 0; i < customForce->cSamples; i++) {
				forceData[i] = 0;
			}
			customForce->rglForceData = forceData;
			effect.cbTypeSpecificParams = sizeof(DICUSTOMFORCE);
			effect.lpvTypeSpecificParams = customForce;
			effect.dwSamplePeriod = customForce->dwSamplePeriod;
			LogMessage("CreateFFBEffect: Creating Custom Force effect with %d channels, %d samples, period %d",
				customForce->cChannels, customForce->cSamples, customForce->dwSamplePeriod);
			break;
		default:
			LogMessage("CreateFFBEffect: Unsupported effect type: %d", static_cast<int>(effectType));
			delete[] FFBAxes;
			delete[] FFBDirections;
			return E_INVALIDARG;
		}
		hr = _ActiveDevices[GUIDString]->CreateEffect(
			EffectTypeToGUID(effectType),
			&effect,
			&effectControl,
			nullptr
		);
		if (FAILED(hr) && effectType == Effects::Type::CustomForce && customForce) {
			hr = StartCustomForcePlayback(GUIDString, _ActiveDevices[GUIDString], effect, customForce, hr);
			if (SUCCEEDED(hr)) return S_OK;
		}
		if (FAILED(hr)) {
			LogMessage("CreateFFBEffect: Failed to create effect: 0x%08X", hr);
			delete[] FFBAxes;
			delete[] FFBDirections;
			if (constantForce) delete constantForce;
			if (conditions) delete[] conditions;
			if (rampForce) delete rampForce;
			if (periodicForce) delete periodicForce;
			if (customForce) {
				if (customForce->rglForceData) delete[] customForce->rglForceData;
				delete customForce;
			}
			return hr;
		}
		hr = effectControl->Start(1, 0);
		if (FAILED(hr)) {
			LogMessage("CreateFFBEffect: Failed to start effect: 0x%08X", hr);
			effectControl->Release();
			delete[] FFBAxes;
			delete[] FFBDirections;
			if (constantForce) delete constantForce;
			if (conditions) delete[] conditions;
			if (rampForce) delete rampForce;
			if (periodicForce) delete periodicForce;
			if (customForce) {
				if (customForce->rglForceData) delete[] customForce->rglForceData;
				delete customForce;
			}
			return hr;
		}
		_DeviceFFBEffectConfig[GUIDString][effectType] = effect;
		_DeviceFFBEffectControl[GUIDString][effectType] = effectControl;
		if (effectType == Effects::Type::ConstantForce && DeadmanOn(GUIDString)) _ConstantDeadman[GUIDString].startUs = 0;
		LogMessage("CreateFFBEffect: Effect created and started successfully");
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("CreateFFBEffect: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("CreateFFBEffect: Unknown exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT DestroyFFBEffect(LPCSTR guidInstance, Effects::Type effectType) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("DestroyFFBEffect: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("DestroyFFBEffect: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("DestroyFFBEffect: Device not found");
			return E_HANDLE;
		}
		if (!_DeviceFFBEffectControl[GUIDString].contains(effectType)) {
			LogMessage("DestroyFFBEffect: Effect not found (already destroyed)");
			return S_OK;
		}
		if (effectType == Effects::Type::CustomForce) StopCustomForcePlayback(GUIDString);
		auto freeEffectMemory = [&]() {
			if (_DeviceFFBEffectConfig[GUIDString].contains(effectType)) {
				auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][effectType];
				switch (effectType) {
				case Effects::Type::ConstantForce:
					delete static_cast<DICONSTANTFORCE*>(effectConfig.lpvTypeSpecificParams);
					break;
				case Effects::Type::Spring:
				case Effects::Type::Damper:
				case Effects::Type::Friction:
				case Effects::Type::Inertia:
					delete[] static_cast<DICONDITION*>(effectConfig.lpvTypeSpecificParams);
					break;
				case Effects::Type::Sine:
				case Effects::Type::Square:
				case Effects::Type::Triangle:
				case Effects::Type::SawtoothUp:
				case Effects::Type::SawtoothDown:
					delete static_cast<DIPERIODIC*>(effectConfig.lpvTypeSpecificParams);
					break;
				case Effects::Type::RampForce:
					delete static_cast<DIRAMPFORCE*>(effectConfig.lpvTypeSpecificParams);
					break;
				case Effects::Type::CustomForce: {
					auto* cf = static_cast<DICUSTOMFORCE*>(effectConfig.lpvTypeSpecificParams);
					if (cf) {
						delete[] cf->rglForceData;
						delete cf;
					}
					break;
				}
				default:
					break;
				}
				effectConfig.lpvTypeSpecificParams = nullptr;
				delete[] effectConfig.rgdwAxes;
				effectConfig.rgdwAxes = nullptr;
				delete[] effectConfig.rglDirection;
				effectConfig.rglDirection = nullptr;
				_DeviceFFBEffectConfig[GUIDString].erase(effectType);
			}
			};
		LPDIRECTINPUTEFFECT diEffect = _DeviceFFBEffectControl[GUIDString][effectType];
		if (!diEffect) {
			LogMessage("DestroyFFBEffect: Effect control is null");
			freeEffectMemory();
			_DeviceFFBEffectControl[GUIDString].erase(effectType);
			return E_POINTER;
		}
		HRESULT hr = diEffect->Stop();
		if (FAILED(hr)) {
			LogMessage("DestroyFFBEffect: Failed to stop effect: 0x%08X", hr);
		}
		hr = diEffect->Unload();
		if (FAILED(hr)) {
			LogMessage("DestroyFFBEffect: Failed to unload effect: 0x%08X", hr);
		}
		ULONG refCount = diEffect->Release();
		if (refCount > 0) {
			LogMessage("DestroyFFBEffect: Warning: Effect released but refCount = %lu", refCount);
		}
		freeEffectMemory();
		_DeviceFFBEffectControl[GUIDString].erase(effectType);
		LogMessage("DestroyFFBEffect: Effect destroyed successfully");
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("DestroyFFBEffect: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("DestroyFFBEffect: Unknown exception");
		return E_FAIL;
	}
}
// Values match DirectInputManager.CustomForceRoute. Keep the numbers: the Explorer and Unity read them.
enum CustomForceRouteValue : int {
	CustomForceNotCreated = 0,
	CustomForceNative = 1,
	CustomForceConstantPlayback = 2
};
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT GetCustomForceRoute(LPCSTR guidInstance, int* route, int* nativeFailure, int* sampleIndex) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	if (!route || !nativeFailure || !sampleIndex) return E_POINTER;
	*route = CustomForceNotCreated;
	*nativeFailure = 0;
	*sampleIndex = -1;
	if (!guidInstance || !IsValidGUIDString(guidInstance)) return E_INVALIDARG;
	std::string GUIDString(guidInstance);
	if (!_ActiveDevices.contains(GUIDString)) return E_FAIL;
	auto playback = _CustomForcePlayback.find(GUIDString);
	if (playback != _CustomForcePlayback.end()) {
		*route = CustomForceConstantPlayback;
		*nativeFailure = playback->second->nativeFailure;
		std::lock_guard<std::mutex> lock(playback->second->mu);
		*sampleIndex = playback->second->currentIndex;
		return S_OK;
	}
	if (_DeviceFFBEffectControl[GUIDString].contains(Effects::Type::CustomForce)) *route = CustomForceNative;
	return S_OK;
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT GetFFBEffectStatus(LPCSTR guidInstance, Effects::Type effectType, DWORD* status) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!status) {
			return E_POINTER;
		}
		*status = 0;
		if (!guidInstance || !IsValidGUIDString(guidInstance)) {
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			return E_FAIL;
		}
		auto deviceEffects = _DeviceFFBEffectControl.find(GUIDString);
		if (deviceEffects == _DeviceFFBEffectControl.end() || !deviceEffects->second.contains(effectType) || !deviceEffects->second[effectType]) {
			return E_ABORT; // effect was never created, same code the Update functions use
		}
		return deviceEffects->second[effectType]->GetEffectStatus(status); // DIEGES_PLAYING (1) while playing
	}
	catch (...) {
		LogMessage("GetFFBEffectStatus: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT GetSupportedFFBEffects(LPCSTR guidInstance, DWORD* mask) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!mask) {
			return E_POINTER;
		}
		*mask = 0;
		if (!guidInstance || !IsValidGUIDString(guidInstance)) {
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			return E_FAIL;
		}
		_DeviceEnumeratedEffects[GUIDString].clear();
		HRESULT hr = _ActiveDevices[GUIDString]->EnumEffects(&_EnumFFBEffectsCallback, &GUIDString, DIEFT_ALL);
		if (FAILED(hr)) {
			LogMessage("GetSupportedFFBEffects: Failed to enumerate effects: 0x%08X", hr);
			return hr;
		}
		for (const auto& info : _DeviceEnumeratedEffects[GUIDString]) {
			for (int t = 0; t <= static_cast<int>(Effects::Type::CustomForce); t++) {
				if (info.guid == EffectTypeToGUID(static_cast<Effects::Type>(t))) {
					*mask |= (1u << t);
					break;
				}
			}
		}
		return S_OK;
	}
	catch (...) {
		LogMessage("GetSupportedFFBEffects: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT SetConstantForceDeadman(LPCSTR guidInstance, DWORD graceMs) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance || !IsValidGUIDString(guidInstance)) {
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("SetConstantForceDeadman: Device not found");
			return E_FAIL;
		}
		bool hasConstant = _DeviceFFBEffectControl.contains(GUIDString) && _DeviceFFBEffectControl[GUIDString].contains(Effects::Type::ConstantForce);
		if (graceMs == 0) {
			bool wasOn = DeadmanOn(GUIDString);
			_ConstantDeadman.erase(GUIDString);
			if (wasOn && hasConstant) { // back to the INFINITE effect of before
				_DeviceFFBEffectConfig[GUIDString][Effects::Type::ConstantForce].dwDuration = INFINITE;
				return SetEffectParameters("SetConstantForceDeadman", GUIDString, Effects::Type::ConstantForce, DIEP_DURATION | DIEP_START);
			}
			return S_OK;
		}
		ConstantDeadman& d = _ConstantDeadman[GUIDString];
		d.graceUs = graceMs * 1000;
		d.startUs = 0;
		LogMessage("SetConstantForceDeadman: grace %lu ms", static_cast<unsigned long>(graceMs));
		return S_OK;
	}
	catch (...) {
		LogMessage("SetConstantForceDeadman: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT GetEffectDynamicParams(LPCSTR guidInstance, Effects::Type effectType, DWORD* dynamicParams) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!dynamicParams) {
			return E_POINTER;
		}
		*dynamicParams = 0;
		if (!guidInstance || !IsValidGUIDString(guidInstance)) {
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			return E_FAIL;
		}
		_DeviceEnumeratedEffects[GUIDString].clear();
		HRESULT hr = _ActiveDevices[GUIDString]->EnumEffects(&_EnumFFBEffectsCallback, &GUIDString, DIEFT_ALL);
		if (FAILED(hr)) {
			LogMessage("GetEffectDynamicParams: Failed to enumerate effects: 0x%08X", hr);
			return hr;
		}
		GUID want = EffectTypeToGUID(effectType);
		for (const auto& info : _DeviceEnumeratedEffects[GUIDString]) {
			if (info.guid == want) {
				*dynamicParams = info.dwDynamicParams;
				return S_OK;
			}
		}
		return E_NOINTERFACE; // the device does not enumerate that effect
	}
	catch (...) {
		LogMessage("GetEffectDynamicParams: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT UpdateConstantForce(LPCSTR guidInstance, int magnitude)
{
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("UpdateConstantForce: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("UpdateConstantForce: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("UpdateConstantForce: Device not found");
			return E_FAIL;
		}
		if (!_DeviceFFBEffectControl[GUIDString].contains(Effects::Type::ConstantForce)) {
			LogMessage("UpdateConstantForce: ConstantForce effect not found");
			return E_ABORT;
		}
		auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][Effects::Type::ConstantForce];
		auto* cf = static_cast<DICONSTANTFORCE*>(effectConfig.lpvTypeSpecificParams);
		if (!cf) {
			LogMessage("UpdateConstantForce: Invalid constant force parameters");
			return E_POINTER;
		}
		int clamped = (magnitude > 10000) ? 10000 : (magnitude < -10000) ? -10000 : magnitude;
		cf->lMagnitude = clamped;
		DWORD flags = DIEP_TYPESPECIFICPARAMS;
		auto dm = _ConstantDeadman.find(GUIDString);
		if (dm != _ConstantDeadman.end() && dm->second.graceUs > 0) {
			ConstantDeadman& d = dm->second;
			uint64_t now = QpcMicroseconds();
			// not started yet, or no update for half the grace (the device may already have ended it), or an hour of play: start it again
			if (d.startUs == 0 || now - d.lastUpdateUs > d.graceUs / 2 || now - d.startUs > kDeadmanRestartUs) {
				d.startUs = now;
				effectConfig.dwDuration = d.graceUs;
				flags |= DIEP_DURATION | DIEP_START;
			}
			else {
				effectConfig.dwDuration = static_cast<DWORD>(now - d.startUs) + d.graceUs;
				flags |= DIEP_DURATION;
			}
			d.lastUpdateUs = now;
		}
		return SetEffectParameters("UpdateConstantForce", GUIDString, Effects::Type::ConstantForce, flags);
	}
	catch (const std::exception& e) {
		LogMessage("UpdateConstantForce: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("UpdateConstantForce: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT UpdatePeriodicForce(LPCSTR guidInstance, Effects::Type effectType, int magnitude, DWORD period, int offset)
{
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("UpdatePeriodicForce: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("UpdatePeriodicForce: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		if (effectType != Effects::Type::Sine &&
			effectType != Effects::Type::Square &&
			effectType != Effects::Type::Triangle &&
			effectType != Effects::Type::SawtoothUp &&
			effectType != Effects::Type::SawtoothDown) {
			LogMessage("UpdatePeriodicForce: Not a periodic effect type");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("UpdatePeriodicForce: Device not found");
			return E_FAIL;
		}
		if (!_DeviceFFBEffectControl[GUIDString].contains(effectType)) {
			LogMessage("UpdatePeriodicForce: Effect not found");
			return E_ABORT;
		}
		auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][effectType];
		auto* pe = static_cast<DIPERIODIC*>(effectConfig.lpvTypeSpecificParams);
		if (!pe) {
			LogMessage("UpdatePeriodicForce: Invalid periodic parameters");
			return E_POINTER;
		}
		int clampedOffset = (offset > 10000) ? 10000 : (offset < -10000) ? -10000 : offset;
		DWORD clampedMagnitude = (magnitude < 0) ? 0 : (magnitude > 10000) ? 10000 : magnitude;
		pe->dwMagnitude = clampedMagnitude;
		pe->lOffset = clampedOffset;
		pe->dwPeriod = period;
		return SetEffectParameters("UpdatePeriodicForce", GUIDString, effectType, DIEP_TYPESPECIFICPARAMS);
	}
	catch (const std::exception& e) {
		LogMessage("UpdatePeriodicForce: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("UpdatePeriodicForce: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT UpdateRampForce(LPCSTR guidInstance, int startMagnitude, int endMagnitude, DWORD durationMicroseconds)
{
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("UpdateRampForce: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("UpdateRampForce: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("UpdateRampForce: Device not found");
			return E_FAIL;
		}
		if (!_DeviceFFBEffectControl[GUIDString].contains(Effects::Type::RampForce)) {
			LogMessage("UpdateRampForce: RampForce effect not found");
			return E_ABORT;
		}
		auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][Effects::Type::RampForce];
		auto* rf = static_cast<DIRAMPFORCE*>(effectConfig.lpvTypeSpecificParams);
		if (!rf) {
			LogMessage("UpdateRampForce: Invalid ramp force parameters");
			return E_POINTER;
		}
		int clampedStart = (startMagnitude > 10000) ? 10000 : (startMagnitude < -10000) ? -10000 : startMagnitude;
		int clampedEnd = (endMagnitude > 10000) ? 10000 : (endMagnitude < -10000) ? -10000 : endMagnitude;
		if (durationMicroseconds == 0 || durationMicroseconds == INFINITE) {
			LogMessage("UpdateRampForce: duration must be finite and non-zero");
			return E_INVALIDARG;
		}
		effectConfig.dwDuration = durationMicroseconds;
		rf->lStart = clampedStart;
		rf->lEnd = clampedEnd;
		return SetEffectParameters("UpdateRampForce", GUIDString, Effects::Type::RampForce, DIEP_TYPESPECIFICPARAMS | DIEP_DURATION | DIEP_START);
	}
	catch (const std::exception& e) {
		LogMessage("UpdateRampForce: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("UpdateRampForce: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT UpdateConditionForce(LPCSTR guidInstance, Effects::Type effectType,
	int offset, int positiveCoefficient, int negativeCoefficient,
	DWORD positiveSaturation, DWORD negativeSaturation, int deadBand)
{
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("UpdateConditionForce: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("UpdateConditionForce: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		if (effectType != Effects::Type::Spring &&
			effectType != Effects::Type::Damper &&
			effectType != Effects::Type::Inertia &&
			effectType != Effects::Type::Friction) {
			LogMessage("UpdateConditionForce: Not a condition effect type");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("UpdateConditionForce: Device not found");
			return E_FAIL;
		}
		if (!_DeviceFFBEffectControl[GUIDString].contains(effectType)) {
			LogMessage("UpdateConditionForce: Effect not found");
			return E_ABORT;
		}
		auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][effectType];
		auto* cond = static_cast<DICONDITION*>(effectConfig.lpvTypeSpecificParams);
		if (!cond) {
			LogMessage("UpdateConditionForce: Invalid condition parameters");
			return E_POINTER;
		}
		int clampedOffset = (offset > 10000) ? 10000 : (offset < -10000) ? -10000 : offset;
		int clampedPosCoef = (positiveCoefficient > 10000) ? 10000 : (positiveCoefficient < -10000) ? -10000 : positiveCoefficient;
		int clampedNegCoef = (negativeCoefficient > 10000) ? 10000 : (negativeCoefficient < -10000) ? -10000 : negativeCoefficient;
		int clampedDeadBand = (deadBand > 10000) ? 10000 : (deadBand < 0) ? 0 : deadBand;
		DWORD clampedPosSat = (positiveSaturation > 10000) ? 10000 : positiveSaturation;
		DWORD clampedNegSat = (negativeSaturation > 10000) ? 10000 : negativeSaturation;
		int axisCount = static_cast<int>(effectConfig.cbTypeSpecificParams / sizeof(DICONDITION));
		for (int i = 0; i < axisCount; i++) {
			cond[i].lOffset = clampedOffset;
			cond[i].lPositiveCoefficient = clampedPosCoef;
			cond[i].lNegativeCoefficient = clampedNegCoef;
			cond[i].dwPositiveSaturation = clampedPosSat;
			cond[i].dwNegativeSaturation = clampedNegSat;
			cond[i].lDeadBand = clampedDeadBand;
		}
		return SetEffectParameters("UpdateConditionForce", GUIDString, effectType, DIEP_TYPESPECIFICPARAMS);
	}
	catch (const std::exception& e) {
		LogMessage("UpdateConditionForce: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("UpdateConditionForce: Unknown exception");
		return E_FAIL;
	}
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API HRESULT UpdateCustomForce(LPCSTR guidInstance, int* forceData, int sampleCount, DWORD samplePeriod)
{
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance || !forceData || sampleCount <= 0) {
			LogMessage("UpdateCustomForce: Invalid parameters");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("UpdateCustomForce: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("UpdateCustomForce: Device not found");
			return E_FAIL;
		}
		if (!_DeviceFFBEffectControl[GUIDString].contains(Effects::Type::CustomForce)) {
			LogMessage("UpdateCustomForce: CustomForce effect not found");
			return E_ABORT;
		}
		auto& effectConfig = _DeviceFFBEffectConfig[GUIDString][Effects::Type::CustomForce];
		auto* cf = static_cast<DICUSTOMFORCE*>(effectConfig.lpvTypeSpecificParams);
		if (!cf) {
			LogMessage("UpdateCustomForce: Invalid custom force parameters");
			return E_POINTER;
		}
		if (cf->cSamples != static_cast<DWORD>(sampleCount)) {
			LONG* fresh = new (std::nothrow) LONG[sampleCount];
			if (!fresh) return E_OUTOFMEMORY;
			delete[] cf->rglForceData;
			cf->rglForceData = fresh;
			cf->cSamples = sampleCount;
			LogMessage("UpdateCustomForce: Resized force data array to %d samples", sampleCount);
		}
		for (int i = 0; i < sampleCount; i++) {
			int clampedForce = (forceData[i] > 10000) ? 10000 : (forceData[i] < -10000) ? -10000 : forceData[i];
			cf->rglForceData[i] = clampedForce;
		}
		if (samplePeriod != 0) cf->dwSamplePeriod = samplePeriod; // 0 keeps the period taken from DIDEVCAPS at creation
		effectConfig.dwSamplePeriod = cf->dwSamplePeriod; // keep DIEFFECT and DICUSTOMFORCE periods in step
		if (auto playback = _CustomForcePlayback.find(GUIDString); playback != _CustomForcePlayback.end()) {
			std::lock_guard<std::mutex> lock(playback->second->mu);
			playback->second->samples.assign(cf->rglForceData, cf->rglForceData + cf->cSamples);
			playback->second->periodUs = PlaybackPeriodUs(cf->dwSamplePeriod);
			playback->second->lastSent = LONG_MIN; // the next tick sends the sample that is current after this edit
			return S_OK;
		}
		return SetEffectParameters("UpdateCustomForce", GUIDString, Effects::Type::CustomForce, DIEP_TYPESPECIFICPARAMS | DIEP_SAMPLEPERIOD);
	}
	catch (const std::exception& e) {
		LogMessage("UpdateCustomForce: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("UpdateCustomForce: Unknown exception");
		return E_FAIL;
	}
}
DIRECTINPUTFORCEFEEDBACK_API HRESULT StopAllFFBEffects(LPCSTR guidInstance) {
	std::lock_guard<std::recursive_mutex> apiLock(g_apiLock);
	try {
		if (!guidInstance) {
			LogMessage("StopAllFFBEffects: Invalid GUID (null)");
			return E_INVALIDARG;
		}
		if (!IsValidGUIDString(guidInstance)) {
			LogMessage("StopAllFFBEffects: Invalid GUID format: %s", guidInstance);
			SetLastErrorMessage("Invalid GUID format");
			return E_INVALIDARG;
		}
		std::string GUIDString(guidInstance);
		if (!_ActiveDevices.contains(GUIDString)) {
			LogMessage("StopAllFFBEffects: Device not found");
			return E_FAIL;
		}
		HRESULT hr = S_OK;
		DestroyFFBEffect(guidInstance, Effects::Type::ConstantForce);
		DestroyFFBEffect(guidInstance, Effects::Type::RampForce);
		DestroyFFBEffect(guidInstance, Effects::Type::Square);
		DestroyFFBEffect(guidInstance, Effects::Type::Sine);
		DestroyFFBEffect(guidInstance, Effects::Type::Triangle);
		DestroyFFBEffect(guidInstance, Effects::Type::SawtoothUp);
		DestroyFFBEffect(guidInstance, Effects::Type::SawtoothDown);
		DestroyFFBEffect(guidInstance, Effects::Type::Spring);
		DestroyFFBEffect(guidInstance, Effects::Type::Damper);
		DestroyFFBEffect(guidInstance, Effects::Type::Inertia);
		DestroyFFBEffect(guidInstance, Effects::Type::Friction);
		DestroyFFBEffect(guidInstance, Effects::Type::CustomForce);
		LogMessage("StopAllFFBEffects: All effects stopped");
		return S_OK;
	}
	catch (const std::exception& e) {
		LogMessage("StopAllFFBEffects: Exception: %s", e.what());
		return E_FAIL;
	}
	catch (...) {
		LogMessage("StopAllFFBEffects: Unknown exception");
		return E_FAIL;
	}
}
