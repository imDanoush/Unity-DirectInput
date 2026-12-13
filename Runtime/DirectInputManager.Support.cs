using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Collections.Concurrent;
using System.Linq;
using System.Security.Cryptography;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
#if UNITY_EDITOR
using UnityEditor.PackageManager;
#endif
#if UNITY_5_3_OR_NEWER
using UnityEngine;
#endif

namespace DirectInputManager
{
    // Helpers: WinErrors (HRESULT text), DIDiagnostics (load failures, no-FFB hints), Debouncer.
    //////////////////////////////////////////////////////////////
    // Utilities
    //////////////////////////////////////////////////////////////

    /// <summary>
    /// Helper class to print out user friendly system error codes.
    /// Taken from: https://stackoverflow.com/a/21174331/9053848
    /// </summary>
    public static class WinErrors
    {
        #region definitions
        [DllImport("kernel32.dll", SetLastError = true)]
        static extern IntPtr LocalFree(IntPtr hMem);

        // Unicode binds FormatMessageW: the ANSI export returns code-page bytes that do not decode as UTF-8 on non-English Windows.
        [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
        static extern int FormatMessage(FormatMessageFlags dwFlags, IntPtr lpSource, uint dwMessageId, uint dwLanguageId, ref IntPtr lpBuffer, uint nSize, IntPtr Arguments);

        [Flags]
        private enum FormatMessageFlags : uint
        {
            FORMAT_MESSAGE_ALLOCATE_BUFFER = 0x00000100,
            FORMAT_MESSAGE_IGNORE_INSERTS = 0x00000200,
            FORMAT_MESSAGE_FROM_SYSTEM = 0x00001000,
            FORMAT_MESSAGE_ARGUMENT_ARRAY = 0x00002000,
            FORMAT_MESSAGE_FROM_HMODULE = 0x00000800,
            FORMAT_MESSAGE_FROM_STRING = 0x00000400,
        }
        #endregion

        /// <summary>
        /// Gets a user friendly string message for a system error code
        /// </summary>
        /// <param name="errorCode">System error code</param>
        /// <returns>Error string</returns>
        public static string GetSystemMessage(int errorCode)
        {
            try
            {
                IntPtr lpMsgBuf = IntPtr.Zero;

                int dwChars = FormatMessage(
                    FormatMessageFlags.FORMAT_MESSAGE_ALLOCATE_BUFFER | FormatMessageFlags.FORMAT_MESSAGE_FROM_SYSTEM | FormatMessageFlags.FORMAT_MESSAGE_IGNORE_INSERTS,
                    IntPtr.Zero,
                    (uint)errorCode,
                    0, // Default language
                    ref lpMsgBuf,
                    0,
                    IntPtr.Zero);
                if (dwChars == 0)
                {
                    // Handle the error.
                    int le = Marshal.GetLastWin32Error();
                    return "Unable to get error code string from System - Error " + le.ToString();
                }

                string sRet = Marshal.PtrToStringUni(lpMsgBuf);

                // Free the buffer.
                lpMsgBuf = LocalFree(lpMsgBuf);
                return sRet;
            }
            catch (Exception e)
            {
                return "Unable to get error code string from System -> " + e.ToString();
            }
        }

        /// <summary>
        /// Describes an HRESULT: DirectInput codes by name (FormatMessage does not know them), then the system message.
        /// </summary>
        public static string Describe(int hr) => Describe(hr, null);

        /// <summary>
        /// Like Describe(int), naming E_ACCESSDENIED by the call that returned it: DirectInput uses the one value
        /// for DIERR_OTHERAPPHASPRIO, DIERR_READONLY and DIERR_HANDLEEXISTS.
        /// </summary>
        public static string Describe(int hr, string operation)
        {
            string name = hr switch
            {
                0 => "DI_OK",
                1 => "S_FALSE (DI_NOEFFECT / DI_NOTATTACHED / DI_PROPNOEFFECT)",
                2 => "DI_POLLEDDEVICE (the device is polled)",
                3 => "DI_DOWNLOADSKIPPED (parameters stored but not sent to the device)",
                4 => "DI_EFFECTRESTARTED",
                8 => "DI_TRUNCATED (some parameters were beyond the device's capabilities and were clipped)",
                0xC => "DI_TRUNCATEDANDRESTARTED (parameters clipped and the effect restarted)",
                unchecked((int)0x8000000A) => "E_PENDING (data is not yet available)",
                unchecked((int)0x80004001) => "DIERR_UNSUPPORTED (E_NOTIMPL)",
                unchecked((int)0x80004002) => "DIERR_NOINTERFACE (E_NOINTERFACE)",
                unchecked((int)0x80004003) => "E_POINTER",
                unchecked((int)0x80004004) => "E_ABORT (DLL: effect already exists or was never created)",
                unchecked((int)0x80004005) => "DIERR_GENERIC (E_FAIL; DLL: device not attached, device has no force-feedback actuators (FFB driver or vendor software missing?), or internal error)",
                unchecked((int)0x80040154) => "DIERR_DEVICENOTREG (device, instance or effect not registered with DirectInput)",
                unchecked((int)0x80070002) => "DIERR_NOTFOUND / DIERR_OBJECTNOTFOUND",
                unchecked((int)0x80070005) => operation == null || operation == "SetAutocenter"
                    ? "DIERR_OTHERAPPHASPRIO / DIERR_READONLY / DIERR_HANDLEEXISTS (E_ACCESSDENIED)"
                    : "DIERR_OTHERAPPHASPRIO (E_ACCESSDENIED; another application has priority)",
                unchecked((int)0x80070006) => "E_HANDLE",
                unchecked((int)0x8007000E) => "DIERR_OUTOFMEMORY (E_OUTOFMEMORY)",
                unchecked((int)0x80070077) => "DIERR_BADDRIVERVER (incompatible driver version or incomplete driver components)",
                unchecked((int)0x8007047E) => "DIERR_OLDDIRECTINPUTVERSION (a newer DirectInput is required)",
                unchecked((int)0x80070481) => "DIERR_BETADIRECTINPUTVERSION (a pre-release DirectInput is installed)",
                unchecked((int)0x800704DF) => "DIERR_ALREADYINITIALIZED",
                unchecked((int)0x8007000C) => "DIERR_NOTACQUIRED",
                unchecked((int)0x80070015) => "DIERR_NOTINITIALIZED",
                unchecked((int)0x8007001E) => "DIERR_INPUTLOST",
                unchecked((int)0x80070057) => "DIERR_INVALIDPARAM (E_INVALIDARG)",
                unchecked((int)0x800700AA) => "DIERR_ACQUIRED",
                unchecked((int)0x80070490) => "ERROR_NOT_FOUND",
                unchecked((int)0x80040200) => "DIERR_INSUFFICIENTPRIVS",
                unchecked((int)0x80040201) => "DIERR_DEVICEFULL",
                unchecked((int)0x80040202) => "DIERR_MOREDATA",
                unchecked((int)0x80040203) => "DIERR_NOTDOWNLOADED",
                unchecked((int)0x80040204) => "DIERR_HASEFFECTS",
                unchecked((int)0x80040205) => "DIERR_NOTEXCLUSIVEACQUIRED",
                unchecked((int)0x80040206) => "DIERR_INCOMPLETEEFFECT",
                unchecked((int)0x80040207) => "DIERR_NOTBUFFERED",
                unchecked((int)0x80040208) => "DIERR_EFFECTPLAYING",
                unchecked((int)0x80040209) => "DIERR_UNPLUGGED",
                unchecked((int)0x8004020A) => "DIERR_REPORTFULL",
                unchecked((int)0x8004F300) => "DIERR_NOWINDOWHANDLE (DLL could not create its hidden window)",
                unchecked((int)0x8004F301) => "DIERR_UNITYNOTINITIALIZED (plugin load callback has not run)",
                _ when (hr & 0xFFFFFF00) == 0x80040300 => $"DIERR_DRIVERFIRST+{hr & 0xFF} (defined by the device's driver)",
                _ when (hr & 0xFFFF0000) == 0xC0110000 => $"HID error 0x{hr & 0xFFFF:x4} (reported by the device's HID driver)",
                _ => null,
            };
            string text = name != null ? name : GetSystemMessage(hr).Trim();
            return $"0x{hr:x8} {text}";
        }

        /// <summary>Plain-language next step for an HRESULT returned by a DIManager operation, or null when there is none to give.</summary>
        internal static string Hint(int hr, string operation)
        {
            switch (unchecked((uint)hr))
            {
                case 0x80070005: return operation == "SetAutocenter" ? "The device refused the change; another program may be controlling it."
                        : "Another program is using this device exclusively, for example another game or the wheel vendor's tuning or telemetry app. Close it, then reconnect the device or restart this application.";
                case 0x8007001E: case 0x8007000C: case 0x80040209:
                    return "The device was unplugged, switched off or taken over by another program. Reconnect it; input resumes when it is back.";
                case 0x80004005:
                    if (operation == "CreateDevice") { return "The device may have been unplugged since it was listed. Reconnect it and try again."; }
                    if (operation == "CreateFFBEffect") { return "The device reported no force-feedback axes, or its driver failed. This usually means the wheel's vendor driver or software is not installed or running, or the wheel is in a console or compatibility mode."; }
                    return "The device may be disconnected, or DirectInput is not started.";
                case 0x80040201: return "The device has no room for another effect. Disable effects you do not need.";
                case 0x80004001: return "This device or its driver does not support this effect or operation.";
                case 0x80040206: return "The driver rejected the effect as incomplete (for example, no force-feedback axis).";
                case 0x80040205: return "Force feedback needs exclusive access to the device, which this application does not have now. Another program may be holding it.";
                case 0x80040208: return "This device cannot change an effect while it is playing.";
                case 0x80040203: return "The effect is no longer on the device (for example after a reset or reconnect). Disable and enable the effect again.";
                case 0x80070057: return "A parameter is outside the range this device or call accepts.";
                case 0x80004004: return operation == "CreateFFBEffect" ? "The effect already exists on this device." : "The effect has not been created on this device. Call EnableFFBEffect first.";
                case 3: return "The new values were stored but not sent to the device because it is not exclusively acquired, so the device did not receive them.";
                case 8: case 0xC: return "Some values were beyond what the device supports and were clipped, so the force differs from what was requested.";
                case 0x8007047E: case 0x80070481: return "DirectInput on this PC does not match what the plugin needs. Update Windows.";
                case 0x80070077: return "The device's driver is incompatible or incomplete. Reinstall the device's driver.";
                case 0x80040154: return "The device or effect is not registered with DirectInput. Reinstall the device's driver.";
                case 0x8007000E: return "Windows ran out of memory for DirectInput. Close other programs and restart.";
                case 0x80070015: return "DirectInput is not started. Call DIManager.Initialize first.";
                case 0x80070490: return "Call EnumerateDevices first, or reconnect the device.";
                case 0x8004F301: return "Unity did not run the plugin's load callback. This usually means DirectInputForceFeedback.dll is not imported as a native plugin for this platform: check its import settings (Editor and Standalone Windows x86_64), then restart the Editor.";
            }
            if ((hr & 0xFFFFFF00) == 0x80040300) { return "The meaning of this code is defined by the device's driver. Check the vendor's driver and firmware versions."; }
            if ((hr & 0xFFFF0000) == 0xC0110000) { return "The device's HID driver rejected the request. Check the vendor's driver and firmware versions."; }
            return null;
        }

        public static string PtrToStringUTF8(IntPtr ptr) //by Risto-Paasivirta
        {
            int len = 0;
            while (Marshal.ReadByte(ptr, len) != 0) ++len;
            if (len == 0) return "";
            byte[] array = new byte[len];
            Marshal.Copy(ptr, array, 0, len);
            return Encoding.UTF8.GetString(array);
        }
    }

