# 15. What is ported: every script function, and what is left

[Home](Home) · previous: [Engine functions](Engine-functions) · next: [Hidden content](Hidden-content)

Counted on 2026-12-21 from the source (the functions registered in `src/engine/script/api_*.cpp`), the
896 names of the engine's script API (`src/engine/script/api_names.inc`) and the PC scripts of chapter 1
(the PC scripts' disassembly, every global name they read). The tables were produced by a small script
that compares those three lists; it is not part of the repository, so after a change the counts are
redone by hand or by a similar script. No script function has been added since 2026-12-21.
[Script API](Script-API) describes what each function does; this page is the checklist.

## In numbers

| | Functions | Ported | Left | Ported % | Left % |
|---|---:|---:|---:|---:|---:|
| The whole engine script API (all Telltale games of this engine) | 896 | 297 | 599 | 33.1 % | 66.9 % |
| The ones chapter 1's PC scripts name | 276 | 227 | 49 | 82.2 % | 17.8 % |
| The ones chapter 1 actually runs | 227 | 227 | 0 | 100 % | 0 % |

**In plain words:** the port has every script function that chapter 1 really uses. The 49 it names
but lacks sit on paths that never run in the PC game (checked call site by call site on 2026-12-17;
the reasons are in the table below). The other 620 functions of the engine are for other
games and platforms (Xbox, mail, the iPad store, SQL, physics...) and are not needed for this game.
Chapters 2 to 5 needed only 5 more, now ported: see the next section.

## Chapters 2 to 5: what they need on top of chapter 1

> **Spoiler warning:** a few details below hint at the story of chapter 5.

Counted on 2026-12-21 the same way, from each chapter's own PC scripts: each chapter's `.lenc` scripts
were decrypted with that chapter's key, which is in its own exe (chapters
3 and 4 also have encrypted archives, read with the same key).

| Chapter | Functions its scripts name | The port has | Lacks | Ported for it on 2026-12-21 |
|---|---:|---:|---:|---|
| 1 | 276 | 227 | 49 | - |
| 2 | 272 | 223 | 49 | `AgentCollide` (map.lua) |
| 3 | 271 | 222 | 49 | `AgentGetWalkAnimatorIdleController` (finale.lua) |
| 4 | 271 | 222 | 49 | `ShaderHideTexture` (episode.lua, 3 calls) |
| 5 | 273 | 224 | 49 | `AgentCollide` (episode.lua), `AgentGetWalkAnimatorIdleController` (finale.lua), `DialogJumpToBranch` (crossroadsswordfight.lua, 3 calls), `PropertyImportKeyValues` (episode.lua, 2 calls) |

**In plain words:** all five chapters use nearly the same functions. Chapters 2 to 5 needed only
5 that chapter 1 does not use. **All 5 are ported now** (`src/engine/script/api_later.cpp`,
2026-12-21), so on the script side every chapter has every function it really uses. The 49 that
each chapter still lacks are chapter 1's leftovers, called from the same places as in chapter 1:
developer tools, Windows settings, start-up settings and `vector.lua`'s maths. The physics
functions are still called by nothing.

What the 5 do, and how they were checked (on 2026-12-21 on chapter 1's data; all five chapters have been
played through on the PC by the automatic player since):

- `AgentCollide(a, b)`: whether two objects' boxes overlap, the same test as the trigger boxes.
- `AgentGetWalkAnimatorIdleController(agent)`: the controller of the character's idle animation.
  Checked: Guybrush's, which is playing.
- `ShaderHideTexture(agent, texture, hide)`: hides, or shows again, the parts of a model that use
  one texture. Checked: Guybrush's clothes and face disappear while his hands stay; showing them
  again gives the identical frame.
- `DialogJumpToBranch(nil, branch)`: the running conversation goes on in another branch when its
  current line ends. Checked: McGee's dialog, jumped to "MAP", offers the map branch's four
  questions instead of the first four.
- `PropertyImportKeyValues(set, from)`: copies a set's keys and parents into another (chapter 5
  swaps Guybrush's model for the ghost one this way). As in the original, the parents' keys are
  copied after the set's own.

Other things the later chapters need, beyond the script functions:

- **One data format changed.** Every chapter's files use the same file-format versions as chapter 1,
  except one: the meshes' triangle sets (`D3DMesh::TriangleSet`) have a newer version from
  chapter 2 on. The mesh reader has it since 2026-12-24 (one member more, `mOverride3DAlpha`;
  patch 0057).
- **Encrypted archives** in chapters 3 and 4: file table and data chunks, with the chapter's exe key like the
  scripts. The archive reader does it since 2026-12-25 (8b52828; [Data formats](Data-formats), 3.2).
- **What the chapters do in their data** rather than in scripts showed only by running them. All of them play through
  on the PC (chapter 2 since 2026-12-24, 3 since 2026-12-25, 4 and 5 since 2026-12-26), none has been played through on
  the Vita; what each needed besides is in [Chapter 1 inside](Chapter-1-inside) (6.10 to 6.13).
- The file types are the same in all five chapters. The scripts are new for each chapter's places,
  but they run in the same Lua.

The script API is only one part of the port. The rest (drawing, animation, sound, walking, dialogs,
saving) is the engine itself, described in [How Telltale Tool works](How-Telltale-Tool-works), [Chapter 1 inside](Chapter-1-inside) and [Porting to the PS Vita](Porting-to-the-PS-Vita); open problems in the game are in
`RECON.md` and [Chapter 1 inside](Chapter-1-inside).

## Called by chapter 1 but not ported (49)

| Function | Calls in ch. 1 | Why it is not needed |
|---|---:|---|
| `AgentDestroy` | 1 | developer tools (tools.lua) |
| `AgentGetChildren` | 1 | developer tools (tools.lua) |
| `AgentGetClassProperties` | 4 | developer tools (tools.lua, assets.lua) |
| `AgentSetSceneProperty` | 1 | developer tools (assets.lua) |
| `AgentIsReferenced` | 1 | developer tools (tools.lua, assets.lua) |
| `FileCompleteName` | 3 | developer tools (tools.lua, assets.lua) |
| `FileGetProjectDirectory` | 1 | developer tools (tools.lua, assets.lua) |
| `FileCopy` | 1 | developer tools (tools.lua, assets.lua) |
| `Vector` | 66 | replaced by the game's own vector.lua |
| `VectorSubtract` | 9 | replaced by the game's own vector.lua |
| `VectorCross` | 1 | replaced by the game's own vector.lua |
| `VectorDot` | 6 | replaced by the game's own vector.lua |
| `VectorDistance` | 19 | replaced by the game's own vector.lua |
| `VectorLength` | 3 | replaced by the game's own vector.lua |
| `VectorAdd` | 16 | replaced by the game's own vector.lua |
| `VectorScale` | 10 | replaced by the game's own vector.lua |
| `VectorScaleInPlace` | 4 | replaced by the game's own vector.lua |
| `VectorNormalize` | 7 | replaced by the game's own vector.lua |
| `VectorNormalizeInPlace` | 4 | replaced by the game's own vector.lua |
| `DeveloperKeyPressed` | 1 | opens the developer menu (see [Hidden content](Hidden-content)) |
| `WalkAnimatorUseCurrentPriorities` | 1 | start-up setting (_project.lua); the port's walking already follows chapter 1's rules |
| `RegistryKeyExists` | 1 | Windows registry |
| `RegistryGetValue` | 9 | Windows registry |
| `RegistrySetValue` | 1 | Windows registry |
| `GameSetName` | 1 | start-up / platform setting, no effect in the port |
| `GameSetFriendlyName` | 1 | start-up / platform setting, no effect in the port |
| `ActivateSystemHUD` | 1 | start-up / platform setting, no effect in the port |
| `SuspendSystemExits` | 3 | start-up / platform setting, no effect in the port |
| `OutlinerAddAgentScriptCommand` | 5 | developer tools (tools.lua, assets.lua) |
| `OutlinerAddSceneScriptCommand` | 6 | developer tools (tools.lua, assets.lua) |
| `PhysicsSetDoneMovingCallback` | 1 | defined in physics.lua, called by nothing |
| `PhysicsMoveAgentToByTime` | 1 | defined in physics.lua, called by nothing |
| `PhysicsMoveAgentToBySpeed` | 1 | defined in physics.lua, called by nothing |
| `PhysicsMoveAgentThroughByTime` | 1 | defined in physics.lua, called by nothing |
| `PhysicsMoveAgentThroughBySpeed` | 1 | defined in physics.lua, called by nothing |
| `PhysicsMoveAgent` | 1 | defined in physics.lua, called by nothing |
| `PropertyGetKeys` | 1 | developer tools (tools.lua, assets.lua) |
| `PropertyGetGlobals` | 2 | developer tools (tools.lua, assets.lua) |
| `RenderSetScreenSize` | 2 | start-up / platform setting, no effect in the port |
| `RenderSetCurQualityLevel` | 4 | start-up / platform setting, no effect in the port |
| `Revert` | 3 | developer tools (tools.lua, assets.lua) |
| `SceneCreate` | 1 | developer tools (tools.lua, assets.lua) |
| `SceneCaptureAgentInfo` | 3 | developer tools (tools.lua, assets.lua) |
| `SceneAddReference` | 1 | developer tools (tools.lua, assets.lua) |
| `SceneSetAgentStartQuaternion` | 1 | developer tools (tools.lua) |
| `SceneGetAgentNames` | 4 | developer tools (tools.lua, assets.lua) |
| `SQLSetProjectName` | 1 | start-up / platform setting, no effect in the port |
| `TextRenderEmptyChars` | 1 | developer tools (tools.lua, assets.lua) |
| `WalkBoxesGetClickPos` | 1 | only inside agent.lua's AgentPathToCursor, which nothing calls |

