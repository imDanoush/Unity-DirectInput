# Engineering notes

Notes for anyone who wants to change this package: how the parts fit together, how to build and test them, and why some of it is built the way it is. If you only want to use the package, start with the [README](../README.md).

## How the pieces fit

```
Explorer (WinForms)                         Unity
  MainForm                                    DirectInputDevice (an Input System device)
    |                                           |  FinishSetup calls DIManager.Attach
    |                                           |  OnUpdate calls DIManager.Poll
    v                                           v
  DIManager (static class, Runtime/DirectInputManager*.cs)
    |  P/Invoke
    v
  DirectInputForceFeedback.dll
    |  hidden top-level window: cooperative level and device-change messages
    v
  dinput8.dll -> driver -> wheel
```

- `Runtime/DirectInputManager*.cs` is one partial class, `DIManager`, split by job. The main file has start-up, the device list, attach and stop. The other files are `.State` (reading and polling), `.HotPlug` (device added and removed events), `.Effects` (force-feedback effects), `.Capabilities` (what a device can do), `.Reports` (error reports) and `.Overloads` (the methods that take a `DeviceInfo` instead of a GUID). `.Native` holds the P/Invoke declarations, `.Support` the helper classes and `.Types` the public enums and structs.
- `Runtime/Plugins/VirtualInputSystemDevice.cs` turns each DirectInput device into an Input System device, so actions can be bound to it like to any other gamepad.
- `Runtime/DirectInputLogger.cs` shows problems in the Console and, in Play Mode, as a card in the Game view.
- `Runtime/Plugins/DLL/DirectInputForceFeedback.dll` is the native part. Its source is in `src~/DirectInputForceFeedback~`. Unity does not import folders whose name ends with `~`.
- `src~/DirectInputExplorer~` is a small WinForms program that uses the same DLL and the same `DIManager` code without Unity. When you work on the DLL, it saves you the wait for Unity to reload after every change.
- `Editor/PluginSelfCheck.cs` reports a DLL that cannot be loaded while the Editor is in edit mode.

Both assemblies are built for the Editor and for 64-bit Windows players only (`defineConstraints` in the `.asmdef` files is `UNITY_STANDALONE_WIN`). With any other build target, Unity skips the package.

## Build and test

