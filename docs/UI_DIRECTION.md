# UI direction

## Current implementation

The production GUI is the Qt 5 Widgets implementation under `cpp/src/qt_main.cpp`.
It is the only maintained desktop GUI target and uses the same `pack_core` service
as the packaging backend.

## Recommended redesign

The interface uses Qt layouts and a QSS style layer for the palette, spacing,
typography, focus states, buttons, tabs, native file dialogs and progress controls.

Keep the boundary explicit.

```text
Qt Widgets GUI -> application service -> pack_core
```

The packaging core remains independent of Qt. Qt is used by the desktop front end
for the form-heavy workflow and does not change the SFX format implementation.
