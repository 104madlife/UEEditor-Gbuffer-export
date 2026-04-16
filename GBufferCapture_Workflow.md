# GBuffer Capture 采集方案说明

本文档总结当前 `FreeFPSTemplateTutorial` 项目中的 GBuffer/多模态采集方案。当前实现已经从最早设想的“手写 Post Process Material + SceneCapture2D”方案，切换为“自定义 UE C++ 插件 + UnrealCV FusionCamSensor”的方案。

## 1. 设计思路

### 1.1 总体架构

当前方案由三部分组成：

- `GBufferCapture` 项目插件：提供 `AGBufferCaptureActor`，负责跟随玩家相机、设置采集分辨率、触发各通道采集、写入 raw 数据和 metadata。
- `UnrealCV` 插件：提供 `UFusionCamSensor`，负责真正从 UE 渲染管线中取出 lit、depth、normal、optical flow、object mask 等数据。
- 离线 Python 脚本：负责把运行时生成的轻量 `.raw` 帧转换成 `.png`，再进一步转成单通道视频和 3x2 拼接视频。

运行时的数据流大致如下：

```text
PlayerCameraManager
  -> AGBufferCaptureActor::SyncToPlayerCamera
  -> UFusionCamSensor
  -> GetLit / GetDepth / GetNormal / GetFlow / GetSeg
  -> .raw frame folders + raw_metadata.json
  -> gbuffer_raw_to_png.py
  -> gbuffer_to_mp4.py
```

### 1.2 怎么截取 buffer

`AGBufferCaptureActor` 内部创建了一个 `UFusionCamSensor` 子组件，而不是多个普通 `SceneCaptureComponent2D`。每次采集时，Actor 调用 UnrealCV 提供的接口读取不同通道：

- `GetLit(..., ELitMode::Lit)` 输出当前视角的 lit/RGB 画面。
- `GetDepth(...)` 输出 depth float 数组。
- `GetNormal(...)` 输出 normal 可视化颜色。
- `GetFlow(...)` 输出 optical flow 可视化颜色。
- `GetSeg(..., ESegMode::AnnotationComponent)` 输出 object mask/segmentation 颜色。

Actor 每 Tick 会先同步到玩家当前相机，然后按 `CaptureEveryNFrames` 判断是否采集当前帧。采集成功后每个通道写到独立目录：

```text
Saved/GBufferCapture/lit/frame_000000.raw
Saved/GBufferCapture/depth/frame_000000.raw
Saved/GBufferCapture/normal/frame_000000.raw
Saved/GBufferCapture/mv/frame_000000.raw
Saved/GBufferCapture/object_mask/frame_000000.raw
Saved/GBufferCapture/raw_metadata.json
```

### 1.3 怎么创建材质

最早的文档方案里提到需要自己创建 Post Process Material，例如 SceneDepth、WorldNormal、MotionVector 等材质，再挂到 SceneCapture2D 上分别输出。当前实现没有要求用户手动创建这些 Post Process Material。

现在的做法是复用 UnrealCV `FusionCamSensor` 已经封装好的采集能力。也就是说，材质和渲染模式的细节主要在 UnrealCV 插件内部处理，我们自己的 `GBufferCapture` 插件不再手工维护材质资产，也不再在 Actor 里暴露材质槽位。

这带来的好处是：

- 实现更稳定，不容易再出现“3 路都是 Lit RGB”的问题。
- Object mask、flow 等 UnrealCV 已经支持的通道可以直接接入。
- 蓝图项目也可以通过项目插件方式使用，不需要先把主项目整体改造成 C++ 项目。

代价是：

- 输出格式和语义会受 UnrealCV 实现约束。
- 如果未来要精确定义某个自定义 GBuffer 通道，可能仍需要深入 UnrealCV 或补充自定义渲染 pass/material。

### 1.4 和 UnrealCV 的联动

`GBufferCapture` 插件在 Build.cs 中依赖 `UnrealCV` 模块。`AGBufferCaptureActor` 中直接引用 `UFusionCamSensor`，并在构造函数中创建它：

```cpp
FusionSensor = CreateDefaultSubobject<UFusionCamSensor>(TEXT("FusionSensor"));
FusionSensor->SetupAttachment(SceneRoot);
```

运行时联动方式是：

- `BeginPlay` 中设置 `FusionSensor` 的 film size，也就是采集分辨率。
- 每 Tick 调用 `SyncToPlayerCamera`，把 `FusionSensor` 的位置、旋转、FOV 同步到玩家相机。
- 需要采集时调用 UnrealCV 的 `GetLit`、`GetDepth`、`GetNormal`、`GetFlow`、`GetSeg`。

注意：`SetFilmSize` 现在只在 `BeginPlay` 调用一次，不再每帧重复设置，避免不必要的运行时开销和潜在不稳定。