## Every function, by collection

✅ ported · ⬜ not ported. "Ch. 1" is how many times chapter 1's PC scripts name it (0: not used).

| Collection | Functions | Ported | Ch. 1 uses | Ch. 1 uses, ported |
|---|---:|---:|---:|---:|
| Misc | 104 | 34 | 36 | 25 |
| Agent | 83 | 44 | 40 | 35 |
| Dialog | 58 | 33 | 21 | 21 |
| Dlg | 51 | 0 | 0 | 0 |
| Xbox | 41 | 0 | 0 | 0 |
| Math | 40 | 2 | 12 | 1 |
| PlaybackController | 33 | 26 | 23 | 23 |
| Scene | 30 | 16 | 20 | 15 |
| PropertySet | 29 | 18 | 17 | 15 |
| Render | 29 | 8 | 10 | 8 |
| Text | 25 | 3 | 4 | 3 |
| Shader | 23 | 4 | 2 | 2 |
| Cursor | 22 | 8 | 7 | 7 |
| Mail | 22 | 0 | 0 | 0 |
| Platform | 22 | 1 | 0 | 0 |
| Input | 21 | 13 | 6 | 6 |
| Resource | 19 | 6 | 7 | 6 |
| File | 18 | 11 | 11 | 8 |
| Path | 17 | 11 | 9 | 9 |
| Chore | 16 | 4 | 3 | 3 |
| Language | 16 | 2 | 0 | 0 |
| Subtitle | 16 | 11 | 8 | 8 |
| SaveLoad | 15 | 3 | 3 | 3 |
| Camera | 14 | 7 | 5 | 5 |
| Thread | 13 | 8 | 5 | 5 |
| Texture | 12 | 0 | 0 | 0 |
| Physics | 9 | 0 | 6 | 0 |
| WalkBoxes | 8 | 5 | 5 | 4 |
| Animation | 7 | 1 | 1 | 1 |
| Container | 7 | 7 | 7 | 7 |
| Rollover | 7 | 1 | 1 | 1 |
| Rules | 7 | 0 | 0 | 0 |
| Install | 6 | 0 | 0 | 0 |
| Acting | 5 | 0 | 0 | 0 |
| Audio | 5 | 0 | 0 | 0 |
| Debug | 5 | 0 | 0 | 0 |
| GameLogic | 5 | 1 | 1 | 1 |
| Idle | 5 | 0 | 0 | 0 |
| Mesh | 5 | 1 | 1 | 1 |
| Localization | 4 | 1 | 1 | 1 |
| Sound | 4 | 3 | 3 | 3 |
| SQL | 4 | 0 | 1 | 0 |
| String | 4 | 0 | 0 | 0 |
| Dictionary | 3 | 0 | 0 | 0 |
| Engine | 3 | 2 | 0 | 0 |
| Http | 2 | 2 | 0 | 0 |
| SyncFs | 2 | 0 | 0 | 0 |

### Misc (34 of 104 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `ActivateSystemHUD` | 1 |
| ✅ | `AgentGetForwardAnimVelocity` | 1 |
| ⬜ | `AgentGetLookAtPosition` | 0 |
| ✅ | `AgentGetWalkAnimatorIdleController` | 0 |
| ⬜ | `AgentSetWalkAnimatorPrevPos` | 0 |
| ⬜ | `CanActivateSystemHUD` | 0 |
| ⬜ | `ConsoleSetVerbosity` | 0 |
| ⬜ | `CSISendTracking` | 0 |
| ⬜ | `DeveloperKeyPressed` | 1 |
| ⬜ | `DeviceToViewport` | 0 |
| ✅ | `DoString` | 7 |
| ⬜ | `EditorMode` | 0 |
| ✅ | `EngineQuit` | 2 |
| ⬜ | `Execute` | 0 |
| ⬜ | `FullScreen` | 0 |
| ⬜ | `GameGetFriendlyName` | 0 |
| ⬜ | `GameGetName` | 0 |
| ✅ | `GameMode` | 2 |
| ⬜ | `GameSetFriendlyName` | 1 |
| ⬜ | `GameSetName` | 1 |
| ⬜ | `GameSetPermitsManualSaves` | 0 |
| ⬜ | `GameSetSaveDataComment` | 0 |
| ✅ | `GameSetSaveDataGameName` | 1 |
| ✅ | `GarbageCollect` | 1 |
| ✅ | `GetAverageFrameTime` | 2 |
| ⬜ | `GetDateTimeWii` | 0 |
| ✅ | `GetDeviceDimensions` | 0 |
| ⬜ | `GetExecutable` | 0 |
| ✅ | `GetFrameNumber` | 0 |
| ✅ | `GetFrameTime` | 11 |
| ⬜ | `GetHeapSizeMB` | 0 |
| ⬜ | `GetInstallPath` | 0 |
| ✅ | `GetPreferences` | 20 |
| ⬜ | `GetProjectName` | 0 |
| ⬜ | `GetResetCode` | 0 |
| ⬜ | `GetResetUserBit` | 0 |
| ✅ | `GetTextFileContents` | 1 |
| ✅ | `GetTotalTime` | 2 |
| ⬜ | `GetUserSystemLanguage` | 0 |
| ✅ | `GetViewportDimensions` | 0 |
| ✅ | `IsEditorMode` | 1 |
| ⬜ | `IsEngineAndroid` | 0 |
| ✅ | `IsEngineIPhone` | 2 |
| ⬜ | `IsEngineMac` | 0 |
| ✅ | `IsEnginePC` | 3 |
| ✅ | `IsEnginePS3` | 1 |
| ✅ | `IsEngineWii` | 5 |
| ✅ | `IsEngineXbox360` | 1 |
| ⬜ | `IsFullScreen` | 0 |
| ✅ | `IsRegistered` | 8 |
| ✅ | `IsRunningFromCommandLine` | 0 |
| ✅ | `IsRunningFromMaya` | 3 |
| ✅ | `IsScriptObject` | 0 |
| ✅ | `IsToolBuild` | 25 |
| ✅ | `LoadScript` | 3 |
| ⬜ | `LuaNotTrace` | 0 |
| ⬜ | `LuaSetTrace` | 0 |
| ⬜ | `NetworkErrorOccurred` | 0 |
| ⬜ | `NetworkGetLastErrorText` | 0 |
| ⬜ | `NetworkResetErrorStatus` | 0 |
| ⬜ | `NoteAddCategory` | 0 |
| ⬜ | `OutlinerAddAgentScriptCommand` | 5 |
| ⬜ | `OutlinerAddSceneScriptCommand` | 6 |
| ⬜ | `PerfElapsed` | 0 |
| ⬜ | `PerfElapsedAndReset` | 0 |
| ⬜ | `PerfReset` | 0 |
| ⬜ | `PointerEnable` | 0 |
| ✅ | `Print` | 32 |
| ⬜ | `ProjectSetID` | 0 |
| ✅ | `RandomFloat` | 4 |
| ✅ | `RandomInt` | 2 |
| ⬜ | `RandomSeed` | 0 |
| ⬜ | `RegionGetGeo` | 0 |
| ⬜ | `RegionGetLocale` | 0 |
| ⬜ | `RegisterShutdownCallback` | 0 |
| ⬜ | `RegistryGetValue` | 9 |
| ⬜ | `RegistryKeyExists` | 1 |
| ⬜ | `RegistrySetValue` | 1 |
| ⬜ | `ResetSourceSafe` | 0 |
| ⬜ | `ResetSystemHardware` | 0 |
| ⬜ | `ScreenBurnInProtectionEnable` | 0 |
| ⬜ | `ScriptEnumSetValues` | 0 |
| ✅ | `ScriptManagerGetCurrentScriptName` | 0 |
| ✅ | `ScriptManagerSetCurrentScriptName` | 0 |
| ⬜ | `SendQueuedTaskNotifications` | 0 |
| ⬜ | `SetDoPostUpdateScriptCall` | 0 |
| ⬜ | `SetResetUserBit` | 0 |
| ⬜ | `SetSourceSafeNoToAll` | 0 |
| ⬜ | `SetSubProject` | 0 |
| ⬜ | `SetSystemInterruptionDelayTime` | 0 |
| ⬜ | `SetSystemInterruptionDelayTimeToDefault` | 0 |
| ⬜ | `SetTimeScale` | 0 |
| ⬜ | `SuspendSystemExits` | 3 |
| ✅ | `SymbolToString` | 7 |
| ⬜ | `SystemHUDSetBGTexture` | 0 |
| ⬜ | `SystemInterruptionEnable` | 0 |
| ⬜ | `ToolModeGet` | 0 |
| ⬜ | `ToolModeSet` | 0 |
| ✅ | `TypeName` | 0 |
| ⬜ | `UpdateUsagePrefs` | 0 |
| ⬜ | `ValidateT3Object` | 0 |
| ⬜ | `ViewportToDevice` | 0 |
| ⬜ | `WalkAnimatorUseCurrentPriorities` | 1 |
| ⬜ | `WalkAnimatorUsePrioritiesVer2` | 0 |

