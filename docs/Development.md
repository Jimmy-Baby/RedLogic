# Development notes

## Code layout

| Directory | Responsibility |
| --- | --- |
| `RedLogicCore/src/RedLogicCore/` | Circuit model, compiler, simulator, examples, and file formats |
| `RedLogic/src/Editor/` | Canvas, controls, navigation, and signal monitor |
| `RedLogicTests/src/` | Headless tests, registered in `Main.cpp` |

## Circuit model

`CircuitDocument` stores module definitions. Editing a definition changes every instance. To inspect live signals, open a specific instance from the root circuit.

Connections identify ports by `PortKey`, so renaming a pin preserves its wiring. Removing a port can disconnect instances throughout the project.

Signal strength ranges from 0 to 15. Each wire delivers `max(0, source strength - attenuation)`. If an input accepts multiple sources, the strongest signal wins.

A bus groups 2 to 64 scalar ports. Lane 0 is the least significant bit. Any nonzero strength counts as 1 in the packed value. Expand the bus to inspect individual lanes.

## Simulation

The simulator processes delayed events in tick and sequence order. Breakpoints check watched values after signals settle for the current tick. A breakpoint can therefore pause the simulation while later events are still pending.

## Files

Both formats use JSON. `CircuitPersistence.cpp` reads `.redlogic` versions 1–5 and writes version 5. `ModuleLibrary.cpp` reads and writes `.redlogiclib` version 1.

## Building and testing

The `vs2022` CMake preset generates the solution and project files in `build/`. Binaries and the SDL2 runtime go in `build/<configuration>/`.

Run these commands from the repository root. Substitute `Release` or `Dist` for `Debug` in both commands that name a configuration.

```powershell
cmake --preset vs2022
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure
```