    /// <summary>
    /// Plain-language diagnosis for what DirectInput itself cannot report: why the plugin did not load,
    /// and the likely reason a wheel shows no force feedback. The mappings are pure so they can be tested anywhere.
    /// </summary>
    internal static class DIDiagnostics
    {
        internal enum LoadFailure { NotWindows, Not64Bit, Arm64, OldDll, FileMissing, DependencyMissing, WrongFormat, NotLoadedByEngine, Other }

        // Imports of DirectInputForceFeedback.dll that are not always present (objdump of the shipped DLL).
        internal static readonly string[] Dependencies = { "VCRUNTIME140.dll", "VCRUNTIME140_1.dll", "MSVCP140.dll", "dinput8.dll" };

        internal static LoadFailure ClassifyLoadFailure(bool isWindows, bool is64Bit, bool isArm64, bool entryPointMissing, bool fileFound, int loadError)
        {
            if (!isWindows) { return LoadFailure.NotWindows; }
            if (!is64Bit) { return LoadFailure.Not64Bit; }
            if (isArm64) { return LoadFailure.Arm64; }
            if (entryPointMissing) { return LoadFailure.OldDll; }
            if (!fileFound) { return LoadFailure.FileMissing; }
            if (loadError == 0) { return LoadFailure.NotLoadedByEngine; }
            if (loadError == 126) { return LoadFailure.DependencyMissing; } // ERROR_MOD_NOT_FOUND: the DLL or one of its imports
            if (loadError == 193) { return LoadFailure.WrongFormat; }      // ERROR_BAD_EXE_FORMAT
            return LoadFailure.Other;
        }

