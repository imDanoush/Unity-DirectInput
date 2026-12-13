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
    // DIManager: device added / removed events and the rescan after a Windows device change.
    public partial class DIManager
    {

        //////////////////////////////////////////////////////////////
        // Device Events
        //////////////////////////////////////////////////////////////

        // Events to add listners too                   E.g. DIManager.OnDeviceAdded += MyFunctionWhenDeviceAdded;
        public static event deviceInfoEvent OnDeviceAdded;
        public static event deviceInfoEvent OnDeviceRemoved;

        // Functions to invoke event listeners
        public static void DeviceAdded(DeviceInfo device) { OnDeviceAdded?.Invoke(device); }
        public static void DeviceRemoved(DeviceInfo device) { OnDeviceRemoved?.Invoke(device); }


        private static readonly Debouncer ODCDebouncer = new Debouncer(150);        // 150ms (OnDeviceChangeDebouncer)

        /// <summary>
        /// *Internal use only*
        /// Called from the DLL when a windows WM_DEVICECHANGE event is captured
        /// This function invokes the necessary events
        /// </summary>
#if UNITY_5_3_OR_NEWER
        [AOT.MonoPInvokeCallback(typeof(Native.DeviceChangeCallback))]
#endif
        private static void OnDeviceChange(DBTEvents DBTEvent)
        {
            ODCDebouncer.Debounce(() => { ScanDevicesForChanges(); });
        }

        private static bool s_scanning, s_rescan; // one scan at a time; a change during a scan queues one more

        private static async void ScanDevicesForChanges()
        {
            if (s_scanning) { s_rescan = true; return; }
            s_scanning = true;
            try
            {
                do
                {
                    s_rescan = false;
                    DeviceInfo[] oldDevices = _devices;                          // Store currently known devices
                    try { await EnumerateDevicesAsync(); }                       // Fetch what devices are available now
                    catch (Exception ex)
                    {
                        Reporter(DirectInputNotificationSeverity.Error, "Game controllers could not be rescanned", $"{ex.GetType().Name}: {ex.Message}");
                        return;
                    }

                    foreach (DeviceInfo device in oldDevices.Except(_devices).ToList())
                    {                                                            // Process removed devices
                        Reporter(DirectInputNotificationSeverity.Warning, $"Device disconnected: {device.productName}",
                            $"Device: {device.productName} {device.guidInstance}\nInput and force feedback from it stop until it is connected again.");
                        try
                        {
                            if (_activeDevices.TryGetValue(device.guidInstance, out ActiveDeviceInfo ADI)) { ADI.DeviceRemoved(device); } // Invoke event listeners for this device
                            DeviceRemoved(device);                                   // Invoke all event listeners all devices
                        }
                        catch (Exception ex) { Reporter(DirectInputNotificationSeverity.Error, "An OnDeviceRemoved handler threw", ex.ToString()); }
                        finally { Destroy(device); }                             // If device was connected remove it gracefully
                    }

                    foreach (DeviceInfo device in _devices.Except(oldDevices).ToList())
                    {                                                            // Process newly added devices
                        Reporter(DirectInputNotificationSeverity.Info, $"Device connected: {device.productName}", $"Device: {device.productName} {device.guidInstance}");
                        try { DeviceAdded(device); }                             // Invoke event to broadcast a new device is available
                        catch (Exception ex) { Reporter(DirectInputNotificationSeverity.Error, "An OnDeviceAdded handler threw", ex.ToString()); }
                    }
                } while (s_rescan);
            }
            finally { s_scanning = false; }
        }

    }
}
