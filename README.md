# Graph Inspector

See what the eigenvalues of a graph say about its shape.

Draw a graph or paste an edge list, and Graph Inspector computes the full spectrum
of its Laplacian, normalized Laplacian and adjacency matrix. Pick any eigenvalue to
see its eigenvector painted on the graph.

![The karate club graph coloured by its Fiedler vector](docs/mode.jpg)

It is one C++20 program with no third-party libraries. The eigensolver, the HTTP
server and the interface are all in this repository. It runs on your own machine and
only accepts local connections.

## What you can do

- **Explore modes.** Step through the spectrum and watch each eigenvector on the graph, or let it vibrate.
- **Find the weak point.** The spectral cut shows which edges hold two halves together, next to the bounds Cheeger's inequality puts on the best possible cut.
- **Release heat** at a node and watch it spread. This is the exact solution of the heat equation, built from the Laplacian's eigenvectors.
- **Edit directly.** Add, connect and erase nodes on the canvas or in the text. Everything updates as you go, with undo.
- **Read the findings.** Each number has a one-line explanation.

![Three communities with the spectral cut highlighted](docs/cut.jpg)

## Build and run

You need CMake 3.20 or newer and a C++20 compiler. CI builds with MSVC on Windows and
GCC on Linux.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Then start it, and your browser opens:

```sh
./build/graph-inspector                 # Linux, or Windows with Ninja
.\build\Release\graph-inspector.exe     # Windows with Visual Studio's generator
```

On Windows, run these from "Developer PowerShell for VS" so CMake can find the compiler.

There is also a command line report:

```sh
graph-inspector example karate > karate.txt
graph-inspector analyze karate.txt          # add --json for everything
```

## Input format

One edge per line, with an optional weight. A name alone is an isolated node.

```
# comments start with # or %
a b
b c 2.5
d
```

Graphs are undirected. Self-loops and repeated edges are skipped with a warning.
Weights must be positive. The browser takes up to 500 nodes and the command line 3,000.

## What it computes

| Quantity | From |
|---|---|
| Connected pieces | multiplicity of 0 in the Laplacian spectrum |
| Algebraic connectivity | second Laplacian eigenvalue λ₂ |
| Spanning trees | (1/n) ∏ λᵢ over non-zero eigenvalues (Kirchhoff) |
| Kirchhoff index | n ∑ 1/λᵢ |
| Conductance bounds | ν₂/2 ≤ h ≤ √(2ν₂), from the normalized Laplacian (Cheeger) |
| Spectral cut | best prefix when nodes are sorted by D^(-1/2) v₂ |
| Suggested groups | widest gap among the smallest normalized eigenvalues (a heuristic) |
| Mixing time scale | 2/ν₂, for a lazy random walk |
| Triangles | (1/6) ∑ μᵢ³, from the adjacency matrix |
| Energy, Estrada index | ∑ \|μᵢ\|, ∑ exp μᵢ |
| Ramanujan test | non-trivial \|μᵢ\| ≤ 2√(d−1), for d-regular graphs |

## How it works

`src/eigen.cpp` reduces each symmetric matrix to tridiagonal form with Householder
reflections, then diagonalises it with the implicitly shifted QL algorithm.
Eigenvectors are stored as rows so the rotations run over contiguous memory. The
three matrices are solved in parallel.

The error of every eigenpair, `max |Av − λv|`, is measured on each run and shown under
Accuracy. If edge weights differ so much that a needed eigenvalue is lost to rounding,
the program says so instead of reporting a wrong number.

| Path | Contents |
|---|---|
| `src/graph.cpp` | edge list parser |
| `src/eigen.cpp` | symmetric eigensolver |
| `src/analysis.cpp` | graph properties |
| `src/server.cpp` | local HTTP server |
| `web/` | interface, compiled into the executable |
| `tests/` | test suites |

To work on the interface without rebuilding, run `graph-inspector --web-dir web` and
reload the page after each change.

## Tests

```sh
ctest --test-dir build -C Release --output-on-failure
```

The tests compare results with known closed-form spectra (complete graphs, paths,
cycles, hypercubes, the Petersen graph), check trace identities and triangle counts on
random graphs, and compare the spectral cut and Cheeger bounds with the true optimum
found by trying every subset of small graphs.

## Limits

- When an eigenvalue is repeated, its eigenvectors are not unique. The interface says so, and the pattern shown is one of many valid ones.
- The spectral cut is a good cut, not always the best one.
- The solver is dense, so time grows with the cube of the number of nodes.

## Credits

The karate club data is from W. W. Zachary, "An Information Flow Model for Conflict and
Fission in Small Groups", *Journal of Anthropological Research* 33 (1977).

Released under the [MIT License](LICENSE).