### Agent (44 of 83 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `AgentAddOnDestroyCallback` | 0 |
| ⬜ | `AgentAtCursorPos` | 0 |
| ✅ | `AgentAtScreenPos` | 0 |
| ✅ | `AgentAttach` | 17 |
| ✅ | `AgentAttachToNode` | 1 |
| ✅ | `AgentCollide` | 0 |
| ⬜ | `AgentContaining` | 0 |
| ✅ | `AgentCreate` | 24 |
| ⬜ | `AgentDestroy` | 1 |
| ✅ | `AgentDetach` | 2 |
| ⬜ | `AgentDistanceToAgent` | 0 |
| ⬜ | `AgentDuplicate` | 0 |
| ⬜ | `AgentEnableMover` | 0 |
| ✅ | `AgentExists` | 27 |
| ⬜ | `AgentFacePos` | 0 |
| ✅ | `AgentFind` | 111 |
| ✅ | `AgentGetAnglesTo` | 1 |
| ✅ | `AgentGetAttachments` | 0 |
| ✅ | `AgentGetCamera` | 4 |
| ⬜ | `AgentGetChild` | 0 |
| ⬜ | `AgentGetChildren` | 1 |
| ⬜ | `AgentGetClassProperties` | 4 |
| ⬜ | `AgentGetCorner` | 0 |
| ✅ | `AgentGetForwardVec` | 5 |
| ✅ | `AgentGetName` | 43 |
| ✅ | `AgentGetParent` | 9 |
| ✅ | `AgentGetParentNode` | 0 |
| ✅ | `AgentGetPixelScale` | 0 |
| ✅ | `AgentGetPos` | 19 |
| ✅ | `AgentGetProperties` | 23 |
| ✅ | `AgentGetProperty` | 18 |
| ⬜ | `AgentGetQuat` | 0 |
| ✅ | `AgentGetRightVec` | 2 |
| ✅ | `AgentGetRot` | 2 |
| ✅ | `AgentGetScene` | 37 |
| ✅ | `AgentGetSceneProperties` | 5 |
| ✅ | `AgentGetScreenPos` | 1 |
| ✅ | `AgentGetSelectionCenter` | 2 |
| ✅ | `AgentGetSelectionScreenPos` | 0 |
| ✅ | `AgentGetWorldPos` | 14 |
| ⬜ | `AgentGetWorldPosFromCursorPos` | 0 |
| ⬜ | `AgentGetWorldPosFromScreenPos` | 0 |
| ✅ | `AgentGetWorldRot` | 2 |
| ⬜ | `AgentGetWorldRotQuat` | 0 |
| ⬜ | `AgentHasAlphaBlendedTexture` | 0 |
| ⬜ | `AgentHasChild` | 0 |
| ⬜ | `AgentHasNode` | 0 |
| ✅ | `AgentHasProperty` | 0 |
| ✅ | `AgentHide` | 139 |
| ⬜ | `AgentImportAgentPropertyKeyValues` | 0 |
| ⬜ | `AgentImportPropertyKeyValues` | 0 |
| ⬜ | `AgentIncRot` | 0 |
| ⬜ | `AgentIncYRot` | 0 |
| ⬜ | `AgentInsert` | 0 |
| ⬜ | `AgentIsAncestor` | 0 |
| ✅ | `AgentIsHidden` | 11 |
| ✅ | `AgentIsOnScreen` | 0 |
| ⬜ | `AgentIsParentProperty` | 0 |
| ⬜ | `AgentIsReferenced` | 1 |
| ✅ | `AgentIsUnderCursor` | 4 |
| ⬜ | `AgentIsValid` | 0 |
| ✅ | `AgentLocalToWorld` | 0 |
| ⬜ | `AgentPreLoad` | 0 |
| ⬜ | `AgentRemovePropertyKeyValues` | 0 |
| ⬜ | `AgentResetSkeletonHomogenousInfo` | 0 |
| ✅ | `AgentRestore` | 6 |
| ✅ | `AgentRotateToLocal` | 3 |
| ✅ | `AgentRotateToWorld` | 1 |
| ⬜ | `AgentSetLightingForAllTextures` | 0 |
| ⬜ | `AgentSetName` | 0 |
| ✅ | `AgentSetPos` | 17 |
| ✅ | `AgentSetProperty` | 43 |
| ✅ | `AgentSetRot` | 5 |
| ⬜ | `AgentSetRotFromQuat` | 0 |
| ⬜ | `AgentSetSceneProperty` | 1 |
| ✅ | `AgentSetSelectable` | 49 |
| ✅ | `AgentSetWorldPos` | 1 |
| ⬜ | `AgentSetWorldPosFromCursorPos` | 0 |
| ✅ | `AgentSetWorldPosFromScreenPos` | 3 |
| ✅ | `AgentSetWorldRot` | 4 |
| ⬜ | `AgentSetWorldRotFromQuat` | 0 |
| ⬜ | `AgentTurnTowards` | 0 |
| ⬜ | `AgentWorldToLocal` | 0 |

### Dialog (33 of 58 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `DialogAdvanceCurrentLine` | 0 |
| ✅ | `DialogClearRuntimeState` | 1 |
| ⬜ | `DialogContinue` | 0 |
| ⬜ | `DialogContinueAndWait` | 0 |
| ⬜ | `DialogExchangeExitsDialog` | 0 |
| ⬜ | `DialogExchangeGetChore` | 0 |
| ⬜ | `DialogExchangeGetNumLines` | 0 |
| ✅ | `DialogExists` | 20 |
| ⬜ | `DialogGetAllNames` | 0 |
| ✅ | `DialogGetChoiceDispText` | 1 |
| ✅ | `DialogGetChoiceFirstLine` | 1 |
| ✅ | `DialogGetChoiceName` | 0 |
| ⬜ | `DialogGetChoiceTexture` | 0 |
| ⬜ | `DialogGetChoiceUserdata` | 0 |
| ✅ | `DialogGetCurPlaybackController` | 1 |
| ✅ | `DialogGetCurrentID` | 0 |
| ⬜ | `DialogGetInstanceActiveDlgName` | 0 |
| ⬜ | `DialogGetMissingChores` | 0 |
| ✅ | `DialogGetNumChoices` | 1 |
| ⬜ | `DialogGetPlaybackController` | 0 |
| ⬜ | `DialogGetSoloItemChore` | 0 |
| ⬜ | `DialogGetSoloItemNotes` | 0 |
| ⬜ | `DialogGetSoloItemNumExchanges` | 0 |
| ✅ | `DialogGetSoloItemUserdata` | 2 |
| ✅ | `DialogGetText` | 12 |
| ✅ | `DialogIsRunning` | 3 |
| ⬜ | `DialogIsSoloItemCutscene` | 0 |
| ✅ | `DialogIsSoloItemRunning` | 1 |
| ⬜ | `DialogItemExitsDialog` | 0 |
| ✅ | `DialogJumpToBranch` | 0 |
| ⬜ | `DialogLineIsRunning` | 0 |
| ✅ | `DialogRun` | 2 |
| ⬜ | `DialogRunAndWait` | 0 |
| ⬜ | `DialogSanityCheck` | 0 |
| ✅ | `DialogSelectChoice` | 1 |
| ✅ | `DialogSetAllowDispTextForEmptyExchangesBehavior` | 1 |
| ✅ | `DialogSetBCEnterItemBehavior` | 0 |
| ✅ | `DialogSetBCItemExecuteBehavior` | 0 |
| ✅ | `DialogSetBGChoreBehaviorVersion2` | 1 |
| ✅ | `DialogSetBranch` | 0 |
| ⬜ | `DialogSetBranchBackgroundChore` | 0 |
| ⬜ | `DialogSetChoreAgentRemap` | 0 |
| ⬜ | `DialogSetDialogBackgroundChore` | 0 |
| ✅ | `DialogSetExchangeRepeatedCallback` | 2 |
| ✅ | `DialogStop` | 1 |
| ✅ | `DialogStopAll` | 1 |
| ✅ | `DialogUISetBranchBeginCallback` | 0 |
| ✅ | `DialogUISetBranchEndCallback` | 0 |
| ✅ | `DialogUISetDlgBeginCallback` | 1 |
| ✅ | `DialogUISetDlgEndCallback` | 1 |
| ⬜ | `DialogUISetDlgTestCallback` | 0 |
| ✅ | `DialogUISetExchangeBeginCallback` | 0 |
| ✅ | `DialogUISetExchangeEndCallback` | 0 |
| ✅ | `DialogUISetItemBeginCallback` | 0 |
| ✅ | `DialogUISetItemEndCallback` | 0 |
| ✅ | `DialogUISetNewChoiceCallback` | 1 |
| ✅ | `DialogWait` | 3 |
| ⬜ | `TimedTextUseCreateChores` | 0 |

