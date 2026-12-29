# Magewell Direct

A video capture Media Source for **Unreal Engine 5.8.4 on Win64**. Open a Magewell USB Capture SDI 4K Pro on a standard Media Plate in the editor or at runtime. The plugin uses DirectShow inside Unreal and works with DX12. You can preview it without starting Play in Editor or running a capture app.

## Install v0.4.0 beta

Close Unreal and extract the [compiled Win64 ZIP for UE 5.8.4](https://github.com/Matty3D/UnrealMagewell/releases/download/v0.4.0/MagewellDirect-0.4.0-UE5.8.4-Win64.zip) into your project's `Plugins` directory. Replace any older MagewellDirect folder. Check for `Plugins/MagewellDirect/MagewellDirect.uplugin`. Enable **Magewell Direct** and **Media Plate** and restart if prompted.

### Build from source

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

### Choose the output mode

Version 0.4.0 adds **Resolution** and **Frame Rate** to the Magewell Media Source. Existing sources and bare URLs keep 1920 × 1080 at 24000/1001 fps. Select a preset or **Custom**, enter even dimensions, set the rate, then close and reopen the plate. Colour bars and fallback use the same settings as capture.

| Resolution presets | Output size |
| --- | --- |
| SD | 720 × 480, 720 × 576 |
| HD and 2K | 1280 × 720, 1920 × 1080, 2048 × 1080, 2560 × 1440 |
| UHD and DCI 4K | 3840 × 2160, 4096 × 2160 |

Use **24000/1001** for 23.976, **30000/1001** for 29.97 and **60000/1001** for 59.94. Use **24/1**, **25/1**, **30/1**, **50/1** or **60/1** for whole-number rates. For example, a Media Player can open `magewell://bars?mode=3840x2160@60000/1001` or `magewell://sdi?mode=1280x720@50/1`. Use a source asset for node selection.

The mode requests the **USB capture output** when the player opens. It does not detect or follow the upstream SDI signal. The player rejects a mismatched output size or rate. If the device cannot deliver the request, try a mode listed for your connection in [Magewell's Windows output table](https://magewell.com/kb/detail/0002020004/All). To check the Unreal path separately, open **Colour Bars (Internal)** at the same settings.

### Missing device or interrupted input

**Fallback to Colour Bars** is on by default. After one second without usable camera samples, the player shows moving bars and retries capture. A fresh frame replaces the bars. Turn fallback off to wait for the first frame or hold the last frame during a stall. A device-generated no-signal graphic counts as incoming video.

Filter the Output Log by `LogMagewellCapture` and `LogMagewellMedia` to check device discovery, format selection and fallback state.

### Single-node nDisplay and Multi-User

Set **Required Node Id** to the capture node's `-dc_node=` value. Other machines show bars without opening a camera when fallback is enabled. Leave the field blank to use local capture on each machine.

For Multi-User controls, install the same plugin build and use the same map, source and plate actor path on both machines. Enable nDisplay and Multi-User Editing and join the same session on the operator and editor-based render node. Unreal's Media Plate integration relays playback actions. Video stays local to the capture machine. Verify remote control on your stage before production use.

## Capture limits

- One USB Capture SDI 4K Pro (USB ID `2935:0016`). The plugin accepts progressive modes with even dimensions from 2 × 2 through 4096 × 2160 and rational rates from 1 to 240 fps. The driver, pixel format and USB bandwidth determine which combinations work. The plugin accepts the device's 23.98 interval for 24000/1001 and keeps true 24 fps distinct.
- The capture worker tries NV12, YUY2 and RGB32 in order. YUV conversion assumes limited-range BT.601 through 576 lines and BT.709 above that. RGB32 uses full range. Output is opaque BGRA8 marked as sRGB. There is no HDR or automatic colour matrix detection.
- Video only. The worker keeps the newest pending frame. Actual SDI-to-display latency depends on the device, conversion, GPU upload and presentation.

## Test

From a Visual Studio **x64 Developer Command Prompt**, run the following command with the same engine root.

```bat
Tests\Validate.cmd "C:\Program Files\Epic Games\UE_5.8"
```

The script tests mode parsing, colour conversion and synthetic DirectShow samples, then builds an isolated project under `Build` and runs a DX12/SM6 Media Plate test on Unreal's Entry map. It checks rendered bars, marker movement, playback controls, a reopen from 1080p23.976 to UHD59.94 and non-target node fallback at 720p50. The default test does not open a camera. On a machine without a Magewell, append `-MagewellNoDevice` to exercise real device discovery and the fallback timer instead.

The tests use transient objects, disable autosave and issue no level saves. Offscreen automation can advance the plate component for Pause and Play. It simulates receipt of playback events locally. Physical SDI, end-to-end latency and a networked Multi-User session require separate hardware tests.

## Licence

The plugin and tests are available under the [MIT License](LICENSE). Unreal Engine is provided separately under [Epic's terms](https://www.unrealengine.com/eula/unreal).
