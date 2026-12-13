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
    // DIManager: LastHResult / LastError and reporting each native call's outcome once.
    public partial class DIManager
    {
        /// <summary>The DLL returns E_ABORT for "effect not created" and "effect already exists".</summary>
        private const int E_ABORT = unchecked((int)0x80004004);
        private const int E_FAIL = unchecked((int)0x80004005);
        private const int E_INVALIDARG = unchecked((int)0x80070057);

        /// <summary>
        /// HRESULT of the most recent native call made through a DIManager method that reports
        /// success or failure (0 on success). Lets a caller show the actual API error instead of a bare false.
        /// </summary>
        public static int LastHResult { get; private set; }

        /// <summary>
        /// Human readable description of the most recent failure reported by a DIManager method, or empty.
        /// A later success does not clear it: LastHResult &lt; 0 tells whether it belongs to the last call.
        /// </summary>
        public static string LastError { get; private set; } = "";

        // Last reported non-OK outcome per (operation, device, effect), so per-frame paths report each change once.
        private static readonly Dictionary<(string op, string guid, int effect), (int hr, string message)> s_reported = new();

        private static (string, string, int) Key(string operation, string guid, FFBEffects? effect) => (operation, guid ?? "", effect.HasValue ? (int)effect.Value : -1);

        private static bool Seen(string operation, string guid, FFBEffects? effect, int hr, out string message)
        {
            lock (s_reported)
            {
                bool seen = s_reported.TryGetValue(Key(operation, guid, effect), out var last) && last.hr == hr;
                message = seen ? last.message : null;
                return seen;
            }
        }

        private static void Remember(string operation, string guid, FFBEffects? effect, int hr, string message)
        {
            lock (s_reported) { s_reported[Key(operation, guid, effect)] = (hr, message); }
        }

        private static bool Forget(string operation, string guid, FFBEffects? effect, out int lastHr, bool keepWarnings = false)
        {
            lastHr = 0;
            if (s_reported.Count == 0) { return false; } // per-poll fast path: nothing is failing
            lock (s_reported)
            {
                var key = Key(operation, guid, effect);
                if (!s_reported.TryGetValue(key, out var last) || (keepWarnings && last.hr >= 0)) { return false; }
                s_reported.Remove(key);
                lastHr = last.hr;
                return true;
            }
        }

        private static bool IsFailing(string operation, string guid, FFBEffects effect, out string message)
        {
            lock (s_reported)
            {
                bool failing = s_reported.TryGetValue(Key(operation, guid, effect), out var last) && last.hr < 0;
                message = last.message;
                return failing;
            }
        }

        private static void ForgetDevice(string guid)
        {
            lock (s_reported) { foreach (var key in s_reported.Keys.Where(k => k.guid == guid).ToList()) { s_reported.Remove(key); } }
        }

        /// <summary>Forgets what was already reported, so the next play session reports ongoing problems again.</summary>
        internal static void ResetReports()
        {
            lock (s_reported) { s_reported.Clear(); }
            lock (_enumerateLock) { s_enumOutcome = -2; s_ffbNoted.Clear(); }
        }

        /// <summary>DI_DOWNLOADSKIPPED, DI_TRUNCATED, DI_TRUNCATEDANDRESTARTED: success codes for a force that is not what was asked for.</summary>
        internal static bool IsPartialSuccess(int hr) => hr == 3 || hr == 8 || hr == 0xC;

        // Records the outcome of a native call and reports each change of (operation, device, effect, HRESULT) once:
        // a new failure, a success code that did not fully apply, or a recovery. Repeats only refresh LastError and allocate nothing.
        // HRESULT success is "not negative" (DI_EFFECTRESTARTED is 4). log:false is for status queries whose failure is an answer.
        internal static bool Check(string operation, int hresult, string guidInstance = null, FFBEffects? effect = null, bool log = true)
        {
            LastHResult = hresult;
            bool failed = hresult < 0;
            if (!failed && !IsPartialSuccess(hresult))
            {
                // A clipped force can alternate with an exact one every frame, so a warning is kept rather than "recovered".
                if (log && Forget(operation, guidInstance, effect, out int previous, keepWarnings: true))
                {
                    Reporter(DirectInputNotificationSeverity.Info, Title(operation, effect, guidInstance, "works again"),
                        $"Previous result: {WinErrors.Describe(previous, operation)}");
                }
                return true;
            }
            if (log && Seen(operation, guidInstance, effect, hresult, out string message))
            {
                if (failed) { LastError = message; }
                return !failed;
            }
            string target = effect.HasValue ? $"{effect} {guidInstance}" : guidInstance;
            message = $"{operation} failed: {WinErrors.Describe(hresult, operation)} {target}".TrimEnd();
            if (failed) { LastError = message; }
            if (!log) { return !failed; }
            Remember(operation, guidInstance, effect, hresult, message);
            var severity = failed && operation != "GetDeviceState" ? DirectInputNotificationSeverity.Error : DirectInputNotificationSeverity.Warning; // a lost device is a state, not a fault
            Reporter(severity, Title(operation, effect, guidInstance, failed ? "failed" : "only partly applied"), Details(operation, hresult, guidInstance, effect));
            return !failed;
        }

        // An argument or state error found before calling the DLL; reported once like a native failure.
        private static bool Invalid(string operation, string guid, FFBEffects? effect, int hr, string message,
            DirectInputNotificationSeverity severity = DirectInputNotificationSeverity.Error)
        {
            LastHResult = hr;
            LastError = message;
            if (!Seen(operation, guid, effect, hr, out _))
            {
                Remember(operation, guid, effect, hr, message);
                Reporter(severity, Title(operation, effect, guid, "failed"), message);
            }
            return false;
        }

        private static string Title(string operation, FFBEffects? effect, string guid, string outcome) =>
            $"{operation}{(effect.HasValue ? " " + effect.Value : "")} {outcome}{(guid == null ? "" : " on " + DeviceName(guid))}";

        private static string DeviceName(string guid)
        {
            if (_activeDevices.TryGetValue(guid, out var adi)) { return adi.deviceInfo.productName; }
            foreach (DeviceInfo d in _devices) { if (d.guidInstance == guid) { return d.productName; } }
            return guid;
        }

        /// <summary>Multi-line report body: operation, device, HRESULT name and meaning, the DLL's message, what to do.</summary>
        internal static string Details(string operation, int hr, string guid, FFBEffects? effect)
        {
            var text = new StringBuilder("Operation: ").Append(operation);
            if (effect.HasValue) { text.Append(" (").Append(effect.Value).Append(')'); }
            if (guid != null)
            {
                text.Append("\nDevice: ").Append(DeviceName(guid)).Append(' ').Append(guid);
                foreach (DeviceInfo d in _devices)
                {
                    if (d.guidInstance == guid && DIDiagnostics.TryGetVidPid(d.guidProduct, out ushort vid, out ushort pid)) { text.Append($", VID {vid:X4} PID {pid:X4}"); }
                }
            }
            text.Append("\nResult: ").Append(WinErrors.Describe(hr, operation));
            if (hr < 0) { text.Append(PluginMessageLine()); }
            string hint = WinErrors.Hint(hr, operation);
            if (hint != null) { text.Append("\nWhat to do: ").Append(hint); }
            return text.ToString();
        }

        // The DLL keeps the text of its last failure (it is not cleared on success, hence "last").
        private static string PluginMessageLine()
        {
            try
            {
                var buffer = new byte[512];
                if (Native.GetDILastError(buffer, buffer.Length) < 0) { return ""; }
                int length = Array.IndexOf(buffer, (byte)0);
                string text = Encoding.UTF8.GetString(buffer, 0, length < 0 ? buffer.Length : length);
                return text.Length == 0 || text == "No error" ? "" : "\nDLL's last error message: " + text;
            }
            catch (Exception e) when (e is EntryPointNotFoundException || e is DllNotFoundException) { return ""; } // older DLL, or none
        }

        private static bool OldDll(string export)
        {
            LastHResult = unchecked((int)0x80004001); // E_NOTIMPL
            LastError = $"{export}: the loaded DirectInputForceFeedback.dll predates this export; rebuild it from src~/DirectInputForceFeedback~";
            if (!Seen("OldDll", null, null, LastHResult, out _))
            {
                Remember("OldDll", null, null, LastHResult, LastError);
                Reporter(DirectInputNotificationSeverity.Warning, "DirectInputForceFeedback.dll is older than this package's scripts",
                    $"The loaded DLL has no {export} export, so features that need it are unavailable.\nWhat to do: replace Runtime/Plugins/DLL/DirectInputForceFeedback.dll with a build of src~/DirectInputForceFeedback~ from this package version, then restart.");
            }
            return false;
        }

    }
}
