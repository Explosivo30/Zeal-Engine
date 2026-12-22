# NVIDIA Blast authoring in Zeal

This directory contains a source subset of [NVIDIA Blast 5.0.6](https://github.com/NVIDIA-Omniverse/PhysX/tree/f87feb8a733d81fe168e427656bdcc11be104187/blast), pinned at `f87feb8a733d81fe168e427656bdcc11be104187`. See `blast-sdk-LICENSE.md`, the notices in the files and the upstream repository license in `LICENSE.md`.

Zeal builds the geometry portion of Blast statically in CMake. The adapter in `EngineRuntimeZeal/BlastFracture.cpp` uses the pinned MeshImpl, VoronoiSitesGeneratorImpl and FractureToolImpl directly. The Unity plug-in, PhysX simulation, mesh cleaner, VHACD and Blast toolkit are outside this subset. Jolt handles dynamics and Zeal derives its support graph from the signed cut face IDs.

The project adds CMake and the third-party notice template. The two upstream changes remove DLL exports from NV_C_API in NvPreprocessor.h and include cmath in NvBlastExtAuthoringMeshUtils.cpp for std::roundf. When updating, preserve these changes, confirm the ownership of the triangle array returned by getBaseMesh and rerun ZealTests.

## Using the component

1. Choose a closed static mesh with consistently wound faces. Apply Destructible, set the seed, number of pieces and anchor faces, and select the interior material. Leave the exterior override empty to retain the object's original material slots.
2. Use **Bake Fracture** to save a .zealfracture under Assets/Fractures. Save the scene to retain its reference. Without a matching bake, Zeal prepares the mesh during scene startup. Re-bake older imported meshes to avoid recalculation on every load.
3. For an impact, call Destruction::ApplyImpact with the object ID, world point, impulse and radius. Detached fragments inherit the source time settings when enabled.

Zeal uses the native box cutter for builtin cubes. Imported meshes use LOD0 and must enclose a volume. Invalid or failed cuts keep the object intact. Each cell has one shrunken convex collision hull, so concavities and disconnected regions within the same cell can be bridged physically. The visible geometry uses the cut surface. Complex models may take time to prepare, so prefer baking in the editor.

The Windows Release regression suite covers an L-shaped solid, imported OBJ and glTF octahedra, submesh materials, UV seams, volume conservation, open mesh rejection, cache replacement and Jolt body creation.
