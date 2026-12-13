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
    // DIManager: what a device can do and what its effects are doing (capabilities, supported effects, FFB axes, status).
    public partial class DIManager
    {
        public static string[] GetDeviceFFBCapabilities(string guidInstance)
        {
            int hr = Native.EnumerateFFBEffects(guidInstance, out int count, out IntPtr stringsPtr);

            if (!Check("EnumerateFFBEffects", hr, guidInstance)) { return Array.Empty<string>(); }
            if (count <= 0 || stringsPtr == IntPtr.Zero) { return Array.Empty<string>(); } // S_OK when the device lists no effects

            try
            {
                return ReadStringArray(stringsPtr, count);
            }
            finally
            {
                Native.FreeStringArray(stringsPtr, count);
            }
        }

        /// <summary>
        /// Retrieve the capabilities of the device. E.g. # Buttons, # Axes, Driver Version<br/>
        /// Device must be attached first<br/>
        /// </summary>
        /// <returns>
        /// DIDEVCAPS https://docs.microsoft.com/en-us/previous-versions/windows/desktop/ee416607(v=vs.85)
        /// </returns>
        public static DIDEVCAPS GetDeviceCapabilities(string guidInstance)
        {
            Check("GetDeviceCapabilities", Native.GetDeviceCapabilities(guidInstance, out DIDEVCAPS DeviceCapabilities), guidInstance);
            return DeviceCapabilities; // zeroed when the query failed; LastHResult tells
        }

        /// <summary>
        /// Returns if the device has the ForceFeedback Flag<br/>
        /// </summary>
        /// <returns>
        /// True if device can provide ForceFeedback<br/>
        /// </returns>
        public static bool FFBCapable(string guidInstance)
        {
            return GetDeviceCapabilities(guidInstance).dwFlags.HasFlag(DwFlags.DIDC_FORCEFEEDBACK);
        }

        /// <summary>
        /// Which standard effect types the attached device enumerates: bit n set means FFBEffects value n
        /// is available. Returns false, with LastError set, when the device is not attached or when the
        /// native DLL predates this export (then treat every effect as possibly supported).
        /// </summary>
        public static bool TryGetSupportedFFBEffects(string guidInstance, out uint mask)
        {
            mask = 0;
            try
            {
                return Check("GetSupportedFFBEffects", Native.GetSupportedFFBEffects(guidInstance, out mask), guidInstance);
            }
            catch (EntryPointNotFoundException)
            {
                return OldDll("GetSupportedFFBEffects");
            }
        }

        /// <summary>One force-feedback actuator axis: its byte offset in DIJOYSTATE2 from the axis type (0 = X, 4 = Y, ...; -1 = a type with
        /// no DIJOYSTATE2 slot) and the force the device reports for it at the hand, in newtons (0 = not reported).</summary>
        public struct FFBAxis { public int offset; public uint maxForceNewtons; }

        /// <summary>
        /// The attached device's force-feedback actuator axes, in DirectInput's order (the
        /// steering axis a window can prefill). Returns false, with LastError set, when the device is not attached or when the native DLL
        /// predates this export.
        /// </summary>
        public static bool TryGetFFBAxes(string guidInstance, out FFBAxis[] axes)
        {
            axes = Array.Empty<FFBAxis>();
            try
            {
                uint[] offsets = new uint[8], maxForce = new uint[8];
                if (!Check("GetFFBAxes", Native.GetFFBAxes(guidInstance, offsets, maxForce, offsets.Length, out int count), guidInstance)) { return false; }
                axes = new FFBAxis[Math.Min(count, offsets.Length)];
                for (int i = 0; i < axes.Length; i++) { axes[i] = new FFBAxis { offset = (int)offsets[i], maxForceNewtons = maxForce[i] }; }
                return true;
            }
            catch (EntryPointNotFoundException)
            {
                return OldDll("GetFFBAxes");
            }
        }

        /// <summary>
        /// Asks DirectInput whether an effect is playing right now (IDirectInputEffect::GetEffectStatus).<br/>
        /// Returns false, with LastError set, when the effect was never created on this device or when the
        /// native DLL predates this export.
        /// </summary>
        public static bool TryGetFFBEffectStatus(string guidInstance, FFBEffects effectType, out bool playing)
        {
            playing = false;
            try
            {
                if (!Check("GetFFBEffectStatus", Native.GetFFBEffectStatus(guidInstance, effectType, out uint status), guidInstance, effectType, log: false)) { return false; }
                playing = (status & 1) != 0; // DIEGES_PLAYING
                return true;
            }
            catch (EntryPointNotFoundException)
            {
                return OldDll("GetFFBEffectStatus");
            }
        }

        /// <summary>
        /// How the custom-force buffer is reaching the device. nativeFailure is the CreateEffect HRESULT when
        /// route is ConstantForcePlayback. sampleIndex is the sample the playback thread last sent, or -1.
        /// Returns false when the device is not attached or the loaded DLL predates this export.
        /// </summary>
        public static bool TryGetCustomForceRoute(string guidInstance, out CustomForceRoute route, out int nativeFailure, out int sampleIndex)
        {
            route = CustomForceRoute.NotCreated;
            nativeFailure = 0;
            sampleIndex = -1;
            try
            {
                if (!Check("GetCustomForceRoute", Native.GetCustomForceRoute(guidInstance, out int raw, out nativeFailure, out sampleIndex), guidInstance, FFBEffects.CustomForce, log: false)) { return false; }
                route = raw == 1 ? CustomForceRoute.Native : raw == 2 ? CustomForceRoute.ConstantForcePlayback : CustomForceRoute.NotCreated;
                return true;
            }
            catch (EntryPointNotFoundException)
            {
                return OldDll("GetCustomForceRoute");
            }
        }

    }
}
