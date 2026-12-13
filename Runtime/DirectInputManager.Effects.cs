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
    // DIManager: force-feedback effects (create, destroy, stop, autocenter, UpdateEffect, the Simple and Native updates).
    public partial class DIManager
    {
        /// <summary>
        /// Enables an FFB Effect on the device.<br/>
        /// E.g. FFBEffects.ConstantForce<br/>
        /// Refer to FFBEffects enum for all effect types
        /// </summary>
        /// <returns>
        /// True if effect was added sucessfully
        /// </returns>
        public static bool EnableFFBEffect(string guidInstance, FFBEffects effectType)
        {
            return Check("CreateFFBEffect", Native.CreateFFBEffect(guidInstance, effectType), guidInstance, effectType);
        }

        /// <summary>
        /// Removes an FFB Effect from the device<br/>
        /// Refer to FFBEffects enum for all effect types
        /// </summary>
        /// <returns>
        /// True if effect was removed sucessfully
        /// </returns>
        public static bool DestroyFFBEffect(string guidInstance, FFBEffects effectType)
        {
            return Check("DestroyFFBEffect", Native.DestroyFFBEffect(guidInstance, effectType), guidInstance, effectType);
        }

        /// <summary>
        /// Stops and removes all active effects on a device<br/>
        /// *Warning* Effects will have to be enabled again before use<br/>
        /// </summary>
        /// <returns>
        /// True if effects stopped successfully
        /// </returns>
        public static bool StopAllFFBEffects(string guidInstance)
        {
            return Check("StopAllFFBEffects", Native.StopAllFFBEffects(guidInstance), guidInstance);
        }

        /// <summary>
        /// Turns the device's own centering spring on or off (DIPROP_AUTOCENTER). Many wheels enable it by
        /// default, where it fights the effects an application plays. The DLL briefly unacquires the device
        /// to change the property and restarts active effects afterwards.
        /// </summary>
        public static bool SetAutocenter(string guidInstance, bool enabled)
        {
            return Check("SetAutocenter", Native.SetAutocenter(guidInstance, enabled), guidInstance);
        }

        //////////////////////////////////////////////////////////////
        // Effect Specific Methods
        //////////////////////////////////////////////////////////////

        /// <summary>
        /// Update existing effect with new DICONDITION array<br/><br/>
        ///
        /// DICondition[DeviceFFBEffectAxesCount]:<br/><br/>
        /// deadband: Inacive Zone [-10,000 - 10,000]<br/>
        /// offset: Move Effect Center[-10,000 - 10,000]<br/>
        /// negativeCoefficient: Negative of center coefficient [-10,000 - 10,000]<br/>
        /// positiveCoefficient: Positive of center Coefficient [-10,000 - 10,000]<br/>
        /// negativeSaturation: Negative of center saturation [0 - 10,000]<br/>
        /// positiveSaturation: Positive of center saturation [0 - 10,000]<br/><br/>
        /// Only element 0 reaches the DLL, which applies it to every actuator axis. For non-condition effects the
        /// fields are reused: ConstantForce magnitude = positiveCoefficient; RampForce start/end = positive/negativeCoefficient;
        /// periodic magnitude = positiveCoefficient, period (microseconds, unclamped) = positiveSaturation, offset = offset;
        /// CustomForce samples = positiveCoefficient of every element, sample period (unclamped) = element 0 negativeCoefficient.
        /// Prefer the typed Update*Native functions.
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Effect updated successfully
        /// </returns>
        public static bool UpdateEffect(string guidInstance, FFBEffects effectType, DICondition[] conditions)
        {
            if (conditions == null || conditions.Length == 0)
            {
                return Invalid("UpdateEffect", guidInstance, effectType, E_INVALIDARG, "UpdateEffect: conditions must contain at least one element");
            }
            uint period = (uint)Math.Max(0, conditions[0].positiveSaturation);
            uint samplePeriod = (uint)Math.Max(0, conditions[0].negativeCoefficient);
            conditions = (DICondition[])conditions.Clone(); // clamp a copy, not the caller's array

            // Apply clamping to all values
            for (int i = 0; i < conditions.Length; i++)
            {
                conditions[i].deadband = ClampAgnostic(conditions[i].deadband, 0, 10000);
                conditions[i].offset = ClampAgnostic(conditions[i].offset, -10000, 10000);
                conditions[i].negativeCoefficient = ClampAgnostic(conditions[i].negativeCoefficient, -10000, 10000);
                conditions[i].positiveCoefficient = ClampAgnostic(conditions[i].positiveCoefficient, -10000, 10000);
                conditions[i].negativeSaturation = ClampAgnostic(conditions[i].negativeSaturation, 0, 10000);
                conditions[i].positiveSaturation = ClampAgnostic(conditions[i].positiveSaturation, 0, 10000);
            }

            // Use the appropriate native function based on effect type
            bool success = false;
            switch (effectType)
            {
                case FFBEffects.ConstantForce:
                    success = UpdateConstantForceNative(guidInstance, conditions[0].positiveCoefficient);
                    break;

                case FFBEffects.Spring:
                case FFBEffects.Damper:
                case FFBEffects.Friction:
                case FFBEffects.Inertia:
                    success = UpdateConditionForceNative(guidInstance, effectType,
                        conditions[0].offset,
                        conditions[0].positiveCoefficient,
                        conditions[0].negativeCoefficient,
                        (uint)conditions[0].positiveSaturation,
                        (uint)conditions[0].negativeSaturation,
                        conditions[0].deadband);
                    break;

                case FFBEffects.RampForce:
                    success = UpdateRampForceNative(guidInstance,
                        conditions[0].positiveCoefficient,
                        conditions[0].negativeCoefficient);
                    break;

                case FFBEffects.Sine:
                case FFBEffects.Square:
                case FFBEffects.Triangle:
                case FFBEffects.SawtoothUp:
                case FFBEffects.SawtoothDown:
                    success = UpdatePeriodicForceNative(guidInstance, effectType,
                        conditions[0].positiveCoefficient,
                        period,
                        conditions[0].offset);
                    break;

                case FFBEffects.CustomForce:
                    // For custom force, we extract the data from conditions array
                    int[] forceData = new int[conditions.Length];
                    for (int i = 0; i < conditions.Length; i++)
                    {
                        forceData[i] = conditions[i].positiveCoefficient;
                    }
                    success = UpdateCustomForceNative(guidInstance, forceData, samplePeriod);
                    break;

                default:
                    return Invalid("UpdateEffect", guidInstance, effectType, E_INVALIDARG, $"UpdateEffect: unsupported effect type {effectType}");
            }

            return success; // a failure was reported by the update it came from
        }

        /// <summary>
        /// Magnitude: Strength of Force [-10,000 - 10,0000]
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Effect updated successfully
        /// </returns>
        public static bool UpdateConstantForceSimple(string guidInstance, int magnitude)
        {
            return UpdateConstantForceNative(guidInstance, magnitude);
        }

        /// <summary>
        /// deadband: Inacive Zone [-10,000 - 10,000]<br/>
        /// offset: Move Effect Center[-10,000 - 10,000]<br/>
        /// negativeCoefficient: Negative of center coefficient [-10,000 - 10,000]<br/>
        /// positiveCoefficient: Positive of center Coefficient [-10,000 - 10,000]<br/>
        /// negativeSaturation: Negative of center saturation [0 - 10,000]<br/>
        /// positiveSaturation: Positive of center saturation [0 - 10,000]<br/>
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Effect updated successfully
        /// </returns>
        public static bool UpdateSpringSimple(string guidInstance, uint deadband, int offset, int negativeCoefficient, int positiveCoefficient, uint negativeSaturation, uint positiveSaturation)
        {
            return UpdateConditionForceNative(guidInstance, FFBEffects.Spring,
                offset, positiveCoefficient, negativeCoefficient,
                positiveSaturation, negativeSaturation, (int)deadband);
        }

        /// <summary>
        /// Magnitude: Strength of Force [-10,000 - 10,0000]
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Effect updated successfully
        /// </returns>
        public static bool UpdateDamperSimple(string guidInstance, int magnitude)
        {
            // Saturation is the maximum force the condition may output (0..10000); 0 would silence the effect
            // on devices that honour DIDC_SATURATION, so the simple helpers always allow full output.
            return UpdateConditionForceNative(guidInstance, FFBEffects.Damper,
                0, magnitude, magnitude, 10000, 10000, 0);
        }

        /// <summary>
        /// Magnitude: Strength of Force [-10,000 - 10,0000]
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Effect updated successfully
        /// </returns>
        public static bool UpdateFrictionSimple(string guidInstance, int magnitude)
        {
            return UpdateConditionForceNative(guidInstance, FFBEffects.Friction,
                0, magnitude, magnitude, 10000, 10000, 0);
        }

        /// <summary>
        /// Magnitude: Strength of Force [-10,000 - 10,0000]
        /// </summary>
        /// <returns>
        /// A boolean representing the if the Effect updated successfully
        /// </returns>
        public static bool UpdateInertiaSimple(string guidInstance, int magnitude)
        {
            return UpdateConditionForceNative(guidInstance, FFBEffects.Inertia,
                0, magnitude, magnitude, 10000, 10000, 0);
        }

        public static bool UpdatePeriodicSimple(string guidInstance, FFBEffects effectType, int magnitude, uint period = 30000, int rampStart = 0, int rampEnd = 0)
        {
            // For RampForce effect, use UpdateRampForceNative
            if (effectType == FFBEffects.RampForce)
            {
                int hr = Native.UpdateRampForce(guidInstance, rampStart, rampEnd, 1000000);
                if (hr == E_ABORT) // effect not created yet
                {
                    if (!CreateForSimple(guidInstance, effectType)) { return false; }
                    hr = Native.UpdateRampForce(guidInstance, rampStart, rampEnd, 1000000);
                }
                return Check("UpdateRampForce", hr, guidInstance, effectType);
            }
            // For other periodic effects, use UpdatePeriodicForceNative
            else
            {
                int hr = PeriodicForce(guidInstance, effectType, magnitude, period, 0);
                if (hr == E_ABORT) // effect not created yet
                {
                    if (!CreateForSimple(guidInstance, effectType)) { return false; }
                    hr = PeriodicForce(guidInstance, effectType, magnitude, period, 0);
                }
                return Check("UpdatePeriodicForce", hr, guidInstance, effectType);
            }
        }

        // Creates the effect a Simple helper found missing. While creation keeps failing, its report stands
        // and it is not retried every frame (until an explicit EnableFFBEffect succeeds, or a reattach).
        // DestroyFFBEffect must not reset this: the samples call Enable, then Destroy on failure, every frame.
        private static bool CreateForSimple(string guidInstance, FFBEffects effectType)
        {
            if (IsFailing("CreateFFBEffect", guidInstance, effectType, out string createError)) { LastHResult = E_ABORT; LastError = createError; return false; }
            return EnableFFBEffect(guidInstance, effectType);
        }

        public static bool UpdateCustomForceSimple(string guidInstance, int[] forceData, uint samplePeriod, int offset = 0, uint deadband = 0)
        {
            if (forceData == null || forceData.Length == 0)
            {
                return Invalid("UpdateCustomForce", guidInstance, FFBEffects.CustomForce, E_INVALIDARG, "UpdateCustomForce: forceData must contain at least one sample");
            }

            int hr = Native.UpdateCustomForce(guidInstance, forceData, forceData.Length, samplePeriod);
            if (hr == E_ABORT) // effect not created yet
            {
                if (!CreateForSimple(guidInstance, FFBEffects.CustomForce)) { return false; }
                hr = Native.UpdateCustomForce(guidInstance, forceData, forceData.Length, samplePeriod);
            }
            return Check("UpdateCustomForce", hr, guidInstance, FFBEffects.CustomForce);
        }

        /// <summary>
        /// Updates the constant force effect.
        /// </summary>
        /// <param name="guidInstance">Device identifier</param>
        /// <param name="magnitude">Force [-10000, 10000]</param>
        /// <returns>True if the update was successful</returns>
        public static bool UpdateConstantForceNative(string guidInstance, int magnitude)
        {
            return Check("UpdateConstantForce", Native.UpdateConstantForce(guidInstance, magnitude), guidInstance, FFBEffects.ConstantForce);
        }

        /// <summary>
        /// Updates a periodic effect (Sine, Square, Triangle, etc.).
        /// </summary>
        /// <param name="guidInstance">Device identifier</param>
        /// <param name="effectType">Type of periodic effect</param>
        /// <param name="magnitude">Effect amplitude [0, 10000] - note: unsigned, use offset for direction</param>
        /// <param name="period">Period in microseconds</param>
        /// <param name="offset">Effect offset [-10000, 10000]</param>
        /// <returns>True if the update was successful</returns>
        public static bool UpdatePeriodicForceNative(string guidInstance, FFBEffects effectType, int magnitude, uint period = 30000, int offset = 0)
        {
            return Check("UpdatePeriodicForce", PeriodicForce(guidInstance, effectType, magnitude, period, offset), guidInstance, effectType);
        }

        private static int PeriodicForce(string guidInstance, FFBEffects effectType, int magnitude, uint period, int offset)
        {
            int positiveMagnitude = Math.Abs(magnitude);
            if (positiveMagnitude > 10000) positiveMagnitude = 10000;
            return Native.UpdatePeriodicForce(guidInstance, effectType, positiveMagnitude, period, offset);
        }

        /// <summary>
        /// Updates a ramp force effect.
        /// </summary>
        /// <param name="guidInstance">Device identifier</param>
        /// <param name="startMagnitude">Starting force [-10000, 10000]</param>
        /// <param name="endMagnitude">Ending force [-10000, 10000]</param>
        /// <returns>True if the update was successful</returns>
        /// <summary>Plays a ramp from startMagnitude to endMagnitude once over durationMicroseconds (a ramp cannot run forever).</summary>
        public static bool UpdateRampForceNative(string guidInstance, int startMagnitude, int endMagnitude, uint durationMicroseconds = 1000000)
        {
            return Check("UpdateRampForce", Native.UpdateRampForce(guidInstance, startMagnitude, endMagnitude, durationMicroseconds), guidInstance, FFBEffects.RampForce);
        }

        /// <summary>
        /// Updates a condition effect (Spring, Damper, Friction, Inertia).
        /// </summary>
        /// <param name="guidInstance">Device identifier</param>
        /// <param name="effectType">Type of condition effect</param>
        /// <param name="offset">Center offset [-10000, 10000]</param>
        /// <param name="positiveCoefficient">Positive side coefficient [-10000, 10000]</param>
        /// <param name="negativeCoefficient">Negative side coefficient [-10000, 10000]</param>
        /// <param name="positiveSaturation">Positive side saturation [0, 10000]</param>
        /// <param name="negativeSaturation">Negative side saturation [0, 10000]</param>
        /// <param name="deadBand">Dead zone [0, 10000]</param>
        /// <returns>True if the update was successful</returns>
        public static bool UpdateConditionForceNative(string guidInstance, FFBEffects effectType,
            int offset = 0, int positiveCoefficient = 10000, int negativeCoefficient = 10000,
            uint positiveSaturation = 10000, uint negativeSaturation = 10000, int deadBand = 0)
        {
            return Check("UpdateConditionForce", Native.UpdateConditionForce(guidInstance, effectType,
                offset, positiveCoefficient, negativeCoefficient,
                positiveSaturation, negativeSaturation, deadBand), guidInstance, effectType);
        }

        /// <summary>
        /// Updates a custom force effect.
        /// </summary>
        /// <param name="guidInstance">Device identifier</param>
        /// <param name="forceData">Array of force values [-10000, 10000]</param>
        /// <param name="samplePeriod">Sample period in microseconds</param>
        /// <returns>True if the update was successful</returns>
        /// <summary>Downloads forceData (-10000..10000 each) as the custom force samples; samplePeriod is microseconds, 0 keeps the period the DLL took from DIDEVCAPS.</summary>
        public static bool UpdateCustomForceNative(string guidInstance, int[] forceData, uint samplePeriod)
        {
            if (forceData == null || forceData.Length == 0) { return Invalid("UpdateCustomForce", guidInstance, FFBEffects.CustomForce, E_INVALIDARG, "UpdateCustomForce: forceData must contain at least one sample"); }
            return Check("UpdateCustomForce", Native.UpdateCustomForce(guidInstance, forceData, forceData.Length, samplePeriod), guidInstance, FFBEffects.CustomForce);
        }

    }
}
