# GBufferCapture

This plugin adds `AGBufferCaptureActor`, a placeable actor that:

- follows the player camera and drives UnrealCV `FusionCamSensor`
- captures lit / depth / normal / optical-flow / object-mask outputs
- writes lightweight `.raw` frame sequences into `Saved/GBufferCapture` by default
- queues raw frame writes on background threads instead of compressing PNG on the game thread
- can still export PNG directly when `OutputFormat` is changed to `PNG`

The project root includes:

- `gbuffer_raw_to_png.py` for offline `.raw` to `.png` conversion
- `gbuffer_to_mp4.py` for offline conversion of PNG frame folders to videos

Typical workflow:

```powershell
python "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\gbuffer_raw_to_png.py" "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture" --clean
python "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\gbuffer_to_mp4.py" "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture_png" 30 --combined-fps 20
```

Or combine both offline steps:

```powershell
python "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\gbuffer_raw_to_png.py" "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture" --clean --make-video
```

Depth is stored at capture time as raw `float32`. The PNG conversion normalizes it by `DepthNormalizationDistance` for visualization.
