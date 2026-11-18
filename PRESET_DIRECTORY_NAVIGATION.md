# Keyboard browsing of `.milk` presets

Start with a specific preset; its containing directory becomes the active playlist:

```sh
./build/milkdropvk --preset "$HOME/presets-milkdrop-original/Milkdrop-Original/Eo.S. - glowsticks v2 03 music.milk" --fps 120
```

Or open a directory directly, starting at its alphabetically first loadable preset:

```sh
./build/milkdropvk --preset-dir "$HOME/presets-milkdrop-original/Milkdrop-Original" --fps 120
```

- **Right Arrow** or **PageDown**: next `.milk` file.
- **Left Arrow** or **PageUp**: previous `.milk` file.
- **R**: reload the currently selected preset; **F11**: fullscreen; **Esc**: exit.
- Dropping a `.milk` file changes both the active preset and browsed directory.

Only immediate regular files with `.milk` (case-insensitive) are included; nested
directories, `.milk2` files and unrelated files are ignored. Files are ordered by
ASCII case-insensitive filename, with original filename as a tie-breaker.
Navigation wraps around both ends and rescans the directory on every keypress.
Invalid or unsupported presets are logged and skipped without changing the active
selection. A single-file directory does not reload the same file on navigation.

Loading a new preset uses `PluginHost::loadPreset` so the normal runtime state
reset, parser, shader selection and texture resolution behavior remain intact.
Navigation is disabled during `--audit-frames` (to keep audits deterministic).
Without `--preset`, `--preset-dir`, or a dropped file, there is no directory to
navigate and the existing no-preset demo stays active.