        internal static (DirectInputNotificationSeverity severity, string title, string details) ExplainLoadFailure(
            LoadFailure kind, string[] searched, string path, int loadError, string missingDependency, string exceptionText)
        {
            const string Dll = "DirectInputForceFeedback.dll";
            var error = DirectInputNotificationSeverity.Error;
            switch (kind)
            {
                case LoadFailure.NotWindows:
                    return (DirectInputNotificationSeverity.Warning, "DirectInput works only on Windows",
                        $"{Dll} is a Windows x64 plugin, so wheel input and force feedback are off on this platform.");
                case LoadFailure.Not64Bit:
                    return (error, "The DirectInput plugin needs a 64-bit process",
                        $"{Dll} is x64 only and cannot load into this 32-bit process.\nWhat to do: build for Windows x86_64.");
                case LoadFailure.Arm64:
                    return (error, "The DirectInput plugin cannot load in an Arm64 process",
                        $"{Dll} is x64 only, and an Arm64 process can load only Arm64 DLLs.\nWhat to do: build or run the Windows x86_64 version.");
                case LoadFailure.OldDll:
                    return (error, $"{Dll} is older than this package's scripts",
                        $"The loaded DLL lacks an export the scripts call ({exceptionText}).\nWhat to do: replace Runtime/Plugins/DLL/{Dll} with a build of src~/DirectInputForceFeedback~ from this package version, then restart.");
                case LoadFailure.FileMissing:
                    return (error, $"{Dll} was not found",
                        $"Looked in: {(searched.Length == 0 ? "(no known location)" : string.Join(", ", searched))}.\nWhat to do: reinstall the package or rebuild the game, and check that antivirus software did not quarantine the DLL.");
                case LoadFailure.DependencyMissing:
                    if (missingDependency == null)
                    {
                        return (error, $"{Dll} could not load one of its dependencies",
                            $"Windows reported error 126 for {path}, but {string.Join(", ", Dependencies)} all loaded.\nWhat to do: check the DLL's imports for another missing DLL.");
                    }
                    return (error, $"{missingDependency}, needed by the DirectInput plugin, is missing",
                        missingDependency.Equals("dinput8.dll", StringComparison.OrdinalIgnoreCase)
                            ? "dinput8.dll is DirectInput, part of Windows, and it could not be loaded.\nWhat to do: repair the Windows installation."
                            : $"{missingDependency} is part of the Microsoft Visual C++ runtime.\nWhat to do: install the Microsoft Visual C++ 2015-2022 Redistributable (x64), then restart.");
                case LoadFailure.WrongFormat:
                    return (error, $"{Dll} is not a valid x64 DLL",
                        $"Windows reported error 193 for {path}: the file is for another CPU architecture or is damaged.\nWhat to do: reinstall the package.");
                case LoadFailure.NotLoadedByEngine:
                    return (error, $"{Dll} exists but was not loaded",
                        $"{path} loads when tested directly ({exceptionText}).\nWhat to do: in the Editor, select the DLL and check that it is enabled for the Editor and Standalone Windows x86_64, then restart the Editor.");
                default:
                    return (error, $"{Dll} could not be loaded",
                        $"{(path == null ? "" : $"Windows error {loadError} for {path}: {WinErrors.GetSystemMessage(loadError).Trim()} ")}({exceptionText})");
            }
        }

