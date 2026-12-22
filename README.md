# Magewell Direct

A video capture Media Source for **Unreal Engine 5.8.4 on Win64**. Open a Magewell USB Capture SDI 4K Pro on a standard Media Plate in the editor or at runtime. The plugin uses DirectShow inside Unreal and works with DX12. You can preview it without starting Play in Editor or running a capture app.

## Build and install

Use a UE 5.8.4 installation with the Windows C++ toolchain and Windows SDK. From the repository root in Command Prompt, pass the engine installation directory to the build script.

```bat
BuildPlugin.cmd "C:\Program Files\Epic Games\UE_5.8"
```

1. Close Unreal. Copy the **entire** output folder printed by the script into your project's `Plugins` directory. The first build writes to `Build\MagewellDirect`. Later builds use a fresh directory.
2. Check for `YourProject\Plugins\MagewellDirect\MagewellDirect.uplugin`. Keep one copy of the plugin in the project.
3. Enable **Magewell Direct** and **Media Plate** in the editor. Restart if prompted.

For a C++ project you can also copy [Plugin/MagewellDirect](Plugin/MagewellDirect) into the project's `Plugins` directory and rebuild the editor target.

## Show the feed in the editor

1. Close any other application or preview using the capture device.
2. In the Content Browser, choose **Add → Media → Magewell Media Source**. Leave **Input** on **Magewell SDI (Native DirectShow)** for capture, or select **Colour Bars (Internal)** to test without opening a device.
3. Add a **Media Plate** actor to the level. In its component settings choose **Asset**, select the source and enable **Play on Open**.
4. Enable **Realtime** in the viewport. Click **Open** on the plate. The plate manages its own Media Player and Media Texture.

**Pause** holds the picture while capture continues. **Play** resumes at the latest frame. **Close** releases the device. Close and reopen after changing source settings. Disable **Auto Play** if the plate should wait for a manual Open at runtime.

### Missing device or interrupted input

**Fallback to Colour Bars** is on by default. After one second without usable camera samples, the player shows moving bars and retries capture. A fresh frame replaces the bars. Turn fallback off to wait for the first frame or hold the last frame during a stall. A device-generated no-signal graphic counts as incoming video.

Filter the Output Log by `LogMagewellCapture` and `LogMagewellMedia` to check device discovery, format selection and fallback state.

### Single-node nDisplay and Multi-User

Set **Required Node Id** to the capture node's `-dc_node=` value. Other machines show bars without opening a camera when fallback is enabled. Leave the field blank to use local capture on each machine.

For Multi-User controls, install the same plugin build and use the same map, source and plate actor path on both machines. Enable nDisplay and Multi-User Editing and join the same session on the operator and editor-based render node. Unreal's Media Plate integration relays playback actions. Video stays local to the capture machine. Verify remote control on your stage before production use.

## Capture limits

- One USB Capture SDI 4K Pro (USB ID `2935:0016`) at 1920 × 1080 progressive, 24000/1001 fps. A true 24.000 fps mode is outside the supported range.
- The capture worker tries NV12, YUY2 and RGB32 in order. YUV uses limited-range BT.709, RGB32 uses full range. Output is opaque BGRA8 marked as sRGB.
- Video only. The worker keeps the newest pending frame. Actual SDI-to-display latency depends on the device, conversion, GPU upload and presentation.

## Test

From a Visual Studio **x64 Developer Command Prompt**, run the following command with the same engine root.

```bat
Tests\Validate.cmd "C:\Program Files\Epic Games\UE_5.8"
```

The script tests colour conversion and synthetic DirectShow samples, then builds an isolated project under `Build` and runs a DX12/SM6 Media Plate test on Unreal's Entry map. It checks the rendered bars, moving marker, playback controls and non-target node fallback. The default test does not open a camera. On a machine without a Magewell, append `-MagewellNoDevice` to exercise real device discovery and the fallback timer instead.

The tests use transient objects, disable autosave and issue no level saves. Offscreen automation can advance the plate component for Pause and Play. It simulates receipt of playback events locally. Physical SDI, end-to-end latency and a networked Multi-User session require separate hardware tests.

## Licence

The plugin and tests are available under the [MIT License](LICENSE). Unreal Engine is provided separately under [Epic's terms](https://www.unrealengine.com/eula/unreal).
