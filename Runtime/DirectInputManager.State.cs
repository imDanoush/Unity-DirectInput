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
    // DIManager: reading a device's state and polling for changes.
    public partial class DIManager
    {
        /// <summary>
        /// Retrieve state of the Device, Flattened for easier comparison.<br/>
        /// </summary>
        /// <returns>
        /// FlatJoyState2
        /// </returns>
        public static FlatJoyState2 GetDeviceState(string guidInstance)
        {
            Check("GetDeviceState", Native.GetDeviceState(guidInstance, out FlatJoyState2 DeviceState), guidInstance);
            return DeviceState;
        }


        /// <summary>
        /// Retrieve state of the Device<br/>
        /// *Warning* DIJOYSTATE2 contains arrays making it difficult to compare, concider using GetDeviceState
        /// </summary>
        /// <returns>
        /// DIJOYSTATE2
        /// </returns>
        public static DIJOYSTATE2 GetDeviceStateRaw(string guidInstance)
        {
            Check("GetDeviceStateRaw", Native.GetDeviceStateRaw(guidInstance, out DIJOYSTATE2 DeviceState), guidInstance);
            return DeviceState;
        }

        /// <summary>
        /// Returns byte[] of state<br/>
        /// </summary>
        /// <returns>
        /// byte[]
        /// </returns>
        public static byte[] FlatStateToBytes(FlatJoyState2 state)
        {
            int size = Marshal.SizeOf(state);
            byte[] StateRawBytes = new byte[size];
            IntPtr ptr = Marshal.AllocHGlobal(size);
            Marshal.StructureToPtr(state, ptr, true);
            Marshal.Copy(ptr, StateRawBytes, 0, size);
            Marshal.FreeHGlobal(ptr);
            return StateRawBytes;
        }

        /// <summary>
        /// Computes MD5 for FlatState<br/>
        /// </summary>
        /// <returns>
        /// byte[] MD5 Hash
        /// </returns>
        public static byte[] FlatStateMD5(FlatJoyState2 state)
        {
            using MD5 md5 = MD5.Create();
            var StateRawBytes = FlatStateToBytes(state);
            return md5.ComputeHash(StateRawBytes);
        }

        /// <summary>
        /// Fetches device state and triggers events if state changed<br/>
        /// </summary>
        public static void Poll(string guidInstance)
        {
            if (_activeDevices.TryGetValue(guidInstance, out ActiveDeviceInfo ADI))
            { // Check if device active
                // A failed read (device unplugged, input lost) leaves the struct zeroed; publishing it would report full-lock axes.
                if (!Check("GetDeviceState", Native.GetDeviceState(guidInstance, out FlatJoyState2 state), guidInstance)) { return; }
                if (!ADI.hasState || !state.Equals(ADI.lastState)) // Field-wise compare: no allocation, no hashing per poll
                {
                    ADI.lastState = state;
                    ADI.hasState = true;
                    ADI.stateHash = state.GetHashCode();
                    ADI.DeviceStateChange(ADI.deviceInfo, state); // Invoke all event listeners for this device
                }
            }
            else
            {
                // Device isn't attached
            }

        }

        /// <summary>
        /// Fetches device state for all devices and queues events<br/>
        /// </summary>
        public static void PollAll()
        {
            foreach (ActiveDeviceInfo ADI in _activeDevices.Values)
            {
                Poll(ADI.deviceInfo);
            }
        }

    }
}
