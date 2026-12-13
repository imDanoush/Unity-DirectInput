#include "pch.h"
#include "DiInternal.h"

uint64_t QpcMicroseconds() {
	static const uint64_t freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (uint64_t)f.QuadPart; }();
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	uint64_t q = (uint64_t)now.QuadPart;
	return (q / freq) * 1000000ull + ((q % freq) * 1000000ull) / freq;
}
DWORD PlaybackPeriodUs(DWORD periodUs) {
	return periodUs < 1000 ? 1000 : periodUs;
}
static void CustomForcePlaybackThread(CustomForcePlayback* play) {
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
	HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	uint64_t origin = QpcMicroseconds();
	while (!play->stop.load(std::memory_order_acquire)) {
		LONG sample = 0;
		DWORD period = 1000;
		bool haveSample = false;
		{
			std::lock_guard<std::mutex> lock(play->mu);
			period = PlaybackPeriodUs(play->periodUs);
			if (!play->samples.empty()) {
				size_t index = (size_t)(((QpcMicroseconds() - origin) / period) % play->samples.size());
				sample = play->samples[index];
				play->currentIndex = (int)index;
				haveSample = true;
			}
		}
		if (haveSample && !play->stop.load(std::memory_order_acquire)) {
			std::unique_lock<std::recursive_mutex> api(g_apiLock, std::try_to_lock);
			if (api.owns_lock()) {
				LPDIRECTINPUTEFFECT effect = nullptr;
				bool send = false;
				{
					std::lock_guard<std::mutex> lock(play->mu);
					effect = play->effect;
					send = effect && sample != play->lastSent;
					if (send) play->constant.lMagnitude = sample;
				}
				if (send) {
					DIEFFECT param = {};
					param.dwSize = sizeof(DIEFFECT);
					param.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
					param.lpvTypeSpecificParams = &play->constant;
					HRESULT hr = effect->SetParameters(&param, DIEP_TYPESPECIFICPARAMS);
					std::lock_guard<std::mutex> lock(play->mu);
					if (SUCCEEDED(hr)) play->lastSent = sample;
				}
			}
		}
		if (play->stop.load(std::memory_order_acquire)) break;
		DWORD waitMs = period / 1000;
		if (waitMs == 0) waitMs = 1;
		if (timer) {
			LARGE_INTEGER due;
			due.QuadPart = -(LONGLONG)waitMs * 10000LL;
			SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
			HANDLE waits[2] = { play->stopEvent, timer };
			WaitForMultipleObjects(2, waits, FALSE, INFINITE);
		}
		else if (play->stopEvent) {
			WaitForSingleObject(play->stopEvent, waitMs);
		}
		else {
			Sleep(waitMs);
		}
	}
	if (timer) CloseHandle(timer);
}
void StopCustomForcePlayback(const std::string& guid) {
	auto it = _CustomForcePlayback.find(guid);
	if (it == _CustomForcePlayback.end()) return;
	CustomForcePlayback* play = it->second.get();
	play->stop.store(true, std::memory_order_release);
	if (play->stopEvent) SetEvent(play->stopEvent);
	{
		std::lock_guard<std::mutex> lock(play->mu);
		play->effect = nullptr;
	}
	if (play->thread.joinable()) play->thread.join();
	_CustomForcePlayback.erase(it);
}
// Returns S_OK after the constant-force playback is running. Returns nativeHr when that playback cannot be created.
HRESULT StartCustomForcePlayback(const std::string& GUIDString, LPDIRECTINPUTDEVICE8 device, DIEFFECT& effect, DICUSTOMFORCE* customForce, HRESULT nativeHr) {
	auto play = std::make_unique<CustomForcePlayback>();
	play->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!play->stopEvent) return nativeHr;
	play->periodUs = PlaybackPeriodUs(customForce->dwSamplePeriod);
	if (customForce->cSamples && customForce->rglForceData) {
		play->samples.assign(customForce->rglForceData, customForce->rglForceData + customForce->cSamples);
	}
	DIEFFECT download = effect;
	download.dwSamplePeriod = 0;
	download.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
	download.lpvTypeSpecificParams = &play->constant;
	LPDIRECTINPUTEFFECT fx = nullptr;
	HRESULT hr = device->CreateEffect(GUID_ConstantForce, &download, &fx, nullptr);
	if (FAILED(hr)) {
		LogMessage("CreateFFBEffect: Custom force playback constant effect failed: 0x%08X", hr);
		return nativeHr;
	}
	hr = fx->Start(1, 0);
	if (FAILED(hr)) {
		LogMessage("CreateFFBEffect: Custom force playback constant effect failed to start: 0x%08X", hr);
		fx->Release();
		return nativeHr;
	}
	play->effect = fx;
	play->nativeFailure = nativeHr;
	CustomForcePlayback* stable = play.get();
	_CustomForcePlayback[GUIDString] = std::move(play);
	_DeviceFFBEffectConfig[GUIDString][Effects::Type::CustomForce] = effect;
	_DeviceFFBEffectControl[GUIDString][Effects::Type::CustomForce] = fx;
	stable->thread = std::thread(CustomForcePlaybackThread, stable);
	LogMessage("CreateFFBEffect: Device rejected custom force 0x%08X. Playing %u samples every %u us as a constant force.",
		nativeHr, customForce->cSamples, stable->periodUs);
	return S_OK;
}