## 2. 具体采集流程

### 2.1 UE 内采集

1. 打开项目 `D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial`。
2. 在关卡中放置或使用已有的 `GBufferCaptureActor`。
3. 在 Details 面板里设置分辨率、采集间隔、输出格式和通道开关。
4. 运行 Play。
5. `GBufferCaptureActor` 自动跟随玩家第一人称相机。
6. 每当满足 `CaptureEveryNFrames` 条件时，Actor 采集当前视角的 5 个通道。
7. 默认以 `.raw` 方式写入 `Saved/GBufferCapture`。
8. 结束 Play 时，Actor 等待后台 raw 写盘队列清空。
9. 结束时覆盖写入最终版 `raw_metadata.json`，记录分辨率、参数、通道、采集帧数、采集 FPS、Tick FPS、丢帧数和异步 flush 等待时间。

### 2.2 运行时输出格式

默认 `OutputFormat = Raw`。

各通道 raw 格式为：

- `lit`：`BGRA8`，每像素 4 字节。
- `normal`：`BGRA8`，每像素 4 字节。
- `mv`：`BGRA8`，每像素 4 字节，目前来自 UnrealCV optical flow 可视化输出。
- `object_mask`：`BGRA8`，每像素 4 字节。
- `depth`：`float32`，每像素 4 字节，运行时保存的是 float depth 数组，不在写 raw 时压成 8-bit 图片。

### 2.3 raw 转 PNG

采集结束后运行：

```powershell
python "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\gbuffer_raw_to_png.py" "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture" --clean
```

默认输出到：

```text
D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture_png
```

转换逻辑：

- `lit/normal/mv/object_mask` 从 BGRA 转成 PNG RGBA。
- `depth` 从 float32 读取，按 `raw_metadata.json` 里的 `depth_normalization_distance` 归一化，再输出灰度 PNG。
- 如果需要 16-bit depth PNG，可以加 `--depth-16bit`。

### 2.4 PNG 转视频

转换单通道视频和 3x2 拼接视频：

```powershell
python "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\gbuffer_to_mp4.py" "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture_png" 30 --combined-fps 20
```

也可以 raw 转 PNG 后立刻转视频：

```powershell
python "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\gbuffer_raw_to_png.py" "D:\Program Files\Epic Games\FabDownloads\FreeFPSTemplateTutorial\Saved\GBufferCapture" --clean --make-video
```

视频输出目录：

```text
Saved/GBufferCapture_png/video
```

其中 `combined_3x2_20fps.mp4` 是给同事快速观看效果的拼接视频。

## 3. 插件参数介绍

### 3.1 基础参数

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `bAutoStartOnBeginPlay` | `true` | Play 开始后是否自动开始采集。 |
| `bFollowPlayerCamera` | `true` | 是否让采集 Actor 跟随玩家相机。通常应保持开启。 |
| `PlayerIndex` | `0` | 要跟随的玩家控制器索引。单人项目一般为 0。 |
| `TargetWidth` | `1280` | 采集宽度。 |
| `TargetHeight` | `720` | 采集高度。 |
| `CaptureEveryNFrames` | `1` | 每隔多少个游戏 Tick 采集一次。1 表示每 Tick 都尝试采集。 |
| `SaveDirectory` | 空 | 输出目录。为空时使用 `ProjectSavedDir/GBufferCapture`。 |
| `OutputFormat` | `Raw` | 输出格式。推荐 `Raw`，可切换为 `PNG` 兼容旧流程。 |
| `MaxPendingRawWrites` | `120` | 后台 raw 写盘任务最多积压数量，超过后会丢弃新写盘任务并记录 warning。 |
| `DepthNormalizationDistance` | `10000.0` | depth 转 PNG 可视化时的归一化距离。raw depth 本身不被这个值改变。 |

### 3.2 通道开关

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `bCaptureLit` | `true` | 是否采集 lit/RGB。 |
| `bCaptureDepth` | `true` | 是否采集 depth。 |
| `bCaptureNormal` | `true` | 是否采集 normal。 |
| `bCaptureMotion` | `true` | 是否采集 optical flow。目录名仍为 `mv`。 |
| `bCaptureObjectMask` | `true` | 是否采集 object mask/segmentation。 |

### 3.3 视频相关参数

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `bRunFfmpegOnEndPlay` | `false` | 是否在 EndPlay 自动启动 ffmpeg。当前 raw 流程不建议依赖它，推荐离线脚本处理。 |
| `FfmpegExecutable` | `ffmpeg` | ffmpeg 可执行文件路径。 |
| `OutputVideoFps` | `30` | 直接 PNG 输出模式下，自动转视频使用的 fps。 |

### 3.4 metadata 字段

