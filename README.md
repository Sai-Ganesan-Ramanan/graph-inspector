<p align="center">
  <img src="docs/banner.svg" alt="Graph Inspector: see what the eigenvalues of a graph say about its shape" width="100%">
</p>

<p align="center">
  <a href="https://github.com/Sai-Ganesan-Ramanan/graph-inspector/actions/workflows/ci.yml"><img src="https://github.com/Sai-Ganesan-Ramanan/graph-inspector/actions/workflows/ci.yml/badge.svg" alt="CI status"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-338ced" alt="C++20">
  <img src="https://img.shields.io/badge/dependencies-none-338ced" alt="No dependencies">
  <img src="https://img.shields.io/badge/platforms-Windows%20%7C%20Linux-338ced" alt="Windows and Linux">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-338ced" alt="MIT license"></a>
</p>

A graph has a sound, the way a drum does. Its eigenvalues are the notes, and its
eigenvectors show how each node moves. Graph Inspector computes them all, lets you play
them, and explains what they reveal: where the graph would split, how fast things spread
through it, and how well it holds together.

The banner above is real output: three communities, vibrating in four of their modes.

![Stepping through modes, vibrating the graph, cutting it in two, spreading heat and viewing its matrices](docs/demo.gif)

## Highlights

<table>
  <tr>
    <td width="50%"><img src="docs/cut.png" alt="Three communities with the spectral cut highlighted"></td>
    <td width="50%"><img src="docs/heat.png" alt="Heat spreading across a grid"></td>
  </tr>
  <tr>
    <td><b>Find the weak point.</b> The spectral cut shows the few edges holding two halves together, next to the limits Cheeger's inequality sets for any cut.</td>
    <td><b>Release heat.</b> Click a node and watch heat spread. This is the exact solution of the heat equation, built from the Laplacian's eigenvectors.</td>
  </tr>
  <tr>
    <td><img src="docs/matrices.png" alt="Degree, adjacency and Laplacian matrices side by side"></td>
    <td><img src="docs/light.png" alt="A binary tree in the light theme"></td>
  </tr>
  <tr>
    <td><b>See the matrices.</b> D − A = L, side by side. Point at a cell to follow it across all three, or copy a matrix as text.</td>
    <td><b>Draw your own.</b> Add, connect and erase nodes, paste an edge list, or start from ten examples. Everything updates as you go.</td>
  </tr>
</table>

## Quick start

You need CMake 3.20 or newer and a C++20 compiler. There is nothing else to install.

```sh
git clone https://github.com/Sai-Ganesan-Ramanan/graph-inspector
cd graph-inspector
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Then start it, and your browser opens:

```sh
./build/graph-inspector                 # Linux, or Windows with Ninja
.\build\Release\graph-inspector.exe     # Windows with Visual Studio's generator
```

On Windows, run these from "Developer PowerShell for VS" so CMake can find the compiler.
Everything runs on your own machine, and the server only accepts local connections.

### On the command line

```console
$ graph-inspector example karate > karate.txt
$ graph-inspector analyze karate.txt
Structure
  nodes                        34
  edges                        78
  ...
First eigenvalues
  Laplacian, smallest          0  0.468525  0.909248  1.12501  1.2594  1.59928
  ...