### Dlg (0 of 51 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `DlgAddCallbackChoicesAvailable` | 0 |
| ⬜ | `DlgAddCallbackChoicesChanged` | 0 |
| ⬜ | `DlgAddCallbackDialogBegin` | 0 |
| ⬜ | `DlgAddCallbackDialogEnd` | 0 |
| ⬜ | `DlgAddExchangeText` | 0 |
| ⬜ | `DlgAddNode` | 0 |
| ⬜ | `DlgChoiceLeadsToUnplayedNode` | 0 |
| ⬜ | `DlgClearExchangeChoreAgentRemap` | 0 |
| ⬜ | `DlgClearRuntimeState` | 0 |
| ⬜ | `DlgCollectNodesOfType` | 0 |
| ⬜ | `DlgEnable20System` | 0 |
| ⬜ | `DlgEvaluateToNode` | 0 |
| ⬜ | `DlgGetChainHeadNodes` | 0 |
| ⬜ | `DlgGetChoices` | 0 |
| ⬜ | `DlgGetCurPlaybackController` | 0 |
| ⬜ | `DlgGetExchangeNodeSpeakerNames` | 0 |
| ⬜ | `DlgGetExchangeNodeSpeakers` | 0 |
| ⬜ | `DlgGetNodeName` | 0 |
| ⬜ | `DlgGetObjUserPropsValue` | 0 |
| ⬜ | `DlgGetTextNodeText` | 0 |
| ⬜ | `DlgInsertNode` | 0 |
| ⬜ | `DlgIs20SystemEnabled` | 0 |
| ⬜ | `DlgIsObjVisible` | 0 |
| ⬜ | `DlgIsRunning` | 0 |
| ⬜ | `DlgNodeGetNextNode` | 0 |
| ⬜ | `DlgNodeSetBoolRuleVisibility` | 0 |
| ⬜ | `DlgNodeSetFloatRuleVisibility` | 0 |
| ⬜ | `DlgNodeSetIntRuleVisibility` | 0 |
| ⬜ | `DlgObjectLeadsToUnplayedNode` | 0 |
| ⬜ | `DlgPause` | 0 |
| ⬜ | `DlgResume` | 0 |
| ⬜ | `DlgRun` | 0 |
| ⬜ | `DlgRunAndWait` | 0 |
| ⬜ | `DlgSelectChoice` | 0 |
| ⬜ | `DlgSetBehaviorAllowEndlessLangAliasChain` | 0 |
| ⬜ | `DlgSetCallbackNodeBegin` | 0 |
| ⬜ | `DlgSetCallbackNodeEnd` | 0 |
| ⬜ | `DlgSetChore` | 0 |
| ⬜ | `DlgSetExchangeChoreAgentRemap` | 0 |
| ⬜ | `DlgSetJumpData` | 0 |
| ⬜ | `DlgSetNodeName` | 0 |
| ⬜ | `DlgSetObjUserPropsValue` | 0 |
| ⬜ | `DlgSetScriptNodeBlockingDefault` | 0 |
| ⬜ | `DlgSetScriptText` | 0 |
| ⬜ | `DlgSetSequenceNodeData` | 0 |
| ⬜ | `DlgSetTimeCondition` | 0 |
| ⬜ | `DlgSetTrace` | 0 |
| ⬜ | `DlgStop` | 0 |
| ⬜ | `DlgStopAfterNodeCompletes` | 0 |
| ⬜ | `DlgTextNodeSetText` | 0 |
| ⬜ | `DlgWait` | 0 |

### Xbox (0 of 41 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `GameRelaunched` | 0 |
| ⬜ | `GetAchievements` | 0 |
| ⬜ | `GetConnectionStatus` | 0 |
| ⬜ | `GetCurrentUserXUID` | 0 |
| ⬜ | `GetDemoMode` | 0 |
| ⬜ | `GetDemoTimeout` | 0 |
| ⬜ | `GetFriends` | 0 |
| ⬜ | `GetPrefsLoaded` | 0 |
| ⬜ | `GetProfile` | 0 |
| ⬜ | `GetStats` | 0 |
| ⬜ | `GetStatsMeta` | 0 |
| ⬜ | `InputEnableJoystick` | 0 |
| ⬜ | `InputIsJoystickEnabled` | 0 |
| ⬜ | `InputSetCursorLimits` | 0 |
| ⬜ | `InputSetJoystickDeadzone` | 0 |
| ⬜ | `IsSaveGameCorrupt` | 0 |
| ⬜ | `IsStorageSelected` | 0 |
| ⬜ | `IsSystemUIShowing` | 0 |
| ⬜ | `IsUserOnline` | 0 |
| ⬜ | `IsUserSignedIn` | 0 |
| ⬜ | `SetContentName` | 0 |
| ⬜ | `SetContentSize` | 0 |
| ⬜ | `SetMessagesWhileLoading` | 0 |
| ⬜ | `SetNotifyPositionUI` | 0 |
| ⬜ | `SetRichPresenceGameState` | 0 |
| ⬜ | `ShowAchievementsUI` | 0 |
| ⬜ | `ShowGamerCardUI` | 0 |
| ⬜ | `ShowMarketplaceUI` | 0 |
| ⬜ | `ShowSignInUI` | 0 |
| ⬜ | `ShowStorageDeviceSelectionUI` | 0 |
| ⬜ | `ShowSystemMessageUI` | 0 |
| ⬜ | `StartPlayingGame` | 0 |
| ⬜ | `StopPlayingGame` | 0 |
| ⬜ | `StorageDeviceErrorOnRemoval` | 0 |
| ⬜ | `UpdateAchievementsAndWait` | 0 |
| ⬜ | `UpdateFriendsAndWait` | 0 |
| ⬜ | `UpdateProfileAndWait` | 0 |
| ⬜ | `UpdateStatInt64` | 0 |
| ⬜ | `UpdateStatsAndWait` | 0 |
| ⬜ | `WriteAchievement` | 0 |
| ⬜ | `WriteGamerPicture` | 0 |

