# PLAY01D — One-click editor playtest

The named map `/Game/ZM/Maps/Tests/LVL_RoguePlaytest` enables the current first-zone five-room playtest in an editor build, with no arguments required. Open it in the content browser and press Play (PIE). The old `LVL_RogueArenaTest` remains the legacy arena without flags and retains the existing standalone `-Play01B`/QA interface. This change does not extend the zone to fifteen rooms or enable Shipping.

## One-time map creation (existing project, UE 5.8.4)

This PR contains source preparation; the binary map must be produced by Unreal Editor on the workstation, not copied/renamed as bytes.

1. In the original checkout, switch to this task branch after checking status. Build ZMEditor Win64 Development. Open the Editor; resolve any unsaved changes; do not overwrite existing edits.
2. Open `LVL_RogueArenaTest` and use File → Save Current Level As, saving a new map beside it named `LVL_RoguePlaytest`. Alternatively with the Python plugin enabled, run `ZM/Tools/Playtest/CreateRoguePlaytestMap.py` using the editor's Execute Python Script. It refuses dirty packages and existing destination files, creates a true level from the template, checks the original map hash, and saves/opens the new map. No raw copy or engine change.
3. Open the new map and press Play with no launch arguments. Select a form, verify first room renders and spawns enemies; clear the room and choose a door. Stop PIE normally and verify the editor stays open. The output log must contain `PLAY01D entry=named-map isolated-save=Play01B_Isolated`. Existing ordinary and old arena maps should retain their prior mode. The named map ignores legacy QA/Probe flags. Its saving uses Play01B_Isolated and Play01B_Isolated_Bak, even from PIE; confirm old Dev and shipping files are unchanged (hash existing files before/after, no copies).
4. Commit only the new level and any UE-created dependencies required for it to load. Verify the original map and project defaults are unchanged; send exact head SHA, build and short smoke result for review. Do not repeat the full five-room run.

Epic references: LevelEditorSubsystem new_level_from_template and EditorLoadingAndSavingUtils dirty package guards (UE 5.8 Python API).