```

Add `--json` to get everything, including every eigenvector.

<details>
<summary><b>Input format</b></summary>

One edge per line, with an optional weight. A name alone is an isolated node.

```
# comments start with # or %
a b
b c 2.5
d
```

Graphs are undirected. Self-loops and repeated edges are skipped with a warning.
Weights must be positive. The browser takes up to 500 nodes and the command line 3,000.
</details>

## The maths

With adjacency matrix $A$ and degree matrix $D$, the program diagonalises three matrices:
the Laplacian $L$, the normalized Laplacian $N$ and $A$ itself.

$$L = D - A \qquad N = D^{-1/2} L D^{-1/2} \qquad A$$

Write $\lambda_i$, $\nu_i$ and $\mu_i$ for the eigenvalues of $L$, $N$ and $A$. Then:

| What you see | Where it comes from |
|---|---|
| Connected pieces | how many $\lambda_i$ are zero |
| Algebraic connectivity | $\lambda_2$ |
| Spanning trees | $\frac{1}{n} \prod_{i \ge 2} \lambda_i$ (Kirchhoff's theorem) |
| Kirchhoff index | $n \sum_{i \ge 2} 1/\lambda_i$ |
| Heat at time $t$ | $\sum_i e^{-\lambda_i t} \langle v_i, u_0 \rangle v_i$ |
| Limits on the best cut | $\nu_2 / 2 \le h \le \sqrt{2 \nu_2}$ (Cheeger's inequality) |
| Spectral cut | best prefix of the nodes sorted by $D^{-1/2} v_2$ |
| Suggested groups | widest gap among the smallest $\nu_i$ (a heuristic) |
| Mixing time scale | $2 / \nu_2$, for a lazy random walk |
| Triangles | $\frac{1}{6} \sum_i \mu_i^3$ |
| Energy and Estrada index | $\sum_i \lvert \mu_i \rvert$ and $\sum_i e^{\mu_i}$ |
| Ramanujan test | non-trivial $\lvert \mu_i \rvert \le 2\sqrt{d-1}$, for $d$-regular graphs |

## How it works

```mermaid
flowchart LR
    A[Edge list] --> B[Parser]
    B --> C[L, normalized L, A]
    C --> D[Householder<br>reduction]
    D --> E[Implicit QL]
    E --> F[Graph properties]
    F --> G[Browser interface]
    F --> H[Command line report]
    G & H ~~~ I[" "]
    style I fill:none,stroke:none
```

**The eigensolver is written from scratch** in [`src/eigen.cpp`](src/eigen.cpp). Householder
reflections reduce each symmetric matrix to tridiagonal form, and the implicitly shifted QL
algorithm finishes the job. Eigenvectors are stored as rows so that rotations run over
contiguous memory, and the three matrices are solved in parallel.

**It checks its own work.** The error of every eigenpair, $\max \lvert Av - \lambda v \rvert$, is
measured on each run and shown under Accuracy. If edge weights differ so much that a needed
eigenvalue is lost to rounding, the program says so instead of reporting a wrong number.

**It is a single executable.** The interface in [`web/`](web) is plain HTML, CSS and
JavaScript, compiled into the program and served by a small built-in HTTP server.

| Path | Contents |
|---|---|
| [`src/graph.cpp`](src/graph.cpp) | edge list parser |
| [`src/eigen.cpp`](src/eigen.cpp) | symmetric eigensolver |
| [`src/analysis.cpp`](src/analysis.cpp) | graph properties |
| [`src/server.cpp`](src/server.cpp) | local HTTP server |
| [`web/`](web) | interface |
| [`tests/`](tests) | test suites |

To work on the interface without rebuilding, run `graph-inspector --web-dir web` and
reload the page after each change.

## Tests

```sh
ctest --test-dir build -C Release --output-on-failure
```

Results are compared with known closed-form spectra (complete graphs, paths, cycles,
hypercubes, the Petersen graph). Trace identities and triangle counts are checked on random
graphs. The spectral cut and Cheeger limits are compared with the true best cut, found by
trying every subset of small graphs.

## Limits

- When an eigenvalue is repeated, its eigenvectors are not unique. The interface says so, and the pattern shown is one of many valid ones.
- The spectral cut is a good cut, not always the best one.
- The solver is dense, so time grows with the cube of the number of nodes.

## Credits

The karate club data is from W. W. Zachary, "An Information Flow Model for Conflict and
Fission in Small Groups", *Journal of Anthropological Research* 33 (1977).

Released under the [MIT License](LICENSE).
