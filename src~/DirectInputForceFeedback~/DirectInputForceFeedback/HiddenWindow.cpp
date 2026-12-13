#include "pch.h"
#include "DiInternal.h"

//////////////////////////////////////////////////////////////
// Hidden window owned by this DLL.
// SetCooperativeLevel needs a top-level window that belongs to the calling process and that outlives the
// acquisition, and WM_DEVICECHANGE is delivered to a window procedure. One owned window serves both
// (SDL's helper window follows the same pattern). It is created on the thread that first needs it, and
// that thread's message loop (Unity's or the WinForms one) dispatches its messages.
//////////////////////////////////////////////////////////////
static HWND g_hiddenWindow = nullptr;
static HDEVNOTIFY g_deviceNotification = nullptr;
static DWORD g_hiddenWindowThread = 0;
static const wchar_t* const kHiddenWindowClass = L"DirectInputForceFeedback.HiddenWindow";
static const GUID kGuidDevInterfaceHid = { 0x4D1E55B2, 0xF16F, 0x11CF, { 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };
extern "C" IMAGE_DOS_HEADER __ImageBase;
static HINSTANCE ThisModule() { return reinterpret_cast<HINSTANCE>(&__ImageBase); }

static LRESULT CALLBACK HiddenWindowProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
	if (message == WM_DEVICECHANGE) {
		if (wParam == DBT_DEVNODES_CHANGED || wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) {
			LogMessage("HiddenWindowProc: WM_DEVICECHANGE 0x%04X", static_cast<unsigned>(wParam));
			if (g_deviceCallback) {
				g_deviceCallback(static_cast<DBTEvents>(wParam));
			}
		}
		return TRUE;
	}
	return DefWindowProcW(hWnd, message, wParam, lParam);
}

HWND EnsureHiddenWindow() {
	if (g_hiddenWindow) return g_hiddenWindow;
	WNDCLASSEXW wc = {};
	wc.cbSize = sizeof(wc);
	wc.lpfnWndProc = HiddenWindowProc;
	wc.hInstance = ThisModule();
	wc.lpszClassName = kHiddenWindowClass;
	if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
		LogMessage("EnsureHiddenWindow: RegisterClassExW failed: %lu", GetLastError());
		return nullptr;
	}
	g_hiddenWindow = CreateWindowExW(0, kHiddenWindowClass, L"DirectInputForceFeedback", WS_OVERLAPPED,
		0, 0, 0, 0, nullptr, nullptr, ThisModule(), nullptr);
	if (!g_hiddenWindow) {
		LogMessage("EnsureHiddenWindow: CreateWindowExW failed: %lu", GetLastError());
		return nullptr;
	}
	g_hiddenWindowThread = GetCurrentThreadId();
	// DBT_DEVNODES_CHANGED is broadcast to every top-level window; registering for the HID interface class
	// adds DBT_DEVICEARRIVAL / DBT_DEVICEREMOVECOMPLETE for the devices DirectInput enumerates.
	DEV_BROADCAST_DEVICEINTERFACE_W filter = {};
	filter.dbcc_size = sizeof(filter);
	filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
	filter.dbcc_classguid = kGuidDevInterfaceHid;
	g_deviceNotification = RegisterDeviceNotificationW(g_hiddenWindow, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
	if (!g_deviceNotification) {
		LogMessage("EnsureHiddenWindow: RegisterDeviceNotificationW failed: %lu (DBT_DEVNODES_CHANGED broadcasts still arrive)", GetLastError());
	}
	LogMessage("EnsureHiddenWindow: hidden window created on thread %lu", g_hiddenWindowThread);
	return g_hiddenWindow;
}

void DestroyHiddenWindow() {
	if (g_deviceNotification) {
		UnregisterDeviceNotification(g_deviceNotification);
		g_deviceNotification = nullptr;
	}
	if (g_hiddenWindow) {
		// shortcut: DestroyWindow only works on the creating thread; a StopDirectInput from another thread
		// leaves the window until process exit, upgrade to a dedicated notification thread if a host needs that.
		// The handle is kept on failure so a later restart reuses it instead of creating a second window.
		if (DestroyWindow(g_hiddenWindow)) {
			g_hiddenWindow = nullptr;
			UnregisterClassW(kHiddenWindowClass, ThisModule());
		}
		else {
			LogMessage("DestroyHiddenWindow: DestroyWindow failed: %lu (created on thread %lu, called from %lu)",
				GetLastError(), g_hiddenWindowThread, GetCurrentThreadId());
		}
	}
}
