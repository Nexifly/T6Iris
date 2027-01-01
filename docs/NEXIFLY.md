# Nexifly layer on T6Iris

This branch is the Nexifly 1.5.2 release: upstream T6Iris 1.5.1 (`upstream/t6-phase2` at `0acb1107`) plus the Nexifly 1.4.4 features. The version string is `1.5.2`. The owner's 1.4.4 source lived only in the `v1.4.4-preview` release asset and was merged from upstream v1.4.2 (`c608a396`). User-facing notes are in `docs/releases/1.5.2.md`. Packages are built with `tools/release/package-nexifly.ps1`.

Owner-only source lives under `core/src/Nexifly/` and `t6/src/Nexifly/`. Upstream files keep thin includes of those headers. The owner's license texts are in `licenses/`, and the owner's notice is `THIRD-PARTY.txt`.

`core/src/Nexifly/UI/ScoreboardImage.hpp` is unused. Nothing includes it. It was already unused in the 1.4.4 source. `LegacyScoreboardOverlay` still recognizes the scoreboard images that header would write. Leave the file in place.

## Features and where they live

| Feature | Owner-only files | Integration hooks |
| --- | --- | --- |
| Framing presets, camera bookmarks, framing preview, cut review | `core/src/Nexifly/UI/CameraReviewLogic.hpp`, `CameraPointPick.hpp`, `BoneRigPresets.hpp` | `CameraMenu.cpp` (`DrawFramingPreview`, `DrawCutDetails`) |
| Bone-camera FOV matching | `core/src/Nexifly/Components/BoneLensLink.hpp` | `BoneCamera.cpp`, `BoneCameraLogic.cpp` |
| Crane and orbit moves | `core/src/Nexifly/UI/CraneArc.hpp`, `OrbitArc.hpp` | `CameraMenu.cpp` |
| Camera aim baking and dolly aim follow | `core/src/Nexifly/UI/DollyAimBake.hpp`, `DollyAimPick.hpp`, `Components/DollyAimFollow.hpp` | `CameraMenu.cpp`, `DollyCamera.cpp` |
| Value/Speed graphs, key scaling, curve-preserving copy/paste | `core/src/Nexifly/UI/GraphSpeed.hpp`, `GraphKeyScale.hpp`, `GraphEasePreset.hpp`, `FaceSpeedKeys.hpp`, `UI/Components/FaceSpeedPlot.hpp` | `TimelineGraph.cpp` |
| Clip slip, stretch, ripple, track folders | `core/src/Nexifly/UI/ClipEdits.hpp`, `TimelineClipGestures.hpp`, `TimelineEditorial.hpp`, `RippleAcrossTracks.hpp`, `TimelineFolderStyle.hpp`, `Components/TimelineSlip.hpp`, `Types/TrackFolderMembership.hpp` | `Timeline.cpp`, `TimelineSelection.cpp` |
| Character swaps from local model packs | foreign pack loading stays in `ForeignAnimations` and `t6/src/Props.cpp` | character browser choice in `ActorsMenu.cpp`; packs `T6iris-cod4/mw2/mw3/bo1` character bins |
| Viewport object cycling, map materials, texture swap | `core/src/Nexifly/UI/WorldMaterialsPanel.hpp`, `WorldTextureFavorites.hpp`, `MapPickRows.hpp`, `Components/StockSurfaceTextures.hpp`, `WorldImageImport.hpp`, `SurfaceTextureSuggestions.hpp` | `VisualsMenu.cpp`, `ViewMenu.cpp`, `t6/src/Props.cpp`, `t6/src/Nexifly/MapPropPicker.hpp` |
| Prop assemblies, arrays, floors, foliage, scene variants | `PropAssembly*.hpp`, `PropArray.hpp`, `PropFloor*.hpp`, `NativeFoliageBrush.hpp`, `ScatterGuide.hpp`, `SceneVariant*.hpp`, `SceneEditorTools.hpp` | `Graphics.cpp`, `ActorsMenu.cpp`, `GameView.cpp`, `ViewMenu.cpp` |
| Viewport lights | existing light placement plus `LightSurface.hpp` and the D3D11 light drag | `Graphics.cpp`, `ViewMenu.cpp` |
| Roof-aware rain/snow, dry zone, weather art | `WeatherRoof.hpp`, `WeatherArt.hpp` | `D3D11.cpp` `DrawWeather`, `WeatherShader.hpp`, `WeatherMath`, `VisualsMenu.cpp` |
| Timed Look layers | `TimedLookGraph.hpp`, `EnvironmentLayers.hpp`, `EnvironmentScope.hpp`, `LookVariant.hpp`, `LookEditHistory.hpp` | `VisualsMenu.cpp`, `DvarControls.cpp`, `Actors.cpp` |
| VEGAS-style and custom workspaces | `WorkspacePicker.hpp`, `SavedLayouts.hpp` | `Preferences.cpp` Look page, `MenuBar.cpp`, `Layout.cpp` `MeasureWorkspace` |
| RAM preview and safer recording | `CapturePreflight.hpp`, `ShotReview.hpp`, `ShotReviewLogic.hpp` | `CaptureManager.cpp`, `CaptureMenu.cpp` |

