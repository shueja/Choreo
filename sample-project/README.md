# Choreo Expression Sample

This standalone REPL consumes the installed `choreo-expression-evaluation` CMake package. It does not include or compile the library sources.

Its variables file demonstrates the lower-level `set_variables` API, not the
project variables document format. See `expression/evaluation/README.md` for
declaration-document syntax and evaluation.

## Build

Configure and install the expression infrastructure first (see `expression/evaluation/README.md`). Then configure this project with the expression install prefix and a compiler supported by WPILib:

```powershell
cmake -S .\sample-project -B .\sample-project\build -G Ninja `
  -DCMAKE_PREFIX_PATH="C:\path\to\expression-install" `
  -DCMAKE_C_COMPILER="C:\path\to\clang-cl.exe" `
  -DCMAKE_CXX_COMPILER="C:\path\to\clang-cl.exe"
cmake --build .\sample-project\build
ctest --test-dir .\sample-project\build --output-on-failure
```

The sample resolves WPILib using the repository's shared CMake configuration. It may require network access on the first configure unless dependencies are already available.

Run `expression_sample.exe` for the REPL. Enter an expression such as `2 m + 3 ft`; results are shown as an SI magnitude and LLNL unit. Enter `:quit` to exit. The `--smoke` option runs a scalar and geometry check.

From the repository root, load structured variables before starting the REPL:

```powershell
.\sample-project\build\expression_sample.exe --variables .\sample-project\example-variables.txt
```

Each non-comment line contains an ID, namespace path (or `-` for the root), variable name, and expression separated by `=`. For example, evaluate `2 m + offset` with the included file. Enter `:reload` to reload the variables; if loading fails, the previous context remains available.
Rotation methods such as `target.Rotation().Degrees()` return an angle displayed in SI radians; divide by `deg` to display a dimensionless degree value.