### Math (2 of 40 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `MathDoRayAndPlaneIntersect` | 0 |
| ⬜ | `MathGetEulars` | 0 |
| ⬜ | `MathPointLineDistance` | 0 |
| ⬜ | `MathRayAgentIntersect` | 0 |
| ⬜ | `MathRayPlaneIntersect` | 0 |
| ✅ | `MathRotateAroundAxis` | 1 |
| ⬜ | `Quaternion` | 0 |
| ⬜ | `QuaternionComposite` | 0 |
| ⬜ | `QuaternionGetEuler` | 0 |
| ⬜ | `QuaternionGetForward` | 0 |
| ⬜ | `QuaternionSlerp` | 0 |
| ⬜ | `Vector` | 66 |
| ⬜ | `VectorAdd` | 16 |
| ⬜ | `VectorAddInPlace` | 0 |
| ⬜ | `VectorClamp` | 0 |
| ⬜ | `VectorClampInPlace` | 0 |
| ⬜ | `VectorCompare` | 0 |
| ⬜ | `VectorCross` | 1 |
| ⬜ | `VectorCrossInPlace` | 0 |
| ⬜ | `VectorDistance` | 19 |
| ⬜ | `VectorDistanceSq` | 0 |
| ⬜ | `VectorDot` | 6 |
| ⬜ | `VectorGetPitchDelta` | 0 |
| ⬜ | `VectorGetRollDelta` | 0 |
| ⬜ | `VectorGetYawDelta` | 0 |
| ⬜ | `VectorIsFinite` | 0 |
| ⬜ | `VectorLength` | 3 |
| ⬜ | `VectorLengthSq` | 0 |
| ⬜ | `VectorNegate` | 0 |
| ⬜ | `VectorNegateInPlace` | 0 |
| ⬜ | `VectorNormalize` | 7 |
| ⬜ | `VectorNormalizeInPlace` | 4 |
| ✅ | `VectorProject` | 0 |
| ⬜ | `VectorScale` | 10 |
| ⬜ | `VectorScaleInPlace` | 4 |
| ⬜ | `VectorSet` | 0 |
| ⬜ | `VectorSetLength` | 0 |
| ⬜ | `VectorSetLengthInPlace` | 0 |
| ⬜ | `VectorSubtract` | 9 |
| ⬜ | `VectorSubtractInPlace` | 0 |

### PlaybackController (26 of 33 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `ControllerDisableTimeSync` | 2 |
| ✅ | `ControllerDrift` | 2 |
| ✅ | `ControllerFadeIn` | 1 |
| ✅ | `ControllerFadeOut` | 3 |
| ✅ | `ControllerFadeTo` | 5 |
| ✅ | `ControllerFind` | 2 |
| ⬜ | `ControllerGetChore` | 0 |
| ✅ | `ControllerGetContribution` | 1 |
| ✅ | `ControllerGetLength` | 9 |
| ⬜ | `ControllerGetParent` | 0 |
| ✅ | `ControllerGetTime` | 4 |
| ⬜ | `ControllerIsPaused` | 0 |
| ✅ | `ControllerIsPlaying` | 6 |
| ✅ | `ControllerKill` | 10 |
| ✅ | `ControllerPause` | 3 |
| ✅ | `ControllerPlay` | 3 |
| ✅ | `ControllerSetAmbient` | 1 |
| ✅ | `ControllerSetContribution` | 1 |
| ⬜ | `ControllerSetEndPause` | 0 |
| ⬜ | `ControllerSetLanguage` | 0 |
| ✅ | `ControllerSetLength` | 0 |
| ✅ | `ControllerSetLooping` | 9 |
| ✅ | `ControllerSetMusic` | 1 |
| ✅ | `ControllerSetName` | 2 |
| ⬜ | `ControllerSetPriority` | 0 |
| ✅ | `ControllerSetScene` | 1 |
| ✅ | `ControllerSetTime` | 15 |
| ✅ | `ControllerSetTimePercent` | 0 |
| ⬜ | `ControllerSetTimeScale` | 0 |
| ✅ | `ControllerSetVoice` | 1 |
| ✅ | `ControllerSetVolume` | 0 |
| ✅ | `ControllerStop` | 7 |
| ✅ | `ControllerWait` | 5 |

### Scene (16 of 30 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `SceneAdd` | 20 |
| ⬜ | `SceneAddAgent` | 0 |
| ✅ | `SceneAddOnCameraChangeCallback` | 3 |
| ⬜ | `SceneAddReference` | 1 |
| ⬜ | `SceneCaptureAgentInfo` | 3 |
| ⬜ | `SceneCreate` | 1 |
| ✅ | `SceneFind` | 29 |
| ✅ | `SceneGetActiveSceneNames` | 2 |
| ⬜ | `SceneGetAgentNames` | 4 |
| ✅ | `SceneGetAgents` | 9 |
| ⬜ | `SceneGetAgentScenePropNames` | 0 |
| ✅ | `SceneGetAgentSceneProps` | 8 |
| ✅ | `SceneGetBottomScene` | 7 |
| ✅ | `SceneGetCamera` | 6 |
| ⬜ | `SceneGetReferencedScene` | 0 |
| ✅ | `SceneGetSceneAgent` | 23 |
| ⬜ | `SceneGetSelectableAgents` | 0 |
| ✅ | `SceneGetSelectableAgentsInCamera` | 0 |
| ✅ | `SceneHide` | 31 |
| ✅ | `SceneIsActive` | 4 |
| ✅ | `SceneIsHidden` | 1 |
| ✅ | `SceneOpen` | 20 |
| ⬜ | `ScenePrepareToRender` | 0 |
| ✅ | `SceneRemove` | 9 |
| ⬜ | `SceneRemoveAll` | 0 |
| ⬜ | `SceneRestoreAllAgents` | 0 |
| ⬜ | `SceneSetAgentStartPosition` | 0 |
| ⬜ | `SceneSetAgentStartQuaternion` | 1 |
| ⬜ | `SceneSetRenderPriority` | 0 |
| ✅ | `SceneSetWalkBoxes` | 8 |

### PropertySet (18 of 29 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `PropertyAddGlobal` | 53 |
| ✅ | `PropertyAddKeyCallback` | 11 |
| ✅ | `PropertyAddMultiKeyCallback` | 1 |
| ⬜ | `PropertyClearGlobals` | 0 |
| ⬜ | `PropertyClearKeyCallbacks` | 0 |
| ✅ | `PropertyClearKeys` | 0 |
| ✅ | `PropertyCreate` | 114 |
| ✅ | `PropertyDontSaveInSaveGames` | 1 |
| ✅ | `PropertyExists` | 10 |
| ✅ | `PropertyGet` | 10 |
| ⬜ | `PropertyGetGlobals` | 2 |
| ⬜ | `PropertyGetKeyPropertySet` | 0 |
| ⬜ | `PropertyGetKeys` | 1 |
| ⬜ | `PropertyGetKeyType` | 0 |
| ✅ | `PropertyGetValuePropertySet` | 1 |
| ✅ | `PropertyHasGlobal` | 32 |
| ⬜ | `PropertyHasKeyCallback` | 0 |
| ✅ | `PropertyImportKeyValues` | 0 |
| ⬜ | `PropertyImportLocalKeyValues` | 0 |
| ✅ | `PropertyIsLocal` | 2 |
| ⬜ | `PropertyKeys` | 0 |
| ✅ | `PropertyMakeLocal` | 12 |
| ⬜ | `PropertyNumKeys` | 0 |
| ✅ | `PropertyRemove` | 36 |
| ✅ | `PropertyRemoveGlobal` | 5 |
| ✅ | `PropertyRemoveKeyCallback` | 0 |
| ✅ | `PropertyRemoveMultiKeyCallback` | 1 |
| ✅ | `PropertySet` | 97 |
| ⬜ | `PropertySetModified` | 0 |

### Render (8 of 29 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `Render` | 0 |
| ⬜ | `RenderAfterEffectsOnOff` | 0 |
| ✅ | `RenderDelay` | 9 |
| ⬜ | `RenderEnable` | 0 |
| ✅ | `RenderForce_16_by_9_AspectRatio` | 1 |
| ✅ | `RenderFullscreenTexture` | 1 |
| ⬜ | `RenderGetAspectRatio` | 0 |
| ⬜ | `RenderGetCurQualityLevel` | 0 |
| ✅ | `RenderGetDisplayResolutions` | 1 |
| ⬜ | `RenderGetQualityLevel` | 0 |
| ✅ | `RenderGetQualityLevels` | 3 |
| ⬜ | `RenderGetScreenResolution` | 0 |
| ⬜ | `RenderIsRendering` | 0 |
| ⬜ | `RenderLightmaps` | 0 |
| ⬜ | `RenderReset` | 0 |
| ✅ | `RenderSetAgentSelectableAE` | 2 |
| ⬜ | `RenderSetAspectRatio` | 0 |
| ⬜ | `RenderSetCurQualityLevel` | 4 |
| ⬜ | `RenderSetFXShadowsRenderingQuality` | 0 |
| ⬜ | `RenderSetFXToonRenderingQuality` | 0 |
| ⬜ | `RenderSetIphoneEmulation` | 0 |
| ⬜ | `RenderSetQualityLevel` | 0 |
| ⬜ | `RenderSetRebootTexture` | 0 |
| ⬜ | `RenderSetScreenSize` | 2 |
| ✅ | `RenderSetSelectDimAmountAE` | 3 |
| ✅ | `RenderUseLightsRadiusForDistances` | 1 |
| ⬜ | `ResetShaderEmulation` | 0 |
| ⬜ | `ScreenShot` | 0 |
| ⬜ | `TestResolution` | 0 |

