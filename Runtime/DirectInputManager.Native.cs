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
    // The P/Invoke declarations of DirectInputForceFeedback.dll.
    class Native
    {
        // Windows x64 only. Unity ships the DLL from Runtime/Plugins/DLL; the Explorer csproj copies it next to the exe.
        internal const string DLLFile = @"DirectInputForceFeedback.dll";
        [DllImport(DLLFile, CharSet = CharSet.Ansi, EntryPoint = "UpdateConstantForce")]
        internal static extern int UpdateConstantForceSimple([MarshalAs(UnmanagedType.LPStr)] string guidInstance, int magnitude);

        [DllImport(DLLFile)]
        internal static extern void InitializeForStandalone();

        [DllImport(DLLFile)]
        internal static extern int StartDirectInput();

        [DllImport(DLLFile)]
        internal static extern int StopDirectInput();

        [DllImport(DLLFile)]
        internal static extern IntPtr EnumerateDevices(out int deviceCount);

#pragma warning disable IDE0079 // Remove unnecessary suppression
#pragma warning disable CA2101 // Specify marshaling for P/Invoke string arguments
        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int CreateDevice([MarshalAs(UnmanagedType.LPStr)] string guidInstance);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int DestroyDevice([MarshalAs(UnmanagedType.LPStr)] string guidInstance);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetDeviceState([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out FlatJoyState2 DeviceState);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetDeviceStateRaw([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out DIJOYSTATE2 DeviceState);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetDeviceCapabilities([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out DIDEVCAPS DeviceCapabilitiesOut);


        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int EnumerateFFBEffects([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out int count, out IntPtr strings);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int EnumerateFFBAxes([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out int count, out IntPtr strings);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetFFBAxes([MarshalAs(UnmanagedType.LPStr)] string guidInstance, [Out] uint[] offsets, [Out] uint[] maxForce, int capacity, out int count);

        [DllImport(DLLFile)]
        internal static extern int ResetFFBDevices(out int resetCount, out int failedCount);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int CreateFFBEffect([MarshalAs(UnmanagedType.LPStr)] string guidInstance, FFBEffects effectType);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int DestroyFFBEffect([MarshalAs(UnmanagedType.LPStr)] string guidInstance, FFBEffects effectType);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int UpdateConstantForce([MarshalAs(UnmanagedType.LPStr)] string guidInstance, int magnitude);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int UpdatePeriodicForce([MarshalAs(UnmanagedType.LPStr)] string guidInstance, FFBEffects effectType, int magnitude, uint period, int offset);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int UpdateRampForce([MarshalAs(UnmanagedType.LPStr)] string guidInstance, int startMagnitude, int endMagnitude, uint durationMicroseconds);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int UpdateConditionForce([MarshalAs(UnmanagedType.LPStr)] string guidInstance, FFBEffects effectType,
            int offset, int positiveCoefficient, int negativeCoefficient,
            uint positiveSaturation, uint negativeSaturation, int deadBand);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int UpdateCustomForce([MarshalAs(UnmanagedType.LPStr)] string guidInstance,
            [In] int[] forceData, int sampleCount, uint samplePeriod);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int StopAllFFBEffects([MarshalAs(UnmanagedType.LPStr)] string guidInstance);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int SetAutocenter([MarshalAs(UnmanagedType.LPStr)] string guidInstance, [MarshalAs(UnmanagedType.I1)] bool autocenterState);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetFFBEffectStatus([MarshalAs(UnmanagedType.LPStr)] string guidInstance, FFBEffects effectType, out uint status);

        // route: 0 not created, 1 native GUID_CustomForce, 2 constant-force playback after that download failed.
        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetCustomForceRoute([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out int route, out int nativeFailure, out int sampleIndex);

        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int GetSupportedFFBEffects([MarshalAs(UnmanagedType.LPStr)] string guidInstance, out uint mask);


        // The .NET Standard 2.1 reference assembly marks UnmanagedType.SafeArray and VarEnum obsolete (CS0618); .NET Framework 4.8
        // and .NET 5+ do not. DEBUG1 really returns a SAFEARRAY of BSTRs, so the marshalling stays as it is.
#pragma warning disable CS0618
        [DllImport(DLLFile, CharSet = CharSet.Ansi)]
        internal static extern int DEBUG1([MarshalAs(UnmanagedType.LPStr)] string guidInstance,
            [MarshalAs(UnmanagedType.SafeArray, SafeArraySubType = VarEnum.VT_BSTR)] out string[] DEBUGDATA);
#pragma warning restore CS0618
#pragma warning restore CA2101 // Specify marshaling for P/Invoke string arguments
#pragma warning restore IDE0079 // Remove unnecessary suppression

        [DllImport(DLLFile)]
        internal static extern int GetActiveDevices(out int count, out IntPtr strings);

        [DllImport(DLLFile)]
        internal static extern int GetDILastError([Out] byte[] buffer, int bufferSize);

        [DllImport(DLLFile)]
        internal static extern void FreeStringArray(IntPtr strings, int count);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        public delegate void DeviceChangeCallback(DBTEvents DBTEvent);

        [DllImport(DLLFile)]
        internal static extern void SetDeviceChangeCallback([MarshalAs(UnmanagedType.FunctionPtr)] DeviceChangeCallback onDeviceChange);


    }
}
