#include "pch.h"
#include "DiInternal.h"

extern "C" DIRECTINPUTFORCEFEEDBACK_API void UNITY_INTERFACE_API UnityPluginLoad(void* unityInterfaces) {
	g_UnityInitialized = true;
	LogMessage("UnityPluginLoad called");
	StartDirectInput();
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API void UNITY_INTERFACE_API UnityPluginUnload() {
	g_UnityInitialized = false;
	LogMessage("UnityPluginUnload called");
	StopDirectInput();
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API int UNITY_INTERFACE_API GetPluginVersion() {
	return 1;
}
extern "C" DIRECTINPUTFORCEFEEDBACK_API void InitializeForStandalone() {
	UnityPluginLoad(nullptr);
}