### Text (3 of 25 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `TextAdvancePage` | 1 |
| ⬜ | `TextCreatePlaybackController` | 0 |
| ⬜ | `TextEnableBackground` | 0 |
| ⬜ | `TextGet` | 0 |
| ⬜ | `TextGetBackgroundColor` | 0 |
| ⬜ | `TextGetCurPage` | 0 |
| ⬜ | `TextGetHeight` | 0 |
| ✅ | `TextGetLineHeight` | 1 |
| ⬜ | `TextGetLines` | 0 |
| ⬜ | `TextGetMinWidth` | 0 |
| ✅ | `TextGetNumLines` | 2 |
| ⬜ | `TextGetNumPages` | 0 |
| ⬜ | `TextGetWidth` | 0 |
| ⬜ | `TextRefreshRenderedText` | 0 |
| ⬜ | `TextRenderEmptyChars` | 1 |
| ⬜ | `TextSet` | 0 |
| ⬜ | `TextSetBackgroundColor` | 0 |
| ⬜ | `TextSetColor` | 0 |
| ⬜ | `TextSetCurPage` | 0 |
| ⬜ | `TextSetFont` | 0 |
| ⬜ | `TextSetKerning` | 0 |
| ⬜ | `TextSetMinWidth` | 0 |
| ⬜ | `TextSetPlaybackController` | 0 |
| ⬜ | `TextSetScale` | 0 |
| ⬜ | `TextSetWidth` | 0 |

### Shader (4 of 23 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `LightAddGroup` | 0 |
| ⬜ | `LightRemoveGroup` | 0 |
| ⬜ | `ShaderAdjustAlphaBuffer` | 0 |
| ⬜ | `ShaderGetAverageAlphaBuffer` | 0 |
| ✅ | `ShaderHideTexture` | 0 |
| ✅ | `ShaderOverrideAllTextures` | 0 |
| ⬜ | `ShaderOverrideAllToonOutlineColors` | 0 |
| ⬜ | `ShaderOverrideLightMapTexture` | 0 |
| ⬜ | `ShaderOverrideLightMapTextures` | 0 |
| ⬜ | `ShaderOverrideLightMapTexturesInScene` | 0 |
| ✅ | `ShaderOverrideTexture` | 13 |
| ⬜ | `ShaderRestoreAllTexturesFromTable` | 0 |
| ⬜ | `ShaderRestoreAllToonOutlineColorsFromTable` | 0 |
| ⬜ | `ShaderSetAlphaBuffer` | 0 |
| ✅ | `ShaderSetLightGroup` | 2 |
| ⬜ | `ShaderSetMoveU` | 0 |
| ⬜ | `ShaderSetMoveV` | 0 |
| ⬜ | `ShaderSetRenderScale` | 0 |
| ⬜ | `ShaderSetRotate` | 0 |
| ⬜ | `ShaderSetScaleU` | 0 |
| ⬜ | `ShaderSetScaleV` | 0 |
| ⬜ | `ShaderSetToonOutlineColor` | 0 |
| ⬜ | `ShaderSwapTexture` | 0 |

### Cursor (8 of 22 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `CursorConfine` | 0 |
| ⬜ | `CursorEnable` | 0 |
| ⬜ | `CursorEnableMultiple` | 0 |
| ⬜ | `CursorGet3DDirection` | 0 |
| ⬜ | `CursorGet3DOrigin` | 0 |
| ✅ | `CursorGetAgent` | 2 |
| ⬜ | `CursorGetDevicePos` | 0 |
| ⬜ | `CursorGetPointOnAgent` | 0 |
| ✅ | `CursorGetPos` | 11 |
| ⬜ | `CursorGetTexture` | 0 |
| ✅ | `CursorHidden` | 8 |
| ✅ | `CursorHide` | 34 |
| ✅ | `CursorIsEnabled` | 0 |
| ⬜ | `CursorReset` | 0 |
| ✅ | `CursorSet` | 4 |
| ✅ | `CursorSetAtScreenCenter` | 1 |
| ⬜ | `CursorSetColor` | 0 |
| ⬜ | `CursorSetOffset` | 0 |
| ✅ | `CursorSetPos` | 2 |
| ⬜ | `CursorSetSize` | 0 |
| ⬜ | `CursorSetTexture` | 0 |
| ⬜ | `ScreenPosToWorldDir` | 0 |

### Mail (0 of 22 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `MailAddEmailFileAttachment` | 0 |
| ⬜ | `MailAddEmailRecipient` | 0 |
| ⬜ | `MailBeginSession` | 0 |
| ⬜ | `MailCanBeSent` | 0 |
| ⬜ | `MailCheckMailboxEmail` | 0 |
| ⬜ | `MailCreateEmail` | 0 |
| ⬜ | `MailDeleteMailboxEmail` | 0 |
| ⬜ | `MailEndSession` | 0 |
| ⬜ | `MailGetAllContactIDs` | 0 |
| ⬜ | `MailGetContactAddressType` | 0 |
| ⬜ | `MailGetContactName` | 0 |
| ⬜ | `MailGetContactProps` | 0 |
| ⬜ | `MailGetMailboxEmailIDs` | 0 |
| ⬜ | `MailGetMailboxEmailNumAttachments` | 0 |
| ⬜ | `MailGetMailboxEmailSubject` | 0 |
| ⬜ | `MailGetMailboxEmailText` | 0 |
| ⬜ | `MailGetNumMailboxEmails` | 0 |
| ⬜ | `MailInit` | 0 |
| ⬜ | `MailSaveMailboxEmailAttachmentAs` | 0 |
| ⬜ | `MailSendAllEmails` | 0 |
| ⬜ | `MailSetEmailSubject` | 0 |
| ⬜ | `MailSetEmailText` | 0 |

### Platform (1 of 22 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `IsRunningFromPack` | 0 |
| ⬜ | `PlatformCanOpenURL` | 0 |
| ⬜ | `PlatformGetAchievements` | 0 |
| ✅ | `PlatformGetLaunchURL` | 0 |
| ⬜ | `PlatformGetTrialTimeout` | 0 |
| ⬜ | `PlatformGlobalData_Get` | 0 |
| ⬜ | `PlatformGlobalData_Set` | 0 |
| ⬜ | `PlatformIsUserSpaceAvailable` | 0 |
| ⬜ | `PlatformOpenAchievementUI` | 0 |
| ⬜ | `PlatformOpenAchivementUI` | 0 |
| ⬜ | `PlatformOpenStore` | 0 |
| ⬜ | `PlatformOpenURL` | 0 |
| ⬜ | `PlatformRatingEventNotify` | 0 |
| ⬜ | `PlatformRatingSetParameters` | 0 |
| ⬜ | `PlatformRatingSetStrings` | 0 |
| ⬜ | `PlatformRequestSignIn` | 0 |
| ⬜ | `PlatformResetStatsAndAchievements` | 0 |
| ⬜ | `PlatformSetStat` | 0 |
| ⬜ | `PlatformSetUserContext` | 0 |
| ⬜ | `PlatformUnlockAchievement` | 0 |
| ⬜ | `PlatformUpdateNotification` | 0 |
| ⬜ | `StartExternalPlatforms` | 0 |

### Input (13 of 21 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `InputEnableNunchuk` | 0 |
| ⬜ | `InputGetInputCodeName` | 0 |
| ✅ | `InputMapperActivate` | 17 |
| ✅ | `InputMapperAddEvent` | 104 |
| ✅ | `InputMapperAddHandler` | 0 |
| ✅ | `InputMapperClear` | 0 |
| ✅ | `InputMapperDeactivate` | 14 |
| ✅ | `InputMapperDeactivateAll` | 0 |
| ✅ | `InputMapperDeleteEvent` | 0 |
| ✅ | `InputMapperGetActiveMapperNames` | 0 |
| ✅ | `InputMapperIsActive` | 1 |
| ✅ | `InputMapperQueueEvent` | 0 |
| ✅ | `InputMapperRemoveHandler` | 0 |
| ⬜ | `InputMapperSetCallback` | 0 |
| ⬜ | `InputMapperSetControllerOverride` | 0 |
| ⬜ | `InputMapperSetEvent` | 0 |
| ⬜ | `InputMapperSetInput` | 0 |
| ✅ | `InputPCIsVKeyPressed` | 2 |
| ✅ | `InputPCMouseButtonsAreSwapped` | 2 |
| ⬜ | `InputSetVibration` | 0 |
| ⬜ | `IsJoystickXbox` | 0 |