## Why these are not addons

Upstream's addon system (`core/src/Addons/`) registers a compile-time `Definition` whose downloaded package is a helper program and its files, installed under `Plugins\T6iris\addons\<id>`. The only current addon is Ray Tracing, which needs `rthelper.exe`.

The Nexifly features are editor, timeline, camera, scene and recording behavior inside the plugin. They have no separate helper program, and they change menus, the timeline and the renderer directly. Putting them behind the addon package format would not match how that system loads code. They stay compiled-in modules under `core/src/Nexifly/` and `t6/src/Nexifly/`.

## Integration hooks in upstream files

Each upstream file below includes one or more Nexifly headers and calls into that feature. Future upstream syncs should keep these includes and the call sites.

- Camera: `core/src/UI/Components/CameraMenu.cpp`, `core/src/Components/BoneCamera.cpp`, `BoneCameraLogic.cpp`, `DollyCamera.cpp`
- Timeline: `Timeline.cpp`, `TimelineGraph.cpp`, `TimelineSelection.cpp`
- Scene and props: `Actors.cpp`, `Actors.hpp`, `ActorLogic.cpp`, `ActorsMenu.cpp`, `ActorActions.cpp`, `Graphics.cpp`, `GameView.cpp`, `ViewMenu.cpp`
- Look and weather: `VisualsMenu.cpp`, `D3D11.cpp`, `D3D11.hpp`, `DvarControls.cpp`, `Graphics/Weather.hpp`, `WeatherMath.*`, `WeatherShader.hpp`
- Recording: `CaptureManager.cpp`, `CaptureMenu.cpp`, `CaptureWatch.cpp`
- Workspaces and layout: `Preferences.cpp`, `MenuBar.cpp`, `Layout.cpp`, `LayoutMath.hpp`
- Game: `t6/src/Props.cpp`, `T6Interface.hpp`, `Theater.cpp`, `CampaignModels.cpp`
- Types and config: `Types/Actor.hpp`, `Configuration/Configuration.cpp`, `PreferencesConfiguration.*`

## Syncing a later upstream update

1. Fetch upstream and fast-forward the pure upstream branch. Do not commit Nexifly changes onto it.

   ```
   git fetch upstream t6-phase2
   git checkout upstream/t6-phase2
   git merge --ff-only upstream/t6-phase2
   git push origin upstream/t6-phase2
   ```

2. Merge that branch into the Nexifly branch.

   ```
   git checkout nexifly/phase2-sync
   git merge upstream/t6-phase2
   ```

3. Resolve conflicts by keeping the upstream structure and re-applying the Nexifly hook. Owner-only files under `core/src/Nexifly/` and `t6/src/Nexifly/` should rarely conflict. If an upstream file moved a call site, move the Nexifly include and call with it.

4. Build on Windows with Visual Studio 2022, x86, and the June 2010 DirectX SDK:

   ```
   MSBuild IWXMVM.sln /t:t6 /p:Configuration=Release /p:Platform=x86
   ```

5. Open a pull request from `nexifly/phase2-sync` into `upstream/t6-phase2` so the diff stays the Nexifly layer only. Do not merge into the fork's `main`.
