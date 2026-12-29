# Documentation Images & Editor Screenshots

Place real `ZealEditor` screenshots or captured viewport renders in this directory (`docs/assets/images/`).

## Recommended Naming

Use lowercase kebab-case filenames so paths stay portable across Windows, Linux, and web servers:

- `editor-workspace.png` — Full `ZealEditor` workspace (Viewport, Hierarchy, Inspector, Project, Console)
- `materials-inspector.png` — `.zealmat` PBR / Toon material inspector
- `navmesh-debug.png` — Viewport showing a baked NavMesh debug overlay
- `destruction-fracture.png` — Voronoi / Blast fracture in Play Mode
- `build-game-dialog.png` — Standalone `ZealPlayer` export dialog

## Embedding in Markdown

Reference images using paths relative to `docs/index.html`:

```markdown
![ZealEditor main workspace](assets/images/editor-workspace.png)
```

Keep images compressed (PNG or WebP, max width ~1600px) so the static `docs/` folder stays fast to upload and load.