### Resource (6 of 19 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `Create` | 4 |
| ✅ | `Load` | 34 |
| ✅ | `PreLoad` | 1 |
| ⬜ | `ResourceDelete` | 0 |
| ⬜ | `ResourceExists` | 0 |
| ⬜ | `ResourceGetLoadingCall` | 0 |
| ✅ | `ResourceGetName` | 5 |
| ⬜ | `ResourceLoadManifest` | 0 |
| ⬜ | `ResourcePurge` | 0 |
| ⬜ | `ResourcePurgeToCeiling` | 0 |
| ⬜ | `ResourcePurgeUnreferencedObjects` | 0 |
| ⬜ | `ResourceSaveManifest` | 0 |
| ✅ | `ResourceSetLoadingCall` | 2 |
| ⬜ | `ResourceSetNonPurgable` | 0 |
| ⬜ | `Revert` | 3 |
| ✅ | `Save` | 61 |
| ⬜ | `SavePrefs` | 0 |
| ⬜ | `Unload` | 0 |
| ⬜ | `UnloadAll` | 0 |

### File (11 of 18 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `FileClearLastErrorCorruptSaveFile` | 0 |
| ⬜ | `FileCompleteName` | 3 |
| ⬜ | `FileCopy` | 1 |
| ✅ | `FileDelete` | 2 |
| ✅ | `FileExists` | 10 |
| ✅ | `FileFindFirst` | 3 |
| ✅ | `FileFindNext` | 3 |
| ✅ | `FileGetFileName` | 0 |
| ✅ | `FileGetHomeDirectory` | 7 |
| ⬜ | `FileGetProjectDirectory` | 1 |
| ✅ | `FileGetUserDirectory` | 1 |
| ⬜ | `FileGetWorkingDirectory` | 0 |
| ⬜ | `FileIsLastErrorCorruptSaveFile` | 0 |
| ✅ | `FileMakeReadOnly` | 0 |
| ✅ | `FileMakeWriteable` | 0 |
| ⬜ | `FileSetCWD` | 0 |
| ✅ | `FileSetExtention` | 5 |
| ✅ | `FileStripExtention` | 3 |

### Path (11 of 17 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `PathAgentDoesPathReachDestination` | 0 |
| ✅ | `PathAgentFaceAgent` | 0 |
| ⬜ | `PathAgentFaceCamera` | 0 |
| ✅ | `PathAgentFacePos` | 3 |
| ✅ | `PathAgentGetPathDistanceRemaining` | 0 |
| ✅ | `PathAgentGetSpeedScale` | 1 |
| ✅ | `PathAgentGetUsePosition` | 1 |
| ✅ | `PathAgentGetWalkBoxes` | 5 |
| ⬜ | `PathAgentIsBlocked` | 0 |
| ✅ | `PathAgentIsPathing` | 6 |
| ⬜ | `PathAgentMatchAgent` | 0 |
| ⬜ | `PathAgentSetMaxPathLength` | 0 |
| ✅ | `PathAgentSetSpeedScale` | 2 |
| ✅ | `PathAgentStop` | 2 |
| ✅ | `PathAgentTo` | 3 |
| ✅ | `PathAgentToAndWait` | 3 |
| ⬜ | `PathAgentWait` | 0 |

### Chore (4 of 16 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `ChoreAgentEnableRandomSFX` | 0 |
| ⬜ | `ChoreForceLookAtConstraint` | 0 |
| ✅ | `ChoreGetAgents` | 1 |
| ✅ | `ChoreGetLength` | 0 |
| ✅ | `ChorePlay` | 26 |
| ✅ | `ChorePlayAndWait` | 33 |
| ⬜ | `ChoreRemoveAgent` | 0 |
| ⬜ | `ChoreResourceRemoveAnimatedValue` | 0 |
| ⬜ | `ChoreSetAgentRemap` | 0 |
| ⬜ | `ChoreSetAttachmentAgent` | 0 |
| ⬜ | `ChoreSetAttachmentLeaveAttached` | 0 |
| ⬜ | `ChoreSetAttachmentPosition` | 0 |
| ⬜ | `ChoreSetAttachmentPreserveWorldPos` | 0 |
| ⬜ | `ChoreSetAttachmentQuaternion` | 0 |
| ⬜ | `ChoreSetAttachmentRotation` | 0 |
| ⬜ | `ChoreSetLength` | 0 |

### Language (2 of 16 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `LangAdvanceCurrentLine` | 0 |
| ⬜ | `LangGetCurLanguage` | 0 |
| ⬜ | `LangSetCurLanguage` | 0 |
| ⬜ | `LanguageCreateDatabase` | 0 |
| ⬜ | `LanguageDatabaseAdd` | 0 |
| ✅ | `LanguageGetCurLanguage` | 0 |
| ⬜ | `LanguageGetDatabase` | 0 |
| ⬜ | `LanguageGetIDFromFile` | 0 |
| ⬜ | `LanguageGetPrefixFromFile` | 0 |
| ⬜ | `LanguageGetRecordLipSyncIgnoreText` | 0 |
| ⬜ | `LanguageGetResource` | 0 |
| ⬜ | `LanguageGetTextFromFile` | 0 |
| ⬜ | `LanguageGetTextFromID` | 0 |
| ⬜ | `LanguageSetAnimationFile` | 0 |
| ✅ | `LanguageSetDatabase` | 0 |
| ⬜ | `PhonemeTableAddAnimation` | 0 |

### Subtitle (11 of 16 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `AdvanceActiveSubtitles` | 0 |
| ⬜ | `SubtitleAdvanceToEnd` | 0 |
| ✅ | `SubtitleBindDisplayAgent` | 1 |
| ✅ | `SubtitleGetAgentName` | 1 |
| ⬜ | `SubtitleGetContribution` | 0 |
| ✅ | `SubtitleGetController` | 0 |
| ✅ | `SubtitleGetDlgInstanceID` | 0 |
| ⬜ | `SubtitleGetLength` | 0 |
| ✅ | `SubtitleGetPrefix` | 0 |
| ✅ | `SubtitleGetText` | 1 |
| ⬜ | `SubtitleGetTextComments` | 0 |
| ✅ | `SubtitleSetBeginSequenceCallback` | 1 |
| ✅ | `SubtitleSetCreateCallback` | 1 |
| ✅ | `SubtitleSetDestroyCallback` | 1 |
| ✅ | `SubtitleSetEndSequenceCallback` | 1 |
| ✅ | `SubtitleUnbindDisplayAgent` | 1 |

### SaveLoad (3 of 15 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `CacheSaveGameImage` | 0 |
| ⬜ | `GetSaveGameImage` | 0 |
| ✅ | `LoadGame` | 2 |
| ✅ | `NewGame` | 5 |
| ✅ | `SaveGame` | 2 |
| ⬜ | `SaveGameIncremental` | 0 |
| ⬜ | `SaveLoadClearRuntimeProperties` | 0 |
| ⬜ | `SaveLoadCreateBanner` | 0 |
| ⬜ | `SaveLoadGetRuntimeProperties` | 0 |
| ⬜ | `SaveLoadGetSystemWriteOpUnderwayMessage` | 0 |
| ⬜ | `SaveLoadHasAvailableSpace` | 0 |
| ⬜ | `SaveLoadPostSave` | 0 |
| ⬜ | `SaveLoadPreSave` | 0 |
| ⬜ | `SaveLoadRemoveUserFiles` | 0 |
| ⬜ | `SaveLoadSetSaveDisplayName` | 0 |

### Camera (7 of 14 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `CameraActivate` | 8 |
| ✅ | `CameraGetFOV` | 0 |
| ✅ | `CameraGetScreenPosFromWorldPos` | 1 |
| ⬜ | `CameraGetSettled` | 0 |
| ✅ | `CameraPop` | 3 |
| ✅ | `CameraPush` | 6 |
| ✅ | `CameraSetFOV` | 0 |
| ⬜ | `CameraSetNavChore` | 0 |
| ⬜ | `CameraSetNavHome` | 0 |
| ⬜ | `CameraSetNavMode` | 0 |
| ⬜ | `CameraSetNavResetOnActivate` | 0 |
| ⬜ | `CameraSetNavTarget` | 0 |
| ⬜ | `CameraSetNavTargetOffset` | 0 |
| ✅ | `CameraSettle` | 1 |

