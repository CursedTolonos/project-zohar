# Interaction markers for Episode I

During exploration, pale blue arrows point to nearby passages and amber exclamation marks highlight people and objects you can interact with. The hints appear in the game world. They work with the original radar or alongside the [field minimap](field-minimap.md).

A marker is a hint. Story conditions can still lock a door, and some scripted interactions have no marker. When several hints overlap, passages take priority.

## Make a marker mod

Create a mod folder with this `mod.toml` file.

```toml
id = "interaction-markers"
name = "Interaction Markers"
version = "1.0"
game = "x1"
```

In that folder, create `files/zohar/x1/interaction-markers.txt` with any text. The game checks whether an enabled mod overrides this file. You can also pack the folder with `zmod pack`.

Enable the mod in the [launcher's Mods screen](installing-mods.md) before starting Episode I. Disable it there to hide the hints. This requires a build that includes interaction marker support.