        /// <summary>Diagnoses an exception from the first call into the plugin, probing the file and its dependencies on Windows.</summary>
        internal static (DirectInputNotificationSeverity severity, string title, string details) ExplainLoadFailure(Exception ex, string[] candidates)
        {
            // Any other exception came from inside a call into a loaded DLL, so a load diagnosis would mislead.
            if (!(ex is DllNotFoundException || ex is BadImageFormatException || ex is EntryPointNotFoundException))
            {
                return (DirectInputNotificationSeverity.Error, "DirectInput could not be started", $"{ex.GetType().Name}: {ex.Message}");
            }
            bool windows = RuntimeInformation.IsOSPlatform(OSPlatform.Windows);
            string path = null, missingDependency = null;
            int loadError = 0;
            bool probe = windows && IntPtr.Size == 8 && !(ex is EntryPointNotFoundException);
            foreach (string candidate in probe ? candidates : Array.Empty<string>()) { if (File.Exists(candidate)) { path = candidate; break; } }
            if (path != null)
            {
                loadError = TryLoad(path, 0x8); // LOAD_WITH_ALTERED_SEARCH_PATH: resolve imports next to the DLL, as the engine does
                if (loadError == 126) { missingDependency = Array.Find(Dependencies, d => TryLoad(d, 0) != 0); }
            }
            LoadFailure kind = ClassifyLoadFailure(windows, IntPtr.Size == 8, RuntimeInformation.ProcessArchitecture == Architecture.Arm64,
                ex is EntryPointNotFoundException, path != null, loadError);
            return ExplainLoadFailure(kind, candidates, path, loadError, missingDependency, $"{ex.GetType().Name}: {ex.Message}");
        }

