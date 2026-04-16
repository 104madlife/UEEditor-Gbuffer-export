# UEEditor-Gbuffer-export

UEEditor-Gbuffer-export is a UE Editor data-capture plugin bundle for collecting multi-modal GBuffer-style data while playing a level in the Unreal Editor.

The goal is to make it possible to enter Play mode, move around with the normal player camera, and export synchronized frame sequences such as lit RGB, depth, normal, optical flow, and object mask for debugging, dataset generation, and visual inspection.

## What Is Included

This repository contains two UE plugins:

- `Plugins/Unrealcv-new`: the UnrealCV-based sensor implementation used to read render modalities from Unreal Engine.
- `Plugins/GBufferCapture`: a lightweight capture actor wrapper that follows the player camera, drives `UFusionCamSensor`, writes raw frames asynchronously, and records capture metadata.

The root document `GBufferCapture_Workflow.md` provides the detailed Chinese workflow notes for the current implementation.

## Main Idea

The capture workflow uses UnrealCV's `UFusionCamSensor` instead of manually wiring multiple `SceneCaptureComponent2D` components and Post Process Materials. `GBufferCaptureActor` synchronizes the sensor to the active player camera during Play mode, then calls UnrealCV capture APIs for each enabled modality.

By default, frames are written as lightweight `.raw` files during gameplay to avoid expensive per-frame PNG compression on the game thread. Offline scripts can later convert raw frames into PNG sequences and MP4 videos.

## Basic Usage

1. Copy the plugins under `Plugins/` into the target UE project's `Plugins` directory.
2. Enable the plugins in the UE project and compile the project.
3. Add `GBufferCaptureActor` to the level.
4. Configure capture resolution, enabled channels, output directory, and capture interval in the actor Details panel.
5. Press Play in the UE Editor and move around normally.
6. Stop Play to flush pending raw writes and finalize `raw_metadata.json`.
7. Convert raw frames to PNG or videos with the helper scripts from your project workflow.

See `GBufferCapture_Workflow.md` for the current detailed setup, parameter list, raw format notes, conversion commands, and known limitations.

## Captured Modalities

The current `GBufferCaptureActor` can export:

- Lit RGB
- Depth
- Normal
- Optical flow, stored in the `mv` folder for compatibility with the earlier workflow
- Object mask / segmentation

## Notes

This repository is focused on source code and workflow documentation. It intentionally excludes generated UE folders such as `Binaries`, `Intermediate`, `Saved`, and `DerivedDataCache`.

Depth raw frames are stored as `float32`. Other image-like modalities are stored as `BGRA8`. The visualization PNGs and MP4 videos are intended for inspection; use raw files for precise numeric analysis.
