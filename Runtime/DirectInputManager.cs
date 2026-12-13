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
    // DIManager is one partial class split by job. This file = start-up, the device list, attach / destroy,
    // stop; DirectInputManager.State / .HotPlug / .Effects / .Capabilities / .Reports / .Overloads.cs = the other jobs;
    // .Native.cs = the P/Invoke class, .Support.cs = WinErrors / DIDiagnostics / Debouncer, .Types.cs = the API's types.
    public partial class DIManager
    {
        // Define all callback delegates at class level with proper attributes
        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        private delegate void DeviceChangeCallback(DBTEvents DBTEvent);

        // Static delegate instances to prevent garbage collection
#pragma warning disable IDE0079 // Remove unnecessary suppression
#pragma warning disable IDE0052 // Remove unread private members
        private static Native.DeviceChangeCallback s_deviceChangeCallback;
#pragma warning restore IDE0052 // Remove unread private members
#pragma warning restore IDE0079 // Remove unnecessary suppression


        //////////////////////////////////////////////////////////////
        // Cross Platform "Macros" - Allows lib to work in Visual Studio & Unity
        //////////////////////////////////////////////////////////////
#if UNITY_5_3_OR_NEWER
        /// <summary>Kept for the samples: the same switch as DirectInputLogger.Enabled (on-screen notifications).</summary>
        public static bool showLogsRuntime { get => DirectInputLogger.Enabled; set => DirectInputLogger.Enabled = value; }

        private static uint ClampAgnostic(uint value, uint min, uint max) => (uint)Mathf.Clamp(value, min, max);
        private static int ClampAgnostic(int value, int min, int max) => Mathf.Clamp(value, min, max);

        // Where reports go (Console once, plus the on-screen card). Internal so tests can observe reports.
        internal static Action<DirectInputNotificationSeverity, string, string> Reporter = DirectInputLogger.Report;
#else
        private static uint ClampAgnostic(uint value, uint min, uint max) => Math.Clamp(value, min, max);
        private static int ClampAgnostic(int value, int min, int max) => Math.Clamp(value, min, max);
        internal static Action<DirectInputNotificationSeverity, string, string> Reporter =
            (severity, title, details) => System.Diagnostics.Debug.WriteLine($"[DirectInput] {severity}: {title}\n{details}");
#endif

#if UNITY_EDITOR
        // In edit mode the Editor self-check reports an Initialize failure once, with the plugin asset as context.
        private static bool ReportInitFailures => UnityEditor.EditorApplication.isPlayingOrWillChangePlaymode;
#else
        private static bool ReportInitFailures => true;
#endif

        //////////////////////////////////////////////////////////////
        // Private Variables - For Internal use
        //////////////////////////////////////////////////////////////

        private static bool _isInitialized = false;               // is DIManager ready
        private static DeviceInfo[] _devices = Array.Empty<DeviceInfo>(); // Hold data for devices plugged in
        private static readonly Dictionary<string, ActiveDeviceInfo> _activeDevices = new(); // Hold data for devices actively attached

        //////////////////////////////////////////////////////////////
        // Public Variables
        //////////////////////////////////////////////////////////////
        public static bool IsInitialized { get => _isInitialized; }
        public static DeviceInfo[] Devices { get => _devices; }
        public static Dictionary<string, ActiveDeviceInfo> ActiveDevices { get => _activeDevices; }

        //////////////////////////////////////////////////////////////
        // Methods
        //////////////////////////////////////////////////////////////

        /// <summary>
        /// Initializes DirectInput<br/><br/>
        /// </summary>
        /// <returns>
        /// True if sucessful or DI already initialized<br/>
        /// False if failed
        /// </returns>
        public static bool Initialize()
        {
            if (_isInitialized) { return _isInitialized; }
            int hr;
            try
            {
#if !UNITY_5_3_OR_NEWER
                Native.InitializeForStandalone();
#endif
                hr = Native.StartDirectInput();
                if (hr >= 0)
                {
                    s_deviceChangeCallback = OnDeviceChange;
                    Native.SetDeviceChangeCallback(s_deviceChangeCallback);
                    // The DLL outlives a Unity domain reload; a pointer to a collected delegate would crash on the next hot-plug.
                    AppDomain.CurrentDomain.DomainUnload += (sender, args) => Native.SetDeviceChangeCallback(null);
                }
            }
            catch (Exception ex) // DllNotFoundException hides the cause (missing file, missing VC++ runtime, wrong CPU), so probe it
            {
                var (severity, title, details) = DIDiagnostics.ExplainLoadFailure(ex, PluginCandidatePaths());
                return FailInit(ex.HResult, severity, title, details);
            }
            if (hr < 0) { return FailInit(hr, DirectInputNotificationSeverity.Error, "DirectInput could not be started", Details("StartDirectInput", hr, null, null)); }
            Check("Initialize", hr); // reports recovery when an earlier attempt failed
            return _isInitialized = true;
        }

        private static bool FailInit(int hr, DirectInputNotificationSeverity severity, string title, string details)
        {
            LastHResult = hr;
            LastError = title + "\n" + details;
            if (ReportInitFailures && !Seen("Initialize", null, null, hr, out _))
            {
                Remember("Initialize", null, null, hr, LastError);
                Reporter(severity, title, details);
            }
            return _isInitialized = false;
        }

        // Where the plugin should be, for the load-failure probe.
        private static string[] PluginCandidatePaths()
        {
#if UNITY_EDITOR
            string asset = UnityEditor.AssetDatabase.GUIDToAssetPath("fa5394ba60c8227438c47b1d0d16805c"); // Runtime/Plugins/DLL/DirectInputForceFeedback.dll
            if (string.IsNullOrEmpty(asset)) { return Array.Empty<string>(); }
            var package = UnityEditor.PackageManager.PackageInfo.FindForAssetPath(asset); // "Packages/..." is virtual: map it to the package folder
            return new[] { package != null ? Path.Combine(package.resolvedPath, asset.Substring(package.assetPath.Length + 1)) : Path.GetFullPath(asset) };
#elif UNITY_5_3_OR_NEWER
            // Unconfirmed: Windows players keep plugins in <Game>_Data/Plugins/x86_64 (older layouts: Plugins).
            return new[] { Path.Combine(Application.dataPath, "Plugins", "x86_64", Native.DLLFile), Path.Combine(Application.dataPath, "Plugins", Native.DLLFile) };
#else
            return new[] { Path.Combine(AppContext.BaseDirectory, Native.DLLFile) };
#endif
        }

        private static readonly object _enumerateLock = new object();
        private static int s_enumOutcome = -2;                               // -2 not yet, 0 no devices, 1 devices; guarded by _enumerateLock
        private static readonly HashSet<string> s_ffbNoted = new HashSet<string>(); // devices already given the no-FFB hint

        /// <summary>
        /// Fetch currently available devices and populate DIManager.devices<br/>
        /// </summary>
        public static void EnumerateDevices() => EnumerateDevices(true);

        // reportOutcome false skips the "no controller" and no-FFB notes: the Editor re-enumerates on every script compile.
        internal static void EnumerateDevices(bool reportOutcome)
        {
            // The native list stays valid only until the next EnumerateDevices call, so the read must not overlap another one.
            lock (_enumerateLock)
            {
                IntPtr ptrDevices = Native.EnumerateDevices(out int deviceCount); // Returns pointer to list of devices and how many are available

                if (deviceCount < 0)
                {
                    // A failed enumeration is not "no devices": keep the old list so a rescan does not detach every device.
                    LastHResult = E_FAIL;
                    LastError = "EnumerateDevices failed: DirectInput could not list the game controllers";
                    if (!Seen("EnumerateDevices", null, null, E_FAIL, out _))
                    {
                        Remember("EnumerateDevices", null, null, E_FAIL, LastError);
                        Reporter(DirectInputNotificationSeverity.Error, "Game controllers could not be listed",
                            "DirectInput's device enumeration failed, so the device list was left as it was." + PluginMessageLine() +
                            "\nWhat to do: reconnect the controllers. If this keeps happening, restart the game.");
                    }
                    return;
                }
                Forget("EnumerateDevices", null, null, out _);

                // Fill a local array and publish it once: another thread may read Devices while this runs.
                DeviceInfo[] devices = deviceCount > 0 ? new DeviceInfo[deviceCount] : Array.Empty<DeviceInfo>();
                int deviceSize = Marshal.SizeOf(typeof(DeviceInfo)); // Size of each Device entry
                for (int i = 0; i < deviceCount; i++)
                {
                    devices[i] = Marshal.PtrToStructure<DeviceInfo>(ptrDevices + i * deviceSize); // Transform the Ptr into a C# instance of DeviceInfo
                }
                _devices = devices;
                if (!reportOutcome) { return; }

                int outcome = deviceCount == 0 ? 0 : 1;
                if (outcome == 0 && s_enumOutcome != 0)
                {
                    Reporter(DirectInputNotificationSeverity.Info, "No DirectInput game controller found",
                        "What to do: connect and switch on the wheel or controller. If it is connected, check that its driver is installed and that it is in PC mode, not a console mode.");
                }
                s_enumOutcome = outcome;
                foreach (DeviceInfo device in devices)
                {
                    string note = DIDiagnostics.NoForceFeedbackNote(device);
                    if (note != null && s_ffbNoted.Add(device.guidInstance)) { Reporter(DirectInputNotificationSeverity.Warning, $"No force feedback on {device.productName}", note); }
                }
            }
        }

        public static async Task EnumerateDevicesAsync()
        {
            Task enumDevicesTask = Task.Run(EnumerateDevices);
            Task warningTimeout = Task.Delay(1000);

            if (warningTimeout == await Task.WhenAny(enumDevicesTask, warningTimeout))
            {
                Reporter(DirectInputNotificationSeverity.Warning, "Controller scan is taking longer than 1 second",
                    "DirectInput device enumeration is slow. A device or its driver may be busy; the scan continues.");
            }
            await enumDevicesTask; // also surfaces an exception from a scan that failed before the timeout
        }

        /// <summary>
        /// Attach to Device, ready to get state/ForceFeedback<br/><br/>
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Device was attached
        /// </returns>
        public static bool Attach(string guidInstance)
        {
            if (_activeDevices.ContainsKey(guidInstance)) { return true; } // We're already attached to that device
            int index = Array.FindIndex(_devices, d => d.guidInstance == guidInstance);
            if (index < 0)
            {
                return Invalid("Attach", guidInstance, null, unchecked((int)0x80070490), // HRESULT_FROM_WIN32(ERROR_NOT_FOUND)
                    $"Attach: device {guidInstance} is not in the enumerated device list; call EnumerateDevices first", DirectInputNotificationSeverity.Warning);
            }
            if (!Check("CreateDevice", Native.CreateDevice(guidInstance), guidInstance)) { return false; }
            _activeDevices.Add(guidInstance, new ActiveDeviceInfo() { deviceInfo = _devices[index] }); // Add device to our C# active device tracker (Dictionary allows us to easily check if GUID already exists)
            return true;
        }


        /// <summary>
        /// Remove a specified Device
        /// </summary>
        /// <returns>
        /// True upon sucessful destruction or device already didn't exist
        /// </returns>
        public static bool Destroy(string guidInstance)
        {
            if (!_activeDevices.ContainsKey(guidInstance)) { return true; } // We don't think we're attached to that device, consider it removed
            int hresult = Native.DestroyDevice(guidInstance);
            _activeDevices.Remove(guidInstance); // remove from our C# active device tracker
            ForgetDevice(guidInstance);          // a reattached device starts with a clean report state
            return Check("DestroyDevice", hresult, guidInstance);
        }

        public static string[] GetActiveDevices()
        {
            int hr = Native.GetActiveDevices(out int count, out IntPtr stringsPtr);

            if (!Check("GetActiveDevices", hr)) { return Array.Empty<string>(); }
            if (count <= 0 || stringsPtr == IntPtr.Zero) { return Array.Empty<string>(); } // S_OK with nothing attached

            try
            {
                string[] result = ReadStringArray(stringsPtr, count);
                if (result.Length != _activeDevices.Count)
                {
                    Reporter(DirectInputNotificationSeverity.Warning, "Attached device lists disagree",
                        $"The DLL holds {result.Length} device(s), DIManager holds {_activeDevices.Count}.");
                }
                return result;
            }
            finally
            {
                Native.FreeStringArray(stringsPtr, count);
            }
        }

        private static string[] ReadStringArray(IntPtr stringsPtr, int count)
        {
            string[] result = new string[count];
            for (int i = 0; i < count; ++i)
            {
                IntPtr currentPtr = Marshal.ReadIntPtr(stringsPtr, i * IntPtr.Size);
                result[i] = DirectInputManager.WinErrors.PtrToStringUTF8(currentPtr);
            }
            return result;
        }

        /// <summary>
        /// Returns the attached status of the device<br/>
        /// </summary>
        /// <returns>
        /// True if device is attached
        /// </returns>
        public static bool IsDeviceActive(string guidInstance)
        {
            return _activeDevices.ContainsKey(guidInstance);
        }

        /// <summary>
        /// Puts every attached force-feedback device in its start-up state (DirectInput's DISFFC_RESET): ends a force a crashed program left
        /// on it. No effect is made. Call it before Attach: it is refused while this process holds a device,
        /// because a reset destroys that device's effects. Returns false, with LastError set, when refused or when the native DLL predates it.
        /// </summary>
        public static bool TryResetFFBDevices(out int reset, out int failed)
        {
            reset = failed = 0;
            try
            {
                return Check("ResetFFBDevices", Native.ResetFFBDevices(out reset, out failed));
            }
            catch (EntryPointNotFoundException)
            {
                return OldDll("ResetFFBDevices");
            }
        }

        /// <summary>
        /// Stops DirectInput<br/>
        /// </summary>
        /// <returns>
        /// True if DirectInput was stopped successfully
        /// </returns>
        public static bool StopDirectInput()
        {
            int hr;
            lock (_enumerateLock) { hr = Native.StopDirectInput(); } // the DLL frees the device list an enumeration may be reading
            _activeDevices.Clear();
            _devices = Array.Empty<DeviceInfo>();
            _isInitialized = false;
            ResetReports();
            return Check("StopDirectInput", hr);
        }

        /// <summary>
        /// Obtains ActiveDeviceInfo for specified GUID<br/>
        /// </summary>
        /// <returns>
        /// Bool if GUID was found <br/>
        /// OUT ADI of device if found
        /// </returns>
        public static bool GetADI(string guidInstance, out ActiveDeviceInfo ADI)
        {
            return _activeDevices.TryGetValue(guidInstance, out ADI);
        }

    } // End of DIManager
}
