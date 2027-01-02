"""Create the named playtest map once, in a saved and idle Unreal Editor."""
from pathlib import Path
import hashlib
import unreal

SOURCE = "/Game/ZM/Maps/Tests/LVL_RogueArenaTest"
DESTINATION = "/Game/ZM/Maps/Tests/LVL_RoguePlaytest"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def create():
    editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not editor or editor.is_in_play_in_editor():
        raise RuntimeError("Stop PIE first.")
    content_dir = Path(unreal.Paths.project_content_dir()).resolve()
    source = content_dir / "ZM/Maps/Tests/LVL_RogueArenaTest.umap"
    destination = content_dir / "ZM/Maps/Tests/LVL_RoguePlaytest.umap"
    if not source.is_file():
        raise RuntimeError("The tracked source level is missing.")
    if destination.exists():
        unreal.log_warning("PLAY01D: destination exists; no overwrite. Open the existing playtest map.")
        return
    dirty = list(unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages())
    dirty += list(unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages())
    if dirty:
        raise RuntimeError("Save or resolve current dirty assets before creating a new level; no changes made.")
    before = digest(source)
    if not editor.new_level_from_template(DESTINATION, SOURCE):
        raise RuntimeError("Unreal could not create the playtest level; inspect Output Log, do not delete existing assets.")
    if not destination.is_file() or digest(source) != before:
        raise RuntimeError("Playtest map missing or original level changed; stop and inspect before committing.")
    unreal.log("PLAY01D: created " + DESTINATION + "; original arena unchanged. Open it and press Play.")


if __name__ == "__main__":
    create()
