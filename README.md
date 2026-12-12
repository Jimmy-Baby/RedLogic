# RedLogic

RedLogic is a Redstone-inspired circuit editor and simulator for Windows. You can wire components together, group circuits into reusable modules, and step through the simulation to see how signals change.

## Build and run

On Windows x64, install CMake 3.25 or newer and Visual Studio 2022 with **Desktop development with C++**. Run these commands in PowerShell from the repository root.

```powershell
git submodule update --init --recursive
cmake --preset vs2022
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure
```

Launch `.\build\Debug\RedLogic.exe` or open `build/RedLogic.sln` in Visual Studio.

## Try the 8-bit ALU

1. Open **File > Open Example > 8-bit ALU Workbench**.
2. Choose **Simulation > Settle**. With the default inputs, `0x37 + 0x15` gives `0x4C`.
3. Change **Opcode** to **SUB** and settle again. **Result** should read `0x22`.
4. Double-click **8-Bit ALU** to inspect the circuit inside.

A running clock keeps scheduling events, so **Settle** can reach its limit. Use **Pause** (`F6`) and **Step** (`F10`) to advance one tick at a time.

## Saving and sharing

A `.redlogic` project saves the circuit, layout, watches, and breakpoints. Reopening starts a fresh simulation. To reuse modules in another project, export a `.redlogiclib` file from the **Modules** menu. Importing copies the modules and their dependencies into the project.

See [Development notes](docs/Development.md) for the code layout, simulation rules, and file versions.