        [DllImport("kernel32.dll", EntryPoint = "LoadLibraryExW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
        static extern IntPtr LoadLibraryEx(string fileName, IntPtr reserved, uint flags);

        [DllImport("kernel32.dll")]
        static extern bool FreeLibrary(IntPtr module);

        [DllImport("kernel32.dll")]
        static extern uint SetErrorMode(uint mode);

        // 0 when the module loads (it is released again), else the Win32 error.
        static int TryLoad(string module, uint flags)
        {
            uint previous = SetErrorMode(0x0001); // SEM_FAILCRITICALERRORS: no system dialog, as the engine's own loader does
            try
            {
                IntPtr handle = LoadLibraryEx(module, IntPtr.Zero, flags);
                if (handle == IntPtr.Zero) { return Marshal.GetLastWin32Error(); }
                FreeLibrary(handle);
                return 0;
            }
            finally { SetErrorMode(previous); }
        }

        /// <summary>USB VID and PID from DIDEVICEINSTANCE.guidProduct: Data1 is MAKELONG(VID, PID) when Data4 spells "PIDVID".</summary>
        internal static bool TryGetVidPid(string guidProduct, out ushort vid, out ushort pid)
        {
            vid = pid = 0;
            if (guidProduct == null || guidProduct.Length != 38 || !guidProduct.EndsWith("-504944564944}", StringComparison.OrdinalIgnoreCase)) { return false; }
            if (!uint.TryParse(guidProduct.Substring(1, 8), NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint data1)) { return false; }
            vid = (ushort)data1;
            pid = (ushort)(data1 >> 16);
            return true;
        }

        /// <summary>Wheel vendors whose devices commonly need vendor software for force feedback; null for others.</summary>
        internal static string VendorName(ushort vid) => vid switch
        {
            0x046D => "Logitech",
            0x044F => "Thrustmaster",
            0x0EB7 => "Fanatec",
            0x346E => "Moza",
            0x3416 => "Cammus",
            0x2433 => "Asetek",
            _ => null,
        };

        // Vendor-specific likely causes. Vendor software requirements are unverified, so they are worded as things to check.
        internal static string VendorHint(ushort vid) => vid switch
        {
            0x046D => "For Logitech wheels: check that G HUB or Logitech Gaming Software is installed and running.",
            0x044F => "For Thrustmaster wheels: check that Thrustmaster's force feedback driver is installed and that the base is set to its PC mode.",
            0x0EB7 => "For Fanatec wheels: check that the Fanatec driver is installed and that the base is in PC mode.",
            _ when VendorName(vid) != null => $"For {VendorName(vid)} bases: check that the vendor's driver or software is installed and that force feedback is not turned off in it.",
            _ => null,
        };

        // Wheel vendors' accessories enumerate as joysticks of their own (T500 RS Gear Shift: VID 044F PID B660) and never had a motor.
        internal static bool IsAccessory(string productName)
        {
            if (string.IsNullOrEmpty(productName)) { return false; }
            foreach (string word in new[] { "shift", "pedal", "handbrake", "hand brake", "button box", "clutch" })
                if (productName.IndexOf(word, StringComparison.OrdinalIgnoreCase) >= 0) { return true; }
            return false;
        }

        /// <summary>
        /// A HEURISTIC hint for a device that looks like a wheel (or a joystick from a wheel vendor) but enumerates without
        /// force feedback; null when no hint applies. It names likely causes, never a confirmed one.
        /// </summary>
        internal static string NoForceFeedbackNote(DeviceInfo device)
        {
            if (device.FFBCapable) { return null; }
            if (IsAccessory(device.productName)) { return null; } // a shifter, pedals, a handbrake: no force feedback is normal, whatever their vendor
            uint type = device.deviceType & 0xFF; // DI8DEVTYPE_*
            bool hasVidPid = TryGetVidPid(device.guidProduct, out ushort vid, out ushort pid);
            bool wheelVendor = hasVidPid && VendorName(vid) != null;
            if (type != 0x16 && !((type == 0x14 || type == 0x17) && wheelVendor)) { return null; } // DRIVING; JOYSTICK or FLIGHT from a wheel vendor
            return $"Device: {device.productName} {device.guidInstance}{(hasVidPid ? $", VID {vid:X4} PID {pid:X4}" : "")}\n" +
                "Windows does not report force feedback for this device. If it has force feedback, this usually means the wheel's vendor driver or software " +
                "is not installed or not running, or the wheel is in a console or compatibility mode. " +
                (hasVidPid ? VendorHint(vid) + " " : "") + "These are likely causes, not a confirmed diagnosis.";
        }
    }

    /// <summary>
    /// Only execute an Action after it hasn't been called for a timeout period <br/>
    /// Setup: private static Debouncer DebouncerName = new Debouncer(300); // 300ms<br/>
    /// Invocation: DebouncerName.Debounce(() => { Console.WriteLine("Executed"); });<br/>
    /// Source: https://stackoverflow.com/a/47933557/3055031 (Modifed)
    /// </summary>
    public class Debouncer
    {
        private List<CancellationTokenSource> CancelTokens;
        private readonly int TimeoutMs;
        private readonly object _lockThis;                    // Use a locking object to prevent the debouncer to trigger again while the func is still running

        public Debouncer(int timeoutMs = 300)
        {
            this.TimeoutMs = timeoutMs;
            CancelTokens = new List<CancellationTokenSource>();
            _lockThis = new object();
        }

        public void Debounce(Action TargetAction)
        {
            CancelAllTokens();                                                 // Cancel existing Tokens Each invocation
            var tokenSource = new CancellationTokenSource();                   // Token for this invocation
            lock (_lockThis) { CancelTokens.Add(tokenSource); }                // Safely add this Token to the list
            // Run the action on the caller's synchronization context (Unity main thread, WinForms UI thread).
            // A thread without one (plain console host) must not throw inside a native callback, so fall back to the pool.
            TaskScheduler scheduler = SynchronizationContext.Current != null ? TaskScheduler.FromCurrentSynchronizationContext() : TaskScheduler.Default;
            Task.Delay(TimeoutMs, tokenSource.Token).ContinueWith(task =>
            {    // (Note: All Tasks continue)
                if (!tokenSource.IsCancellationRequested)
                {                      // if this is the task that hasn't been canceled
                    CancelAllTokens();                                             // Clear
                    CancelTokens = new List<CancellationTokenSource>();            // Empty List
                    lock (_lockThis) { TargetAction(); }                           // Excute Action
                }
            }, scheduler);
        }

        private void CancelAllTokens()
        {
            lock (_lockThis)
            {
                foreach (var token in CancelTokens)
                {
                    if (!token.IsCancellationRequested) { token.Cancel(); }
                }
            }
        }
    }
}