If you have not built a C++ project before, follow the quick guide in the [README](../README.md#build-the-dll-and-the-explorer-yourself) first.

### The DLL

1. Open `src~/DirectInputForceFeedback~/DirectInputForceFeedback.sln` in Visual Studio 2026. The project file is set to the v145 toolset of that version.
2. Build **Release | x64**. The x64 configurations use the static C++ runtime, so the DLL does not depend on the Visual C++ runtime DLLs.
3. The post-build step copies the new DLL to `Runtime/Plugins/DLL`. Keep the `.meta` file that is already there, Unity needs its GUID.
4. Check the result in a Visual Studio developer command prompt. `dumpbin /exports Runtime\Plugins\DLL\DirectInputForceFeedback.dll` must list `GetFFBEffectStatus` and `GetSupportedFFBEffects`. `dumpbin /dependents` should list only `KERNEL32`, `USER32`, `ole32`, `OLEAUT32` and `DINPUT8`.

Only the x64 configurations are used. The package ships a 64-bit DLL.

### The managed tests

```
dotnet test src~/DirectInputManager.Tests~/DirectInputManager.Tests.csproj
```

These xunit tests cover the parts of `DIManager` that need neither a device nor the DLL: struct layouts, HRESULT handling, the diagnostics mappings and polling logic. The project compiles the real files from `Runtime/` (see the `Compile Include` line in its `.csproj`), so the layout tests cannot drift away from the shipped code. The tests run on any OS.

### The native helpers

`src~/DirectInputForceFeedback~/tests/helpers_test.cpp` tests the helpers in `DirectInputHelpers.h`: GUID validation, axis clamping, the POV-to-d-pad conversion and the direction vector. It needs no Windows headers and builds with any C++17 compiler. The command for clang is in the first lines of the file:

```
cd src~/DirectInputForceFeedback~/tests
clang++ -std=c++17 -Wall -Wextra -I../DirectInputForceFeedback helpers_test.cpp -o helpers_test && ./helpers_test
```

### The Explorer

Open `src~/DirectInputExplorer~/DirectInputExplorer.sln` in Visual Studio and run it, or run `dotnet build -c Release` in that folder. The project targets .NET 5 on Windows, x64. A newer SDK builds it as well and prints warning NETSDK1138, because .NET 5 is out of support. The build copies the DLL from `Runtime/Plugins/DLL` next to the executable.

### Unity

Open `Window > General > Test Runner` and run the EditMode tests in `Tests/Editor`. They repeat the struct layout checks of the managed tests inside Unity.

### Checks on a real wheel

The automated tests cannot drive a motor. Before a release, go through this list with a wheel attached:

1. Unplug the wheel during play, then plug it in again. The device list must follow, and input and force feedback must come back.
2. Start another program that holds the wheel while the game runs. The game must report it, and the effects must resume when the other program lets go.
3. Play every effect in the Explorer and in the samples. STOP ALL, Esc, closing the program, unplugging the wheel and pausing Unity must each release the force.
4. Play a ramp. It must run once from the start force to the end force and then stop.
5. Play a custom force on a wheel that reports `GUID_CustomForce`.
6. Switch the autocenter setting while the wheel is attached.
7. If you have a wheel with two actuators, check that the force pulls along the steering axis only.
8. In the Editor, change a script so that the domain reloads while a wheel is attached, then unplug the wheel.
9. In a clean project, import each sample on its own, then all of them together, then make a Windows player build.

## How it works

### Start-up and devices

`DIManager.Initialize()` calls `StartDirectInput` in the DLL and registers a callback for device changes. In Unity, the DLL is also started by `UnityPluginLoad`, which Unity calls when it loads the plugin.

`EnumerateDevices` asks the DLL for the list of game controllers. The DLL scans twice: once for attached devices, and once more with the force-feedback flag to learn which devices can produce forces. A failed scan returns -1. `DIManager` then keeps its previous list instead of dropping every attached device.

`Attach(guid)` calls `CreateDevice` in the DLL, which sets the joystick data format, sets the cooperative level (exclusive, background) and acquires the device. `Destroy(guid)` releases it.

### Input

For every device, `DirectInputDevice` registers an Input System layout named `DI_<product name>` and adds a device whose product is `DID_<product name>` and whose serial is the DirectInput instance GUID.

On every input update the device calls `DIManager.Poll`, which reads the state through the DLL. The state is passed to the Input System only when it changed, so an idle wheel costs one read and one comparison per frame. If the read fails (device unplugged, input lost), nothing is sent, because a zeroed state would look like full steering lock.

The `CenterAxis` processor maps an axis to the range -1 to 1, and `SmartInvert` flips it.

### Force feedback

An effect is created with `EnableFFBEffect(guid, type)` and removed with `DestroyFFBEffect`. The DLL builds one DirectInput effect that spans every actuator axis of the device, with full gain and no end time, and starts it at zero force. Nothing moves the wheel until your code calls one of the `Update...` methods.

- Constant force takes a magnitude from -10000 to 10000. The periodic effects (sine, square, triangle, sawtooth) take a magnitude from 0 to 10000, a period in microseconds and an offset.
- The condition effects (spring, damper, friction, inertia) take an offset, two coefficients, two saturations and a dead band.
- A ramp plays once from a start force to an end force over a duration in microseconds. A ramp cannot run forever, so every update plays it again.
- A custom force is a list of samples, each from -10000 to 10000, played at a sample period. If the device refuses a custom force, the DLL plays the samples through a constant force instead.

The `Update...Simple` methods are shortcuts for the samples. They create the effect when it is missing.

DirectInput returns a positive value for some successful calls: 3 when the parameters were stored but not sent to the device, 4 when the effect had to be restarted, 8 and 12 when the device clipped the values. Test `DIManager.LastHResult >= 0` for success, not `== 0`. The public methods return `bool` and do this for you.

### Hot-plug

The DLL creates a hidden top-level window and asks Windows to send it device-change messages for HID devices. When a wheel is plugged in or removed, the window receives `WM_DEVICECHANGE` and the DLL calls back into `DIManager`. The callback waits 150 ms for further messages and then rescans the device list once. Devices that disappeared raise `OnDeviceRemoved`, new ones raise `OnDeviceAdded`.

The events arrive on the thread that called `DIManager.Initialize`. That thread must process Windows messages, which Unity's main thread and the Explorer's UI thread both do.

### Threading

The managed code can scan for devices on a worker thread while the main thread polls. One recursive mutex in the DLL lets only one caller at a time touch DirectInput. The mutex is held for a whole device scan, so a poll waits until the scan is finished. On some systems a scan takes a long time (see "Notice" in the README).

### Error reports

Failed calls go through `Check` in `DIManager`. It stores the HRESULT in `LastHResult` and a readable text in `LastError`, and it reports the failure once through `DirectInputLogger.Report`. A call that keeps failing on every frame is reported once, and once more when it works again. The logger writes to the Console and shows a card in the Game view. You can turn the cards off with `DirectInputLogger.Enabled = false` or with the `DIRECTINPUT_DISABLE_TOASTS` scripting define.

## Why it is built this way

### A hidden window owned by the DLL

DirectInput needs a top-level window for the cooperative level. The window must belong to the process and must stay alive while the device is in use. The foreground window does not qualify, because it can belong to another program. The same window receives the device-change messages, so one window does both jobs. SDL uses the same approach for its haptic support.

### One lock instead of many

The DLL is small and device scans are rare, so a single recursive lock is enough. It is recursive because the device-change callback can call back into the DLL on the window's thread while a scan is running.

### Force along the first actuator only

An effect gets a direction of 10000 on the first actuator and 0 on the others. With 10000 on every actuator, a wheel with two actuators pulled diagonally and split the force between them. Microsoft's sample and SDL pass 0 for a single axis. This package keeps a non-zero value because a wheel was once reported to misread 0 (commit 8a4e3d7, unverified), and both values are valid for one axis.

### Full saturation in the simple methods

A saturation of 0 switches the effect off on devices that support saturation. The simple methods therefore send 10000.

### A ramp with a duration

DirectInput does not accept a ramp without an end. The ramp is created with a duration of one second, and every update sets the duration you pass and starts the ramp again.

### Poll before read

Some devices refresh their state only when they are polled. The DLL polls before every read and ignores the result of the poll, because devices that do not need it return `DI_NOEFFECT`.

### Nothing starts a force by itself

Attaching a device, listing its effects or loading a settings file creates no effect. An effect starts when your code enables it, and it starts at zero force. The `DEBUG1` export only reports values, it does not change a force.

### A dead-man timer for constant force

With the DLL's `SetConstantForceDeadman(guid, graceMs)`, every constant-force update also sets an end time a little ahead. If the game stops updating because it crashed or froze, the wheel stops by itself when that time passes. Without the timer, a constant force has no end time.

On a Fanatec CSL DD, a constant force left behind by a killed process kept playing until `DISFFC_RESET` was sent. That is the command behind `DIManager.TryResetFFBDevices`.

## Known limits and open work

- Only the first actuator gets the force. There is no way to address a second axis.
- A device scan blocks the game for its duration. Running the two scans outside the DLL lock would fix this.
- `GetPluginVersion` always returns 1 and the managed code never calls it. An old DLL next to new scripts is noticed only when an export is missing.
- The three sample packages share some asset GUIDs. Importing a second sample can overwrite files of the first.
- The NWH Vehicle Physics 2 sample needs Input System 1.1 or newer. The package declares 1.0.2.
- After a failed scan, the Explorer keeps its old device list and does not show the failure.
- Device names are passed as ANSI text, while the DLL writes UTF-8. Names with characters outside the code page can show up garbled.
- A device that cannot be reacquired is tried again on every call, once per frame.
- The hints for wheels without force feedback (vendor software not running, console mode) are guesses based on the USB vendor ID. They have not been checked against the vendors' documentation.
