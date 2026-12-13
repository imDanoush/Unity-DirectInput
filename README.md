# Unity DirectInput Force Feedback W/ Input Manager!

#### Now you can manage your DInput devices natively in addition to FFB Support!
<img width="977" height="807" alt="image" src="https://github.com/user-attachments/assets/7c26c733-375b-4e08-a33b-9463960d46f6" />
--

### [Try the Unity Windows build Demo here!](https://drive.google.com/file/d/1SvM4DBmxlxXGa7BHosT_V4RgLyhLclFv/view?usp=sharing)
<img width="2559" height="1436" alt="image" src="https://github.com/user-attachments/assets/50781dbc-b250-4c9f-9a7d-38d2db9c6f15" />

_Please bind your DirectInput device keys by pressing the F2 button, or by clicking the Quick Setup button (the top-left side of the screen) after playing the demo._

---

#### This package allows you to easily integrate both the input and ForceFeedback features of DirectX DirectInput from within Unity. This allows you to interface with HID peripherals with ForceFeedback capabilities. This can be used to build vivid simulated experiences.

### Easy Installation via Package Manager + Sample Demos

![image](https://github.com/user-attachments/assets/b9ca5989-623a-48bb-9f98-d0ff99588fbd)

### Fully integrated with Unity's Input System, supports _any_ DirectInput device

[![Made with Unity](https://img.shields.io/badge/Made%20with-Unity-57b9d3.svg?style=for-the-badge&logo=unity)](https://unity3d.com)
![GitHub issues open](https://img.shields.io/github/issues/ImDanOush/Unity-DirectInput?style=for-the-badge)
![GitHub issues close](https://img.shields.io/github/issues-closed/ImDanOush/Unity-DirectInput?style=for-the-badge)
![GitHub package.json version](https://img.shields.io/github/package-json/v/ImDanOush/Unity-DirectInput?style=for-the-badge)
![GitHub](https://img.shields.io/github/license/ImDanOush/Unity-DirectInput?style=for-the-badge)

The package will create a virtual device inside Unity's Input System. This device can then be used like any other device inside the Input System, allowing for easy rebinding. ForceFeedback capabilities can be accessed via the DIManager class. The [DirectInputExplorer](https://github.com/imDanoush/Unity-DirectInput/tree/main/src~/DirectInputExplorer~) is a Windows Forms application built in parallel with the C++ library to enable quick development by avoiding the need to reload Unity after every change. It also functions as an easy way to examine DirectInput devices.

![image](https://github.com/user-attachments/assets/fcd321cb-7b7c-437a-b033-d80a78576f99)

# Quick Start

## Installation

> Prerequisite: This package requires the use of Unity's new Input System to ensure [com.unity.inputsystem](https://docs.unity3d.com/Packages/com.unity.inputsystem@1.0/manual/QuickStartGuide.html) is installed in the project. Install it via the package manager:
> `Window -> Package Manager => Input System`, recommended only to activate and use this Input System.

### Installation Options:

**Recommended: Unity Package Manager (Git URL)**

**Step-by-step UPM installation:**

1. **Prerequisites**: Ensure you have [Git client](https://git-scm.com/) installed (minimum version 2.14.0)
      - On Windows, add Git to your PATH environment variable
2. **Open Unity**: Launch your Unity project where you want to install the plugin
3. **Access Package Manager**: Go to **Window > Package Manager** in the Unity menu bar
4. **Add package**: Click the **+** (plus) button in the top-left corner of the Package Manager window
5. **Select installation method**: Choose **"Install package from git URL"** from the dropdown menu
6. **Enter Git URL**: In the text box that appears, enter:

```
https://github.com/imDanoush/Unity-DirectInput.git
```

7. **Install**: Click the **Install** button and Unity will download and install the package

### **Alternative: Copy into Assets (not recommended)**

If you can't use the Package Manager, you can copy the package source directly into your Unity project's `Assets` folder. This is **not recommended** — it bypasses package management, versioning and updates. Prefer the UPM Git URL method above.

- Copy the `Runtime` and `Editor` folders from this repository into your Unity project's `Assets` folder (the native DLL ships inside `Runtime/Plugins/DLL/`)
- The example UnityPackages are under `Samples~/`

### **After Installation**

Regardless of installation method, **restart Unity** to ensure proper DLL loading and access to the new runtime UI features.

> **Note:** Folders ending with `~` are excluded by Unity during import and contain the Windows `DirectInputExplorer` application located at `src~/DirectInputExplorer~/DirectInputExplorer/bin/` for advanced device testing and configuration.

## Supported ForceFeedback Effects

| Effect           | Stat |
| ---------------- | ---- |
| ConstantForce    | ✅   |
| Damper           | ✅   |
| Friction         | ✅   |
| Inertia          | ✅   |
| RampForce        | ✅   |
| SawtoothDown     | ✅   |
| SawtoothUp       | ✅   |
| Sine             | ✅   |
| Spring           | ✅   |
| Square           | ✅   |
| Triangle         | ✅   |
| CustomForce      | ✅   |
| Front Collision  | ✅   |
| Rear Collision   | ✅   |
| Left Collision   | ✅   |
| Right Collision  | ✅   |

[comment]: <> (✅ ℹ️ 🔲)
Note that everything is adjustable in the native DLL. The collision effects are only in the Unity sample packages, not in the native DLL. This is optimized to be used in the Unity Game Engine only.

Custom Force plays a list of samples (-10000..10000 each) at a sample period in microseconds through
`DIManager.UpdateCustomForceNative(guid, samples, samplePeriod)`; the device must enumerate
`GUID_CustomForce` (check with `DIManager.TryGetSupportedFFBEffects`). Ramp Force plays once from
start to end over a duration in microseconds (`UpdateRampForceNative(guid, start, end, duration)`);
a ramp cannot run forever, so every update replays it.

### Windows only

Every assembly in this package and in its samples is built for the Windows 64-bit standalone target only (`UNITY_STANDALONE_WIN`). When the active build target is anything else (Android, macOS, Linux, consoles, WebGL, ...), Unity skips the package, in the Editor too. Nothing runs and nothing is added to the build. Players are 64-bit Windows only, because the DLL is x64.

Your own scripts that call `DIManager` need the same restriction, or they will not compile for other targets. Put them in an assembly definition with the same constraint, or wrap the calls in `#if UNITY_STANDALONE_WIN`.

### Safety

Nothing switches a device's motors on by itself. Attaching a device, listing its effects or loading a settings file creates no effect. An effect starts only when your code enables it, and it starts at zero force.

A DirectInput magnitude or gain is not a physical torque. A software stop cannot guarantee that a wheel stops if the driver or the device fails, so keep the wheelbase's own stop within reach while you test.

### Notifications (on-screen errors)

Problems are reported by default. Each report goes to the Unity Console once (as an error, warning or log entry prefixed with `[DirectInput]`) and, in Play Mode, to a card in the top-right corner of the Game view. The card needs no extra packages and works with either input backend and any render pipeline.

A card shows a title. **Show details** adds the operation, the device name and GUID, the error code with its meaning, and what to do. **Copy** puts that text on the clipboard. Repeated reports merge into one card with a count. Cards fade after about 6 seconds (info), 12 seconds (warning) or 20 seconds (error), and stay while hovered or expanded.

- Turn the cards off with `DirectInputLogger.Enabled = false;` or by defining `DIRECTINPUT_DISABLE_TOASTS` in Player Settings > Scripting Define Symbols. Console logging stays on.
- Report your own problems with `DirectInputLogger.Report(DirectInputNotificationSeverity.Warning, "title", "details")`. It works from any thread.
- In the Editor, a plugin that cannot be loaded is also reported in edit mode.
- When a wheel shows up without force feedback, the package gives a likely cause based on its USB vendor ID, for example that the vendor's software is not running. Treat it as a lead, not as a diagnosis.
- DirectInput cannot see a force-feedback strength of 0 in the vendor's software, an emergency stop, or a force-feedback switch on the wheel. Calls succeed in these cases, so a quiet Game view does not mean that force feedback works.

## Compatible Devices

The community has tested and verified that these devices do indeed work. Although not all devices support all the FFB effects!

| Peripheral                                                                                                                                                                                      | Test Status |
| ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- | ----------- |
| [Simucube Ultimate 2](https://simucube.com/simucube-2-ultimate)                                                                                                                                 | ✅ Verified |
| [Fanatec DD1](https://www.fanatec.com/ww/en/p/wheel-bases/p_wb_dd1_qr2_jp/podium-wheel-base-dd1-qr2-jp)                                                                                         | ✅ Verified |
| [Fanatec CSL DD (Both PC & Comp mode + 8NM Kit)](https://fanatec.com/eu-en/csl-dd-8-nm)                                                                                                         | ✅ Verified |
| [Fanatec CSL Elite](https://fanatec.com/eu-en/racing-wheels-wheel-bases/wheel-bases/csl-elite-wheel-base-officially-licensed-for-playstation)                                                   | ✅ Verified |
| [Fanatec CSW V2.0](https://fanatec.com/eu-en/racing-wheels-wheel-bases/wheel-bases/clubsport-wheel-base-v2-servo)                                                                               | ✅ Verified |
| [Fanatec WRC Wheel Rim](https://fanatec.com/eu-en/steering-wheels/csl-elite-steering-wheel-wrc)                                                                                                 | ✅ Verified |
| [Fanatec Formula V2 Wheel Rim](https://fanatec.com/eu-en/steering-wheels/clubsport-steering-wheel-formula-v2) & [APM](https://fanatec.com/eu-en/shifters-others/podium-advanced-paddle-module)  | ✅ Verified |
| [Fanatec CSL LC Pedals](https://fanatec.com/eu-en/pedals/csl-elite-pedals)                                                                                                                      | ✅ Verified |
| [Fanatec ClubSport Pedals V1](https://www.youtube.com/watch?v=jw52Dq3SZaA)                                                                                                                      | ✅ Verified |
| [Fanatec ClubSport Pedals V3](https://fanatec.com/eu-en/pedals/clubsport-pedals-v3)                                                                                                             | ✅ Verified |
| [Fanatec ClubSport Shifter SQ V 1.5](https://fanatec.com/eu-en/shifters-others/clubsport-shifter-sq-v-1.5)                                                                                      | ✅ Verified |
| [Logitech G29 / G920](https://www.logitechg.com/en-gb/products/driving/driving-force-racing-wheel.html)                                                                                         | ✅ Verified |
| [PRO Racing Wheel](https://www.logitechg.com/en-gb/products/driving/pro-racing-wheel.html)                                                                                                      | ✅ Verified |
| [Simagic Alpha-Mini](https://us.sim-motion.com/products/simagic-alpha-mini-wheel-base)                                                                                                          | ✅ Verified |
| [Moza R16](https://mozaracing.com/pages/r16-wheelbase)                                                                                                                                          | ✅ Verified |
| [Moza R12](https://eu.mozaracing.com/products/r12-wheelbase)                                                                                                                                    | ✅ Verified |
| [Moza R9](https://eu.mozaracing.com/products/r9-wheelbase)                                                                                                                                      | ✅ Verified |
| [Moza R5](https://eu.mozaracing.com/collections/r5-bundles)                                                                                                                                     | ✅ Verified |
| [Moza R3](https://eu.mozaracing.com/collections/r3-bundles)                                                                                                                                     | ✅ Verified |
| [Thrustmaster TX](https://eshop.thrustmaster.com/en_us/tx-racing-wheel-leather-edition.html)                                                                                                    | ✅ Verified |

[comment]: <> (✅ 🔲)
Note for pedals: exclusively input readings would work; FFB pedals and haptic devices are completely different!

### Note that all other devices that use DirectInput (from the old Logitech G wheels to the advanced Simucube ones) should work

## Environment

- Unity 2021.2 or newer (the sources use C# 9) with the Input System package 1.0.2 or newer; 64-bit
  Windows Editor and Standalone only (`package.json` declares `"unity": "2021.2"`).

### Windows Version Support

The DirectInputManager should run on Windows 10 22H2 and newer (e.g., Windows 11) out of the box. The DirectInput API is available on these modern Windows versions without additional packages.

### Development Requirements

For developers working on the project:

- Visual Studio 2026 (v145 toolset; the DLL compiles with `/std:c++latest`, currently C++23)
- .NET 5 SDK for the Explorer (.NET 5 is out of support; a newer SDK builds it with a warning)
- Windows SDK (for DirectInput headers)
- C++ build tools if modifying the native DLL

### User Requirements

For end users running the built application:

- .NET 5 Runtime (Explorer only)
- Windows 10 22H2 or newer (Can be used in Windows 7+ theoretically, but not tested)
- The DirectInputForceFeedback.dll must be properly deployed alongside the application
- No special DirectX installation is required on modern Windows, as DirectInput is part of the OS
  The project provides force feedback support for DirectInput-compatible devices like joysticks, wheels, and game controllers. It's designed to work both as a standalone .NET application and within Unity projects.

### Build the DLL and the Explorer yourself

The Explorer is a small test program for the DLL. With it you can list your devices, watch their input and play every force-feedback effect without opening Unity. The repository already contains a built DLL in `Runtime/Plugins/DLL`, so you only need to build the DLL again if you change its source.

You need:

- Visual Studio 2026 with the workload **Desktop development with C++**. It installs the C++ compiler and the Windows SDK.
- The .NET SDK to build the Explorer. A current version works and prints a warning that .NET 5 is out of support.
- The [.NET 5 Desktop Runtime](https://dotnet.microsoft.com/en-us/download/dotnet/5.0) (x64) to run the Explorer. A newer .NET version does not replace it.

#### Build the DLL

1. Open `src~/DirectInputForceFeedback~/DirectInputForceFeedback.sln` in Visual Studio.
2. Set the configuration to **Release** and the platform to **x64** in the toolbar at the top of the window.
3. Choose **Build > Build Solution**.
4. The new `DirectInputForceFeedback.dll` is copied to `Runtime/Plugins/DLL` by the build itself.

#### Build the Explorer

1. Open `src~/DirectInputExplorer~/DirectInputExplorer.sln` in Visual Studio.
2. Choose **Build > Build Solution**. This solution always builds the Release version.

You can also build the Explorer in a command prompt with `dotnet build -c Release` in the folder `src~/DirectInputExplorer~/DirectInputExplorer`.

#### Start the Explorer

Run `src~/DirectInputExplorer~/DirectInputExplorer/bin/Release/net5.0-windows10.0.22000.0/DirectInputExplorer.exe`. The DLL is in the same folder.

Nothing is sent to your wheel until you attach a device and switch on an effect. STOP ALL and the Esc key release the force. The [Explorer README](src~/DirectInputExplorer~/README.md) describes the window.

### Force Feedback Axis Support

**Important Note:** This plugin was designed primarily for standard DirectInput wheelbases. Thus, it aims to support force feedback on the first/primary axis of FFB-capable devices.

The effect is created across every actuator the device enumerates (`DIDFT_AXIS` objects with `DIDOI_FFACTUATOR`), with a direction vector of 10000 on the first actuator and 0 on the others, and one `DICONDITION` per actuator carrying the same values. The current API functions do not provide individual control over secondary axes.

To properly support multiple FFB axes, the API would need to be extended with functions that:

- Allow setting different direction values per axis in the `rglDirection` array
- For condition effects, provide access to all elements in the condition array (not just `cond[0]`)
- Include axis index parameters in the update functions

These enhancements would enable support for devices with multiple force feedback axes, such as dual-motor joysticks or specialty controllers.

# Tests and engineering notes

- `src~/DirectInputManager.Tests~`: xunit tests of the managed layer (struct layouts, HRESULT handling,
  state equality used for poll change detection) that run on any OS with `dotnet test`.
- `Tests/Editor`: the same layout checks as NUnit tests for the Unity Test Runner.
- `src~/DirectInputForceFeedback~/tests/helpers_test.cpp`: tests of the DLL's platform-independent
  helpers (GUID validation, axis clamping, POV to d-pad bits, direction vector); build command in the
  file header.
- `docs/engineering-notes.md`: how the package is built and tested, how it works, and why it is
  built the way it is.

# Notice

Occasionally, calls to EnumerateDevices will take orders of magnitude longer than usual to execute (up to 60 seconds). This is caused by a Windows bug attempting to load an absent hardware device. USB Audio DACs & Corsair keyboards are known to cause this issue. Try disconnecting and reconnecting the offending USB devices. For more information, see [this](https://stackoverflow.com/questions/10967795/directinput8-enumdevices-sometimes-painfully-slow) StackOverflow post about the issue from 2012. See issue [#1](https://github.com/MrTimcakes/Unity-DirectInput/issues/1) for more info.

# Original Codebase

The original fundamentals coded by Mr.TimCakes, though, got significantly changed.

# License

This project is free Open-Source software released under the LGPL-3.0 License. Further information can be found under the terms specified in the [license](/../../blob/main/LICENSE).

<a href="https://www.flaticon.com/free-icons/drive" title="drive icons">Drive icons created by Freepik - Flaticon</a>