### Thread (8 of 13 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `GetCurrentThread` | 0 |
| ✅ | `GetNumExecutingThreads` | 0 |
| ✅ | `Sleep` | 28 |
| ⬜ | `ThreadAllowSleep` | 0 |
| ✅ | `ThreadIsRunning` | 17 |
| ⬜ | `ThreadIsSleeping` | 0 |
| ✅ | `ThreadKill` | 31 |
| ⬜ | `ThreadSleep` | 0 |
| ⬜ | `ThreadSleepAll` | 0 |
| ✅ | `ThreadStart` | 54 |
| ⬜ | `ThreadWake` | 0 |
| ✅ | `ThreadWakeAll` | 0 |
| ✅ | `Yield` | 58 |

### Texture (0 of 12 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `Photo_CapturePhoto` | 0 |
| ⬜ | `Photo_GetPhotoTexture` | 0 |
| ⬜ | `Photo_IsPhotoReady` | 0 |
| ⬜ | `Photo_IsSlotUsed` | 0 |
| ⬜ | `Photo_LoadPhotos` | 0 |
| ⬜ | `Photo_SavePhotos` | 0 |
| ⬜ | `TextureGetMipMapping` | 0 |
| ⬜ | `TextureGetPixel` | 0 |
| ⬜ | `TextureSetFiltering` | 0 |
| ⬜ | `TextureSetMipMapping` | 0 |
| ⬜ | `TextureTestCollision` | 0 |
| ⬜ | `TextureTestCollision2` | 0 |

### Physics (0 of 9 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `PhysicsGetMovingAgentPos` | 0 |
| ⬜ | `PhysicsMoveAgent` | 1 |
| ⬜ | `PhysicsMoveAgentThroughBySpeed` | 1 |
| ⬜ | `PhysicsMoveAgentThroughByTime` | 1 |
| ⬜ | `PhysicsMoveAgentToBySpeed` | 1 |
| ⬜ | `PhysicsMoveAgentToByTime` | 1 |
| ⬜ | `PhysicsSetDoneMovingCallback` | 1 |
| ⬜ | `PhysicsStopAllMovingAgents` | 0 |
| ⬜ | `PhysicsStopMovingAgent` | 0 |

### WalkBoxes (5 of 8 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `WalkBoxesDisableAreaAroundAgent` | 4 |
| ✅ | `WalkBoxesDisableTri` | 1 |
| ✅ | `WalkBoxesEnableAll` | 3 |
| ✅ | `WalkBoxesEnableAreaAroundAgent` | 0 |
| ⬜ | `WalkBoxesGetClickPos` | 1 |
| ✅ | `WalkBoxesPosOnWalkBoxes` | 4 |
| ⬜ | `WalkBoxesSetVertexPos` | 0 |
| ⬜ | `WalkBoxesValidatePosition` | 0 |

### Animation (1 of 7 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `AnimationClear` | 0 |
| ⬜ | `AnimationCreate` | 0 |
| ⬜ | `AnimationGetLength` | 0 |
| ⬜ | `AnimationGetName` | 0 |
| ✅ | `PlayAnimation` | 4 |
| ⬜ | `PlayAnimationAndWait` | 0 |
| ⬜ | `PlayAnimationLooping` | 0 |

### Container (7 of 7 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `ContainerClear` | 3 |
| ✅ | `ContainerGetElement` | 14 |
| ✅ | `ContainerGetElementName` | 3 |
| ✅ | `ContainerGetNumElements` | 19 |
| ✅ | `ContainerInsertElement` | 18 |
| ✅ | `ContainerRemoveElement` | 8 |
| ✅ | `ContainerSetElement` | 5 |

### Rollover (1 of 7 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `RolloverEnableRolloverMesh` | 0 |
| ⬜ | `RolloverEnableTextBackgroundColor` | 0 |
| ⬜ | `RolloverEnableTextColor` | 0 |
| ⬜ | `RolloverGetText` | 0 |
| ✅ | `RolloverResetStatus` | 16 |
| ⬜ | `RolloverSetRolledOffCallback` | 0 |
| ⬜ | `RolloverSetRolledOnCallback` | 0 |

### Rules (0 of 7 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `RuleExecute` | 0 |
| ⬜ | `RulePerformActions` | 0 |
| ⬜ | `RulesAddAgentSelectionFilter` | 0 |
| ⬜ | `RulesEdit` | 0 |
| ⬜ | `RulesExecute` | 0 |
| ⬜ | `RulesSetActive` | 0 |
| ⬜ | `RuleTestCondition` | 0 |

### Install (0 of 6 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `InstallGetLanguage` | 0 |
| ⬜ | `InstallGetManual` | 0 |
| ⬜ | `InstallGetPath` | 0 |
| ⬜ | `InstallGetReadme` | 0 |
| ⬜ | `InstallGetRegistration` | 0 |
| ⬜ | `InstallGetUninstaller` | 0 |

### Acting (0 of 5 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `ActorToAgent` | 0 |
| ⬜ | `AgentToActor` | 0 |
| ⬜ | `StyleGuideSetMoodGroupIdle` | 0 |
| ⬜ | `StyleIdleSetManualControl` | 0 |
| ⬜ | `StyleIdleUsePersistentBehavior` | 0 |

### Audio (0 of 5 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `AudioPlay` | 0 |
| ⬜ | `AudioPlayAndWait` | 0 |
| ⬜ | `GetVoiceLength` | 0 |
| ⬜ | `VoicePlay` | 0 |
| ⬜ | `VoicePlayAndWait` | 0 |

### Debug (0 of 5 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `BreakIntoDebugger` | 0 |
| ⬜ | `DisableStats` | 0 |
| ⬜ | `Trace` | 0 |
| ⬜ | `TrackT3Object` | 0 |
| ⬜ | `ValidateMemory` | 0 |

### GameLogic (1 of 5 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `GameLogicClear` | 0 |
| ⬜ | `GameLogicGet` | 0 |
| ⬜ | `GameLogicSet` | 0 |
| ✅ | `GameLogicSetAgent` | 1 |
| ⬜ | `GameLogicSetChangedCallback` | 0 |

### Idle (0 of 5 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `IdleGetSlotDefaults` | 0 |
| ⬜ | `IdleSetSlotDefaultsBasePriority` | 0 |
| ⬜ | `IdleSetSlotDefaultsFriendlyName` | 0 |
| ⬜ | `IdleSetSlotDefaultsTransitionStyle` | 0 |
| ⬜ | `IdleSetSlotDefaultsTransitionTime` | 0 |

### Mesh (1 of 5 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `MeshGetAlphaMode` | 0 |
| ✅ | `MeshGetDiffuseTexture` | 1 |
| ⬜ | `MeshGetVertCount` | 0 |
| ⬜ | `MeshSetAlphaMode` | 0 |
| ⬜ | `MeshSetDiffuseTexture` | 0 |

### Localization (1 of 4 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `LocalizationClearAll` | 0 |
| ⬜ | `LocalizationGetAll` | 0 |
| ✅ | `LocalizationGetEnabled` | 6 |
| ⬜ | `LocalizationSetEnabled` | 0 |

### Sound (3 of 4 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `SoundPlay` | 10 |
| ✅ | `SoundPlayAndWait` | 2 |
| ⬜ | `SoundPlayNoReturn` | 0 |
| ✅ | `SoundSetPitch` | 2 |

### SQL (0 of 4 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `SQLConnect` | 0 |
| ⬜ | `SQLDisconnect` | 0 |
| ⬜ | `SQLSetLanguage` | 0 |
| ⬜ | `SQLSetProjectName` | 1 |

### String (0 of 4 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `StringFilename` | 0 |
| ⬜ | `StringPath` | 0 |
| ⬜ | `SymbolCompare` | 0 |
| ⬜ | `SymbolStringCompare` | 0 |

### Dictionary (0 of 3 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `DictionaryLoad` | 0 |
| ⬜ | `DictionaryMatch` | 0 |
| ⬜ | `DictionaryMatchSubString` | 0 |

### Engine (2 of 3 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `EngineAddOnAgentSetupCallback` | 0 |
| ⬜ | `EngineFlushCache` | 0 |
| ✅ | `EngineGetFrameNumber` | 0 |

### Http (2 of 2 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ✅ | `HttpGetAndWait` | 0 |
| ✅ | `HttpParseJson` | 0 |

### SyncFs (0 of 2 ported)

| | Function | Ch. 1 |
|---|---|---:|
| ⬜ | `SyncFsErase` | 0 |
| ⬜ | `SyncFsRefresh` | 0 |
