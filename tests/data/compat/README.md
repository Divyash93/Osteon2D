# Compatibility files

Files saved by earlier Osteon versions and by Spine. `tests/editor/test_compat.cpp` opens every one of them on each
build, so a change that breaks old projects fails the tests.

Never edit or regenerate these files. When the project format changes (`Document::kProjectFormat`), add a file saved by
the last build of the old format here, named `formatN_<what>.ost`, and a line for it in the test.

| File | What |
| --- | --- |
| `format0_character_rig.osteon` | A project from before format versioning (no `format` field) |
| `format1_rich.ost` | Format 1: every constraint type, a weighted mesh, a path, two animations |
| `spine42_*.json`, `spine42_rich.skel` | Spine 4.2 JSON and binary |
| `spine43_rich.json` | Spine 4.3 JSON |
