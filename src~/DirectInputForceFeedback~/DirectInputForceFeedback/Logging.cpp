#include "pch.h"
#include "DiInternal.h"

// One WriteFile of a short line, opened FILE_APPEND_DATA, so the explorer can append the same file.
// Opt-in: the explorer sets DI_DEBUG_LOG=1 before loading this DLL. Unity stays quiet.
static void AppendDebugLog(const char* line) {
	char flag[2];
	if (GetEnvironmentVariableA("DI_DEBUG_LOG", flag, sizeof(flag)) != 1 || flag[0] != '1') return;
	char root[MAX_PATH];
	DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", root, MAX_PATH);
	if (n == 0 || n >= MAX_PATH) return;
	char dir[MAX_PATH];
	if (snprintf(dir, sizeof(dir), "%s\\DirectInputForceFeedback", root) < 0) return;
	CreateDirectoryA(dir, nullptr);
	char path[MAX_PATH];
	if (snprintf(path, sizeof(path), "%s\\debug.log", dir) < 0) return;
	HANDLE file = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return;
	SYSTEMTIME st;
	GetLocalTime(&st);
	char stamped[1280];
	int len = snprintf(stamped, sizeof(stamped), "%02u:%02u:%02u.%03u  %s\r\n",
		st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, line);
	if (len > 0) {
		DWORD written = 0;
		DWORD bytes = static_cast<DWORD>(len < static_cast<int>(sizeof(stamped)) ? len : sizeof(stamped) - 1);
		WriteFile(file, stamped, bytes, &written, nullptr);
	}
	CloseHandle(file);
}
void LogMessage(const char* format, ...) {
	char buffer[1024];
	va_list args;
	va_start(args, format);
	vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	OutputDebugStringA(buffer);
	OutputDebugStringA("\n");
	AppendDebugLog(buffer);
}
void SetLastErrorMessage(const char* message) {
	g_LastErrorMessage = message;
}
