# UI direction

## Current baseline

The production GUI is the native Win32 implementation under `cpp/`. It remains
the supported build because it has the closest behavior to the reference tool
and has no additional GUI runtime dependency.

## Recommended redesign

For a visual refresh, use a small application style layer. The intended
`SindreQtStyle` feeling is a visual language, not a required toolkit. Qt
Widgets is one possible implementation for the existing form-heavy workflow,
native file dialogs, menus, checkboxes, combo boxes, and progress controls. A
custom `SindreStyle` layer
can define the palette, spacing, typography, focus states, and button metrics
without coupling the packaging core to the UI.

Keep the boundary explicit.

```text
Sindre-style GUI -> application service -> pack_core
Win32 GUI      -> application service -> pack_core
```

Dear ImGui is also a reasonable option for an internal tooling panel or diagnostic
window. It is less suitable as the primary editor because the product has many
native form controls and requires a conventional desktop layout.

The redesign should start after the current Win32 baseline is covered by the
same packaging smoke tests. The packaging core should not depend on Qt or ImGui.