`raw_metadata.json` 会记录本次采集概况，重要字段包括：

| 字段 | 说明 |
| --- | --- |
| `width` / `height` | 本次采集分辨率。 |
| `depth_normalization_distance` | depth 转 PNG 时使用的可视化归一化距离。 |
| `capture_summary.capture_every_n_frames` | 本次采集使用的采样间隔。 |
| `capture_summary.enabled_channels` | 本次启用的通道。 |
| `capture_summary.captured_frame_count` | 采集开启期间实际触发的采集帧数。 |
| `capture_summary.capture_active_seconds` | `StartCapture` 到 `StopCapture` 的墙钟时间。 |
| `capture_summary.capture_output_fps` | `captured_frame_count / capture_active_seconds`，用于评估实际采集速度。 |
| `capture_summary.game_tick_fps_during_capture` | 采集期间 Actor Tick 频率，用于判断游戏本身是否被拖慢。 |
| `capture_summary.dropped_raw_write_count` | raw 写盘队列满时丢弃的写入任务数。 |
| `capture_summary.pending_raw_writes_at_stop` | StopCapture 瞬间尚未完成的 raw 写盘任务数。 |
| `capture_summary.async_flush_wait_seconds` | EndPlay 等待后台写盘队列清空的耗时。 |
| `capture_summary.timing_excludes_async_flush` | 标记 FPS 统计没有把异步 flush 等待时间算进去。 |

## 4. 目前存在的问题

### 4.1 采集性能仍然偏重

虽然已经把 PNG 压缩挪到离线阶段，并且 raw 写盘改成后台队列，但性能瓶颈不只在写盘。当前每次采集仍然需要通过 UnrealCV/FusionCamSensor 触发多个通道的渲染和读回。多通道、高分辨率、每 Tick 采集时，游戏帧率仍可能明显下降。

后续优化方向：

- 降低采集分辨率。
- 增大 `CaptureEveryNFrames`，降低采集频率。
- 只启用当前实验真正需要的通道。
- 研究 UnrealCV 内部是否能减少重复渲染或同步 GPU readback。
- 考虑分帧采集不同通道，例如第 N 帧采 depth/normal，第 N+1 帧采 lit/object mask。

### 4.2 depth 和 normal 的语义仍需进一步确认

`depth` raw 当前保存的是 UnrealCV `GetDepth` 返回的 float 数组，转 PNG 时才做归一化可视化。这个流程保留了比 8-bit PNG 更高的信息量。

但仍需要通过实验确认：

- depth 的单位是否稳定对应 UE world unit。
- depth 是 camera-space depth、view depth，还是经过 UnrealCV 处理后的距离。
- normal 输出是原始法线编码还是 UnrealCV 可视化后的颜色。
- normal 的坐标系是 world space、view space，还是其他约定。

### 4.3 optical flow 不是严格意义上的 UE Motion Vector

当前 `mv` 目录使用的是 UnrealCV `GetFlow` 输出，更准确地说是 optical flow 通道，不一定等同于 UE 渲染管线里的 GBuffer Motion Vector 真值。

如果后续任务需要严格的 per-pixel motion vector，需要进一步验证 UnrealCV flow 的定义，或者额外实现 UE motion vector buffer 的直接导出。

### 4.4 object mask 颜色和资产映射需要管理

`object_mask` 使用 `ESegMode::AnnotationComponent`。它可以输出不同资产或组件的颜色标记，但颜色到具体对象的映射关系需要进一步整理。如果要作为训练数据使用，建议额外导出 object id / class id / color map 表。

### 4.5 raw 文件体积较大

raw 写盘省去了 PNG 压缩 CPU 开销，但文件体积会比 PNG 大很多。以 1280x720 为例：

- 单个 BGRA8 通道约 3.5 MB/帧。
- 单个 float32 depth 通道约 3.5 MB/帧。
- 5 个通道约 17.6 MB/帧。

如果长时间采集，磁盘占用会快速增长。建议按实验需要控制采集时长，并定期清理旧数据。

### 4.6 异步写盘队列可能丢帧

`MaxPendingRawWrites` 是保护阀。如果磁盘写入速度跟不上采集速度，后台队列达到上限后，新写入任务会被丢弃，避免内存无限增长。是否发生丢弃可以看 `raw_metadata.json` 里的 `dropped_raw_write_count`。

如果这个值大于 0，说明这次采集数据不完整，需要降低分辨率、降低通道数、降低采集频率，或换更快的 SSD。

### 4.7 当前自动视频流程主要面向展示

`gbuffer_to_mp4.py` 生成的视频，特别是 depth 的伪彩色和 3x2 拼接视频，主要用于人眼检查和汇报展示，不应作为训练或精确数值分析的数据源。精确分析应优先读取 raw，尤其是 depth float32 raw。

