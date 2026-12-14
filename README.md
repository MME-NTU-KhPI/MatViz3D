# <img src="img/README/icon.ico" alt="App Icon" width="50" height="50" style="vertical-align: middle; margin-right: 8px;"> MatViz3D

Voxel-based generator of polycrystalline and composite microstructures with grain statistics, crystallographic texture and micromechanical (FFT / ANSYS) homogenization

![](https://img.shields.io/badge/C++-282828?logo=cplusplus) ![](https://img.shields.io/badge/Qt%206-282828?logo=qt) ![](https://img.shields.io/badge/QML-282828?logo=qt) ![](https://img.shields.io/badge/OpenGL-282828?logo=opengl) ![](https://img.shields.io/badge/OpenMP-282828) ![](https://img.shields.io/badge/HDF5-282828) ![](https://img.shields.io/badge/SQLite-282828?logo=sqlite) ![](https://img.shields.io/badge/Python-282828?logo=python) ![](https://img.shields.io/badge/Git-282828?logo=git) ![](https://img.shields.io/badge/GitHub-282828?logo=github)

[![Build MatViz3D](https://github.com/MME-NTU-KhPI/MatViz3D/actions/workflows/qml-development.yml/badge.svg?branch=qml-development)](https://github.com/MME-NTU-KhPI/MatViz3D/actions/workflows/qml-development.yml)
[![GitHub commit activity (branch)](https://img.shields.io/github/commit-activity/m/MME-NTU-KhPI/MatViz3D?labelColor=%23282828%3B&color=%2300897B)](https://github.com/MME-NTU-KhPI/MatViz3D/pulse) ![GitHub watchers](https://img.shields.io/github/watchers/MME-NTU-KhPI/MatViz3D?labelColor=%23282828%3B&color=%2300564D) ![GitHub Repo stars](https://img.shields.io/github/stars/MME-NTU-KhPI/MatViz3D?labelColor=%23282828%3B&color=%2300897B) ![GitHub forks](https://img.shields.io/github/forks/MME-NTU-KhPI/MatViz3D?labelColor=%23282828%3B&color=%2300564D) ![GitHub repo size](https://img.shields.io/github/repo-size/MME-NTU-KhPI/MatViz3D?labelColor=%23282828%3B&color=%2300564D)

<!-- TODO: додати бейдж ліцензії та DOI, коли буде оформлено:
![License](https://img.shields.io/github/license/MME-NTU-KhPI/MatViz3D)
[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.17865073.svg)](https://doi.org/10.5281/zenodo.17865073)
-->

___
[English Version](#english-version) | [Українська версія](#українська-версія)
___

## English Version

<p align="center">
  <img src="img/README/matviz3d_window.gif" alt="MatViz3D main window: cellular-automaton grain growth in the 3D viewport" width="900">
</p>

**MatViz3D** is a desktop application for generating, visualizing and analyzing three-dimensional representative volume elements (RVEs) of polycrystalline and composite materials. Microstructures are built on a voxel grid by cellular automata, Voronoi tessellation and related growth algorithms, then characterized statistically, assigned a crystallographic texture and a material from the built-in database, and passed to a micromechanical solver (in-memory FFT or ANSYS) to obtain the effective stiffness, the stress–strain fields and a Hill yield surface.

The generated RVEs and datasets are used as input for data-driven yield surfaces of polycrystalline materials (see [Publications](#publications)).

> 📖 This README only lists **what MatViz3D can do**. Parameter descriptions, algorithm details, file formats and step-by-step tutorials live in the **[GitHub Wiki](https://github.com/MME-NTU-KhPI/MatViz3D/wiki)**.

### Key Features

#### Microstructure generation

Six generation algorithms on a voxel grid, all with an optional periodic cell, material and texture assignment, and step-by-step animation of growth:

<details>
<summary><b>Polycrystall</b> — cellular-automaton grain growth (Moore / von Neumann / Radial neighbourhood)</summary>

Grains grow from random nuclei by a cellular automaton with a selectable neighbourhood stencil: **Moore** (26 neighbours — faces, edges and vertices), **von Neumann** (6 neighbours — faces only) or **Radial** (18 neighbours — faces and edges). The stencil controls the grain shape (from cube-like to almost equiaxed with smooth boundaries). Additional modes: periodic boundary conditions and a **thin-layer** mode, where all nuclei are placed on one face and the grains grow through the cube as a columnar film (`--thin-layer`, `--layer-direction`). Growth is OpenMP-parallel.

| Moore (26) | von Neumann (6) | Radial (18) | Thin film |
|:---:|:---:|:---:|:---:|
| <img src="img/README/preview_moore.png" width="180"> | <img src="img/README/preview_neumann.png" width="180"> | <img src="img/README/preview_radial.png" width="180"> | <img src="img/README/preview_thin_film.png" width="180"> |

</details>
<details>
<summary><b>Voronoi</b> — tessellation under a Minkowski metric and a 3D metric tensor</summary>

Every voxel is assigned to the nearest seed under a generalized Minkowski *L<sub>p</sub>* metric (*p* = 1 octahedral, 2 Euclidean, large *p* cuboidal grains) and a 3D Riemannian metric tensor **M**. A diagonal tensor stretches the grains along the axes (rolled, columnar structures), off-diagonal terms rotate the elongation axes. Presets: *Sphere*, *Prolate (Needle)*, *Oblate (Disc)*, *Triaxial Ellipsoid*, *Superellipsoid (Cube)*, *Columnar (Z / X)*, *Rolled (Orthotropic)*, *Sheared (45° XY)*, *Custom*. The tessellation is exact and one-shot; the animation reveals it in distance bands.

| Euclidean, *p* = 2 | Columnar (Z-axis) preset |
|:---:|:---:|
| <img src="img/README/preview_voronoi.png" width="180"> | <img src="img/README/preview_voronoi_columnar.png" width="180"> |

</details>
<details>
<summary><b>Probability</b> — stochastic automaton with anisotropic superellipsoidal kernels</summary>

The filling probability of each of the 26 neighbours is derived from a superellipsoid |x/a|<sup>p</sup> + |y/b|<sup>p</sup> + |z/c|<sup>p</sup> ≤ 1 with half-axes *a*, *b*, *c*, exponent *p* and three Euler rotation angles, which gives textured, elongated or flattened grains. Shape presets (*Sphere*, *Prolate*, *Oblate*, *Triaxial*, *Superellipsoid*, *Custom*), two kernel construction modes (*Volume Sampling* / *Surface Flux*), a thermodynamic **Stefan number** that limits the growth rate (cooling), and **continuous wave nucleation** where new nuclei appear as the solid fraction grows (initial nuclei, peak and end fractions). Results are bit-for-bit reproducible for a given seed regardless of the thread count.

| Prolate (Needle) preset | Wave nucleation |
|:---:|:---:|
| <img src="img/README/preview_probability_needle.png" width="180"> | <img src="img/README/preview_probability_wave.png" width="180"> |

</details>
<details>
<summary><b>Composite</b> — fibre-reinforced RVE</summary>

One, two or three orthogonal families of continuous elliptical fibres (1D along Z, 2D along X and Y, 3D along X, Y and Z) on a square or hexagonal lattice. The fibre radius is bisected to hit the **target volume fraction** exactly; imperfections — centre jitter, cross-section aspect ratio, in-plane angle scatter, optional overlap. The matrix and the fibres are two different materials from the database (e.g. epoxy / carbon fibre, epoxy / E-glass), and both solvers use the full anisotropic (transversely isotropic) fibre stiffness rotated into each fibre's own axis.

<img src="img/README/preview_composite.png" width="180">

</details>
<details>
<summary><b>DLCA</b> — diffusion-limited cluster aggregation</summary>

Particles perform random walks and stick together on contact, growing fractal, dendrite-like aggregates that can be used as porous or skeletal structures.

<img src="img/README/preview_dlca.png" width="180">

</details>
<details>
<summary><b>Lattice</b> — periodic cellular metamaterial RVE (TPMS, struts, plates, honeycombs, spinodoids, Fourier series, smoothed noise, random cubic assemblies, foams, grown mycelium, bio-inspired and architected forms)</summary>

One solid phase plus void, tiled from unit cells of a chosen family: TPMS level sets (gyroid, Schwarz P, Schwarz D, IWP) as **sheet** or **skeletal** solids, **strut** lattices (simple cubic, BCC, FCC, octet), **hexagonal** and **re-entrant (auxetic) honeycombs** extruded along Z (wall angle and rib ratio adjustable), **spinodoid** Gaussian random fields that stay periodic in the cube (isotropic, or confined to cones about the axes for columnar and lamellar structures), an open **Fourier-series** family whose geometry is a vector of wave amplitudes and phases, drawn from the seed or read from a file (optionally with full **cubic symmetry**), **smoothed noise** (Gaussian-blurred white noise) as the most random printable option, **cubic assemblies** — random struts, plates and spherical shells with windows, repeated by all 48 symmetries of the cube, the free-form kind of cell topology optimization produces — and **plate lattices** on the {100}, {110} and {111} plane families, alone or united, with optional circular holes through the panel centres. Any two families can be **united** (`lattice_union`, e.g. plates + octet struts), a third one **carved out** (`lattice_subtract` with its own size: spheres at the SC/BCC/FCC sites or cylinders along the axes give windows and channels), and the field **smoothed** before the level is solved (`lattice_smooth`), which rounds corners and blends junctions like fillets. The **relative density is the input**: the level that produces it is read off the sorted field, and the achieved density plus an estimated wall/strut thickness (in voxels) are reported and stored in the HDF5 metadata. Every cell is then run through a **printability check** (floating islands, more than one separate solid body, walls thinner than a minimum, unsupported overhangs for the best of the six build directions, closed pores) whose verdict and measures go into the same metadata; `--require_printable` stops a headless run before the stress solve when the cell fails. Optional thickness grading along Z, seeded thickness jitter (print scatter) and rotation of the lattice. The base material comes from the database (`PETG`, `PLA`, or any other row) or, for datasets, as numbers: `--material_iso E,nu` (isotropic) or `--material_ti E,nu,r` (transversely isotropic about the build axis Z, E<sub>z</sub> = r·E); void is grain id 0, which the FFT solver treats as a soft phase. `lattice_cell_mm` sets the physical cell size the printability check works in. The waves that define the spinodoid, Fourier and TPMS cells are written to `geometry/lattice_wave_terms` (kx ky kz amplitude phase per wave) — the geometry vector of a property-to-geometry network. A grown fungal **mycelium** (`mycelium`) is the bio-inspired family: hyphae forage on a nutrient substrate, branch, fuse with hyphae they come close to and taper with every branch order (`--mycelium_mode substrate`), or form the skeletal + binding tissue of a bracket fungus (`polypore`), two layers joined by vertical anchors (`mat`) or a colony graded along Z by its substrate (`layered`); its hyphae go to `geometry/lattice_mycelium_segments` and `--mycelium_file` reads them back. Three more minimal surfaces come as sheets (**Neovius**, **Fischer–Koch S**, **Lidinoid**, from their exact Fourier expansions), and twelve **bio-inspired and architected forms**, each shaped by three knobs `--form_a/b/c` in 0..1 whose meaning depends on the form: the braced square grid of the **glass sponge** *Euplectella*, a **chiral twist** cell (rings on the faces and bars between them; compression twists it), **woven** yarns, the helicoidal **Bouligand** plywood of the mantis-shrimp club, a **diamond** ball-and-stick lattice, a **3D re-entrant** (auxetic) truss, a **radiolarian** skeleton (perforated nested shells and spines), **trabecular bone** (Voronoi rods and plates stretched along Z), **softwood** tracheids with pits and a growth ring, **cuttlebone** (septa joined by walls that grow wavy towards the ceiling), a **Turing pattern** grown by Gray–Scott reaction–diffusion, and a **hierarchical gyroid** whose walls are a finer gyroid. Fifty-one families in all; `MatViz3D --help` lists their keys. `--remove_islands` turns every floating island into void before the printability check and the solve, and `--lattice_metric_y/z` thins or thickens the members along Y and Z: a continuous anisotropy knob for the strut, plate, cubic-assembly and uniform-wall sheet families (metric 1 keeps every cell bit for bit).

</details>

Legacy names (`Moore`, `Neumann`, `Radial`, `Probability Circle`, `Probability Ellipse`) are still accepted as aliases on the command line.

#### Visualization and analysis

- **3D viewport** (OpenGL): rotation, zoom, isometric/dimetric presets, exploded view, orientation triad, grain legend, animation of growth with adjustable speed; deformed-shape rendering of the solved fields with a colormap legend.
- **Grain statistics**: histograms and descriptive statistics of 3D grain properties (volume, surface area, equivalent sphere radius, moments of inertia…) and of 2D sections; after a stress solve — distributions of the deformed state (full-volume voxel fields or per-grain means, kernel density estimation). Export to PNG / SVG / CSV.
- **Crystallographic texture editor**: presets `random`, `extrusion`, `rolling`, `recrystallization`, `shear`, `scattered_cube` for FCC and BCC lattices with adjustable scatter; standard components Cube {001}<100>, Goss {110}<001>, Copper {112}<11-1>, Brass {110}<112>, S {123}<634> and fibre textures; conversion between Miller indices, Bunge Euler angles and ANSYS rotation angles; ODF sections.
- **Material database** (SQLite, editable in the app): ~40 materials with the full 21-constant elasticity matrix (c11…c66) and lattice type — cubic metals (Cu, Fe, Al, W, Ni…), hcp metals, semiconductors, ceramics, composite constituents (Epoxy, E-glass, Al2O3, SiC, C-fiber) and printing plastics (PETG, PLA).
- **Stress analysis of the RVE** with two interchangeable solvers writing the same HDF5 schema:
  - **FFT** — built-in spectral homogenization, no external software, live convergence plot. Two schemes: the Moulinec–Suquet basic fixed point and a conjugate-gradient (Galerkin) scheme whose iteration count grows with the square root of the phase contrast instead of linearly; `auto` picks CG for porous or high-contrast cells (lattices, void) and the basic scheme otherwise (`--fft_scheme`, `--fft_tol`, `--fft_max_iter`). Willot's rotated discretization (`--fft_discretization rotated`) converges for true pores and underestimates thin walls less; the void stiffness is adjustable (`--fft_void_eta`). Every stiffness run also reports the share of the strain energy carried by the solid (a soft void that props the cell up shows here), a strain-concentration (sensitivity) index and a 36×36 sensitivity tensor that gives the first-order change of the cell stiffness for any change of the material law;
  - **ANSYS** — automatic export of the voxel geometry to SOLID185 elements, APDL generation and result parsing.

  Modes: `stiffness` (6 unit-strain solves → effective compliance **S**, stiffness **C**, Poisson matrix and engineering moduli), `single` (one prescribed macroscopic strain tensor) and `dataset` (Hill yield-criterion calibration on random loads, then hundreds of load cases on the Hill ellipsoid with full per-voxel stress/strain fields). Results: **elastic anisotropy surface** (directional Young's modulus, Zener ratio, bulk modulus), **tensor glyphs and hyperstreamlines** of the stress/strain fields on slices, von Mises fields on the deformed shape.
- **Dataset browser** (the **Dataset** tab of the Data panel, **File → Dataset browser**, or `MatViz3D --browse <folder>`): open a dataset folder written by the orchestrator (`manifest.csv` + `cells/*.hdf5`), filter its rows by group, status or id, step through them, and read every parameter of the selected cell — geometry for its family, material law, printability report, effective moduli, sensitivity index — while the cell itself appears in the 3D viewport; the stiffness matrix is shown as a 6×6 grid in one unit, and **Open as matrix…** opens it (C or S) in the matrix editor.
- **Property-based cell selection** (the **Selector** tab): target E / G / ν (one value for all directions or per axis), anisotropy ratios (E z/E x, E max/E min, Zener ratio, A<sup>U</sup>…), the printing material, a density range and a family in, the closest accepted cells of the open dataset out; each cell is moved to the user's material (E scales C exactly, the step in ν and anisotropy goes through the cell's sensitivity tensor).
- **Generation by a neural network** (the **Neural** tab): a latent diffusion model (an autoencoder 64³ ↔ code 16³ × 4 and a 3D U-Net) trained on the Lattice dataset builds a cell from pure noise for the given target properties and printing material, run by the program's own C++ code without any ML library; then the printability check and removal of loose pieces. **Solve and compare** solves the generated cell with the dataset's settings (on the GPU through PyTorch when it is installed, else on the CPU) and lists the obtained properties next to the asked ones, and a property predictor gives an estimate before the solve. A **request check** flags targets that physics rules out (Voigt and Hashin–Shtrikman bounds, the joint bound of E and G, consistency of the numbers) before anything is generated. The model weights are not in git: see [`tools/neural/README.md`](tools/neural/README.md).
- **HDF5 project viewer**: open previously saved datasets, browse load steps on a timeline scrubber, inspect generator parameters, effective stiffness, applied loading and deformed statistics without re-computing anything.
- **Export**: PNG (with automatic cropping, 300 DPI, legend cards), true-vector SVG, clipboard, CSV (voxels, statistics, load steps), VRML, HDF5.

#### Automation

- **Command-line / headless mode** (`--nogui --autostart`) for batch generation and dataset building on a cluster; `--help-json` dumps the complete option schema, algorithms, materials and ready-made recipes as JSON for scripts and AI agents.
- **Python package [`pymv3d`](https://github.com/MME-NTU-KhPI/matviz3d-py)** — a thin launcher + HDF5-to-NumPy reader (voxels, orientations, S/C/P tensors, per-voxel stress and strain fields, macro response).
- **Dataset orchestrator** [`tools/dataset/make_dataset.py`](tools/dataset/README.md) — builds Lattice datasets: Sobol sampling of the families and of the material law, a printability gate, an adaptive grid (64³ or 128³ by wall thickness), adaptive void stiffness, Parquet tables and a dataset card.
- **OpenMP** parallelism with the thread count auto-detected from the physical cores.

### Examples

Growth of microstructures by different algorithms, recorded from the 3D viewport (`--animate`):

| <img src="img/README/algo_moore.gif" alt="Polycrystall, Moore" width="385"> | <img src="img/README/algo_neumann.gif" alt="Polycrystall, von Neumann" width="385"> |
|:---:|:---:|
| Polycrystall — Moore (26) | Polycrystall — von Neumann (6) |

| <img src="img/README/algo_radial.gif" alt="Polycrystall, Radial" width="385"> | <img src="img/README/algo_thin_film.gif" alt="Thin film" width="385"> |
|:---:|:---:|
| Polycrystall — Radial (18) | Polycrystall — thin-film mode (`--thin-layer`) |

| <img src="img/README/algo_voronoi.gif" alt="Voronoi" width="385"> | <img src="img/README/algo_voronoi_columnar.gif" alt="Voronoi columnar" width="385"> |
|:---:|:---:|
| Voronoi, Euclidean metric | Voronoi, *Columnar (Z-axis)* metric preset |

| <img src="img/README/algo_probability_needle.gif" alt="Probability needle" width="385"> | <img src="img/README/algo_probability_wave.gif" alt="Probability wave nucleation" width="385"> |
|:---:|:---:|
| Probability — *Prolate (Needle)* kernel | Probability — wave nucleation |

| <img src="img/README/algo_composite.gif" alt="Composite" width="385"> | <img src="img/README/algo_dlca.gif" alt="DLCA" width="385"> |
|:---:|:---:|
| Composite — 2D hexagonal fibre packing, V<sub>f</sub> = 0.4 | DLCA — cluster aggregation |

<!-- TODO (screenshots of the other windows, add when ready):
| <img src="img/README/screenshot_statistics.png" width="385"> | <img src="img/README/screenshot_texture.png" width="385"> |
| Grain statistics | Crystallographic texture editor |
| <img src="img/README/screenshot_stress.png" width="385"> | <img src="img/README/screenshot_anisotropy.png" width="385"> |
| Stress analysis | Elastic anisotropy surface |
| <img src="img/README/screenshot_materials.png" width="385"> | <img src="img/README/screenshot_hdf5.png" width="385"> |
| Material database | HDF5 project viewer |
-->

### Installation

#### Ready-made builds

Download the installer or package for your platform from the [Releases](https://github.com/MME-NTU-KhPI/MatViz3D/releases) page:

| Platform | File |
|---|---|
| Windows | `MatViz3D-Setup.exe` |
| Linux (Debian/Ubuntu) | `matviz3d_*.deb` |
| Linux (Fedora/RHEL) | `matviz3d-*.rpm` |

The ANSYS solver additionally requires a licensed ANSYS Mechanical APDL reachable from `PATH`; the FFT solver has no external dependencies.

#### Building from source

Requirements:

- **Qt 6.6.3** or newer (developed against 6.8; modules `quick`, `quickcontrols2`, `sql`, `printsupport`, `opengl`, `widgets`, `openglwidgets`, `quickwidgets`, `concurrent`, `qt5compat`)
- C++17 compiler with **OpenMP** (GCC / MinGW / Clang)
- **HDF5** library (auto-detected by `MatViz3D.pro`: `C:\Program Files\HDF_Group\HDF5\<version>` on Windows, `/usr/include/hdf5/serial` on Linux)
- OpenGL

```bash
# Linux (Ubuntu) dependencies
sudo apt-get install build-essential libgl1-mesa-dev libglu1-mesa-dev \
                     mesa-common-dev libhdf5-dev

git clone https://github.com/MME-NTU-KhPI/MatViz3D.git
cd MatViz3D
qmake6 MatViz3D.pro CONFIG+=release
make -j$(nproc)
```

```bat
:: Windows (MinGW from the Qt installer)
C:\Qt\6.8.1\mingw_64\bin\qtenv2.bat
qmake MatViz3D.pro CONFIG+=release
mingw32-make -j4
```

<!-- TODO: перевірити та вказати гілку за замовчуванням (зараз збірка йде з qml-development) -->

### Usage

#### Graphical interface

1. Launch the application.
2. Set the cube size and the number of nuclei (or their concentration in % of the volume).
3. Pick a generation algorithm — the parameter panel adapts to it (neighbourhood, metric preset, kernel shape, fibre layout…).
4. Press **START** and follow the growth in the 3D viewport (toggle animation and its speed on the toolbar).
5. Rotate, zoom, cut and explode the cube; open **Statistics** for histograms of grain properties.
6. Optionally assign a texture (**Window → Texture**) and a material (**Window → Materials**).
7. Run **Window → Stress analysis**: choose FFT or ANSYS and the mode (stiffness / single / dataset); inspect the moduli, the anisotropy surface and the fields on the deformed shape.
8. Save the structure or the whole dataset as HDF5 and re-open it later in the **HDF5 project** window; export images and CSV tables.

#### Command line

```bash
# Periodic Voronoi polycrystal, 30³ voxels, 50 grains, copper
MatViz3D --nogui --autostart --algorithm Voronoi --size 30 --points 50 --periodic \
         --material Cu --seed 42 --output voronoi.hdf5

# Cellular automaton (Moore), thin-film mode
MatViz3D --nogui --autostart --algorithm Polycrystall --neighborhood Moore --size 64 \
         --points 60 --thin-layer --layer-direction +Z --output film.hdf5

# Elongated grains: probabilistic automaton with a rotated superellipsoid kernel
MatViz3D --nogui --autostart --algorithm Probability --size 80 --concentration 0.05 \
         --halfaxis_a 3.0 --halfaxis_b 1.0 --halfaxis_c 1.0 --orientation_angle_c 30 \
         --stefan_number 100 --output elongated.hdf5

# 2D hexagonal carbon/epoxy composite, 40 % fibre volume fraction
MatViz3D --nogui --autostart --algorithm Composite --size 40 --composite_dim 2d \
         --composite_packing hexagonal --fiber_volume_fraction 0.4 \
         --matrix_material Epoxy --fiber_material C-fiber --output composite.hdf5

# Effective stiffness (6 unit-strain FFT solves) of an aluminium polycrystal with rolling texture
MatViz3D --nogui --autostart --algorithm Voronoi --size 32 --points 60 --material Al \
         --texture rolling --scatter 11 \
         --run_stress_calc --solver fft --stress_mode stiffness --output stiffness.hdf5

# Full dataset: Hill calibration + 300 load cases with per-voxel fields
MatViz3D --nogui --autostart --algorithm Polycrystall --size 32 --points 60 --material Cu \
         --run_stress_calc --solver fft --stress_mode dataset --num_rnd_loads 150 --output dataset.hdf5

# Lattice cell as a dataset row: one 12 mm sheet-gyroid cell, material as numbers, exit code 3
# when not printable, Willot discretization, stiffness only, no per-voxel fields
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family gyroid_sheet --size 64 \
         --cells_per_edge 1 --relative_density 0.3 --lattice_cell_mm 12 --material_iso 2.0,0.38 \
         --require_printable --no_fields --run_stress_calc --solver fft --stress_mode stiffness \
         --fft_discretization rotated --fft_tol 1e-5 --output cell.hdf5

# {100} plate lattice with holes united with octet struts: geometry and printability report only
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family plate_sc --plate_hole 0.45 \
         --lattice_union octet --size 64 --cells_per_edge 1 --relative_density 0.3 \
         --lattice_cell_mm 15 --output plates.hdf5

# 3D honeycomb: Kelvin foam (truncated octahedra) with a window in every face
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family foam_kelvin --foam_mode windows \
         --foam_frame 0.25 --size 64 --cells_per_edge 1 --relative_density 0.3 --lattice_cell_mm 15 \
         --output kelvin.hdf5

# Grown mycelium: bracket-fungus tissue, straight skeletal hyphae tied by binding hyphae
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family mycelium --mycelium_mode polypore \
         --seed 3 --size 128 --cells_per_edge 1 --relative_density 0.2 --lattice_cell_mm 12 \
         --output polypore.hdf5

# {100} plates made tetragonal: plates normal to Z thinner, the others thicker (E_z / E_x about 1.17)
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family plate_sc --lattice_metric_z 1.5 \
         --remove_islands --size 64 --cells_per_edge 1 --relative_density 0.35 --lattice_cell_mm 14 \
         --material_iso 2.0,0.38 --run_stress_calc --solver fft --stress_mode stiffness \
         --fft_discretization rotated --no_fields --output plate_tetragonal.hdf5

# GUI: Neural tab, generate the cell of seed 12345 for the form's targets and solve it
MatViz3D --neural 12345 --neural_compare
```

> **Note:** in headless mode the structure is written to `--output` together with the stress results; use `--stress_mode stiffness` for the cheapest run that still stores the voxel grid.

<details>
<summary>Full list of options (<code>MatViz3D --help</code>, machine-readable: <code>--help-json</code>)</summary>

| Option | Description |
|---|---|
| **Execution** | |
| `--nogui` | Headless batch mode (requires `--autostart`) |
| `--autostart` | Start generation automatically |
| `--animate` | Grow the structure iteration by iteration |
| `--nologo` | Suppress the ASCII banner |
| `--np <n>` | Number of OpenMP threads (default: physical cores) |
| `--seed <n>` | RNG seed (default: current time) |
| `--output <file>` | Output HDF5 file (default `current_ls.hdf5`) |
| `--help`, `--version`, `--help-json` | Help, version, JSON schema of the CLI |
| `--browse <path>` | GUI: open the Dataset tab on a dataset folder, its `manifest.csv` or one cell file |
| `--select <targets>` | GUI, with `--browse`: open the Selector tab and search for these targets, e.g. `E=150,nu=0.3,mat_e=2.0` (moduli in MPa) |
| `--neural <seed>` | GUI: open the Neural tab and generate the cell of this seed (0 = a new seed) |
| `--neural_compare` | GUI, with `--neural`: solve the generated cell and list the obtained properties next to the asked ones |
| **Grid & nucleation** | |
| `--size <n>` | Cube edge in voxels |
| `--points <n>` | Number of nuclei / grains |
| `--concentration <%>` | Nuclei density in % of the volume (overrides `--points`) |
| `--algorithm <name>` | `Voronoi`, `Polycrystall`, `Probability`, `Composite`, `DLCA`, `Lattice` (aliases: `Moore`, `Neumann`, `Radial`, `Probability Circle`, `Probability Ellipse`) |
| `--periodic` | Periodic boundary conditions |
| `--neighborhood <stencil>` | Polycrystall stencil: `Moore`, `Neumann`, `Radial` |
| `--thin-layer`, `--layer-direction <±X\|±Y\|±Z>` | Thin-film mode: all nuclei on one face |
| **Voronoi** | |
| `--minkowski_p <p>` | Minkowski exponent (1 Manhattan, 2 Euclidean, large → Chebyshev) |
| `--voronoi_metric_preset <name>` | `Sphere (Circle)`, `Prolate (Needle)`, `Oblate (Disc)`, `Triaxial Ellipsoid`, `Superellipsoid (Cube)`, `Columnar (Z-axis)`, `Columnar (X-axis)`, `Rolled (Orthotropic)`, `Sheared (45 deg XY)`, `Custom` |
| `--voronoi_metric <mxx,myy,mzz[,mxy,myz,mxz]>`, `--voronoi_mxx` … `--voronoi_mxz` | Metric tensor components |
| **Probability** | |
| `--prob_preset <name>` | Kernel shape preset (same names as above) |
| `--prob_matrix_mode <volume\|surface>` | Kernel construction: volume sampling / surface flux |
| `--halfaxis_a/b/c <v>` | Kernel half-axes |
| `--orientation_angle_a/b/c <deg>` | Kernel rotation about X / Y / Z |
| `--ellipse_order <p>` | Superellipsoid exponent |
| `--stefan_number <v>` | Stefan (cooling) number |
| `--wave_generation`, `--initial_nuclei <n>`, `--wave_peak_fraction <0..1>`, `--wave_end_fraction <0..1>` | Continuous wave nucleation |
| `--grain_smooth <0..10>` | Cleanup after growth, also for Polycrystall (default 0 = off): N majority passes (3×3×3) over the grain boundaries, then only the largest connected part of every grain. The solver, CSV, HDF5 and 3D view all get the cleaned cube. Small grains may disappear; ids are not renumbered, so `geometry/numGrains` is the number of grains and `numPoints` the number of seeds. |
| **Composite** | |
| `--composite_dim <1d\|2d\|3d>`, `--composite_packing <square\|hexagonal>` | Fibre families and lattice |
| `--fiber_volume_fraction <0..1>`, `--fibers_per_row <n>` | Target V<sub>f</sub> and lattice density |
| `--fiber_aspect_ratio <a/b>`, `--fiber_angle_scatter <deg>`, `--fiber_center_jitter <0..1>`, `--fiber_allow_overlap` | Imperfections |
| `--matrix_material <name>`, `--fiber_material <name>` | The two constituents |
| **Lattice** | |
| `--lattice_family <name>` | Cell family (54): TPMS `gyroid_sheet` … `iwp_skeletal`; struts `simple_cubic`, `bcc`, `fcc`, `octet`; plates `plate_sc`, `plate_bcc`, `plate_fcc` and their unions up to `plate_sc_bcc_fcc`; primitives `spheres_sc/bcc/fcc`, `cylinders_axes`; honeycombs `honeycomb`, `reentrant`; random `spinodoid`, `fourier_sheet/skeletal`, `noise_sheet/skeletal`, `cubic_assembly`; foams (3D honeycombs) `foam_kelvin`, `foam_rhombic`, `foam_weaire_phelan`, `foam_random`; grown fungal `mycelium`; surfaces `neovius_sheet`, `fischer_koch_sheet`, `lidinoid_sheet`; forms `glass_sponge`, `chiral_twist`, `woven`, `bouligand`, `diamond_ball_stick`, `reentrant_3d`, `radiolarian`, `trabecular_bone`, `wood`, `cuttlebone`, `turing`, `hierarchical_gyroid`; wall-dominated cubic cells `perf_plates`, `tube_lattice`, `box_shell` |
| `--cells_per_edge <n>`, `--relative_density <0..1>`, `--lattice_cell_mm <mm>` | Cells per cube edge, target solid fraction, physical cell size |
| `--lattice_grading <g>`, `--lattice_jitter <j>`, `--orientation_angle_a/b/c <deg>` | Thickness gradient along Z, seeded thickness jitter, lattice rotation (breaks periodicity) |
| `--lattice_uniform_wall` | Sheets of uniform thickness (\|f\| / \|∇f\|) |
| `--spinodoid_theta_x/y/z <deg>` | Spinodoid cone half-angles (0 = closed, 5..90) |
| `--fourier_terms <n>`, `--fourier_kmin/kmax <k>`, `--fourier_decay <p>`, `--fourier_symmetry <none\|cubic>`, `--fourier_file <path>` | Fourier-series draw, full cubic symmetry, waves read from a file |
| `--noise_smooth <frac>` | Smoothed noise: blur width as a fraction of the cube edge |
| `--plate_hole <d>` | Plate lattices: hole diameter through the panel centres, cell edges |
| `--lattice_union <family>`, `--lattice_subtract <family>`, `--lattice_subtract_size <s>`, `--lattice_smooth <sigma>` | Union with a second family, carve-out of a third, smoothing of the field (fillets) |
| `--honeycomb_angle <deg>`, `--honeycomb_rib <ratio>` | Honeycomb wall angle (< 0 auxetic) and rib / wall length |
| `--assembly_struts/plates/shells/holes <n>`, `--assembly_spread <s>`, `--assembly_file <path>` | Cubic assembly: members drawn in 1/48 of the cell, thickness spread, or members read from a file |
| `--foam_mode <walls\|windows\|edges>`, `--foam_frame <f>`, `--foam_bubbles <n>`, `--foam_file <path>` | Foams: closed cells, a window in every face (frame beyond the half wall, bubble sizes) or open cells; random-foam bubbles per cell, or sites read from a file |
| `--mycelium_mode <substrate\|polypore\|mat\|layered>`, `--mycelium_length`, `--mycelium_spores`, `--mycelium_unit`, `--mycelium_angle`, `--mycelium_wiggle`, `--mycelium_fuse`, `--mycelium_taper`, `--mycelium_binding`, `--mycelium_align`, `--mycelium_anchors`, `--mycelium_poor`, `--mycelium_file <path>` | Mycelium: growth mode; hypha length per cell, spores, length per branch, branch angle, tip wiggle, fusion distance (0 = a tree), branch/parent thickness (cell edges where lengths); polypore binding share and lean of the skeletal hyphae to Z, mat anchor share, layered substrate at the faces; or the hyphae read from a file |
| `--form_a`, `--form_b`, `--form_c` | Bio-inspired / architected forms: three shape knobs 0..1 (default 0.5), e.g. glass sponge diagonal offset / thickness / horizontal bracing, radiolarian shell radius / pore size / spine thickness, bone cells / stretch along Z / plate share; the log and the Dataset Browser name them per form |
| `--lattice_metric_y <f>`, `--lattice_metric_z <f>` | Thickness metric along Y / Z (0.25..4, default 1): anisotropic struts, plates, cubic assemblies and uniform-wall sheets |
| **Printability** | |
| `--print_min_wall_mm <mm>`, `--print_max_overhang_deg <deg>` | Thinnest wall and steepest overhang (0.8 mm, 45°) |
| `--print_max_thin_fraction`, `--print_max_island_vox`, `--print_max_components`, `--print_max_unsupported_fraction` | Tolerances (0.02, 8 voxels, 1 body, 0.05) |
| `--print_min_directions <0..3>` | Independent directions in which the solid must join its periodic neighbours (default 3; a slab joins in 2, a rod in 1; 0 = no check) |
| `--require_printable` | Headless: exit with code 3 before the stress solve when the cell fails |
| `--remove_islands` | Turn every floating island (any size) into void before the check and the solve |
| **Material & texture** | |
| `--material <name>` | Material from the database (Cu, Fe, Al, W, PETG, PLA, …) |
| `--material_iso <E,nu>`, `--material_ti <E,nu,r>` | Solid as numbers (GPa): isotropic, or transversely isotropic about Z with E<sub>z</sub> = r·E |
| `--texture <preset>` | `random`, `extrusion`, `rolling`, `recrystallization`, `shear`, `scattered_cube` |
| `--lattice <fcc\|bcc>`, `--scatter <deg>` | Lattice override and texture scatter |
| **Stress analysis** | |
| `--run_stress_calc` | Run the homogenization after generation |
| `--solver <fft\|ansys>` | Solver (default `ansys`) |
| `--stress_mode <stiffness\|single\|dataset>` | Mode (default `dataset`) |
| `--eps <exx,eyy,ezz,exy,eyz,exz>` | Prescribed strain for `single` |
| `--num_rnd_loads <n>` | Random loads for the Hill fit in `dataset` |
| `--fft_scheme <auto\|basic\|cg>`, `--fft_tol <tol>`, `--fft_max_iter <n>` | FFT scheme, tolerance (1e-5) and iteration cap (1000) |
| `--fft_discretization <continuous\|rotated>` | Green operator: Moulinec–Suquet, or Willot's rotated scheme (robust for pores) |
| `--fft_void_eta <eta>` | Void stiffness as a fraction of the solid C11 (default 1e-4) |
| `--no_fields` | Do not store per-voxel fields (≈ 40 MB → 1 MB at 64³) |
| `--working_directory <dir>` | ANSYS working directory |

</details>

#### Recording a GIF

In the toolbar, open the arrow next to GIF to choose the mode, resolution, frame limit, playback rate, camera rotation and looping. Click **Custom** to enter a value. The settings persist between sessions. Click the GIF icon to arm the next **START**. That run uses the selected recording mode independently of the live animation toggle. After generation, choose the output file. The save dialog shows the playback duration.

```bash
MatViz3D --nogui --autostart --algorithm Polycrystall --size 64 --points 30 --seed 42 \
         --fft_gpu 0 --gif growth.gif --gif_frames 0 --gif_fps 15
```

- `--gif_mode generation` (default) records the initial grid and completed iterations of Polycrystall, Probability and DLCA. Voronoi, Composite, Lattice and unknown plugins expose only the initial and final grids to this mode. The recorder never infers changes inside a step.
- `--gif_mode animation` or `--animate` records the algorithm's demonstration. This can include a simulated reveal. Conflicting CLI modes are rejected.
- `--gif_mode turntable` rotates the final grid. A positive frame limit sets the number of views. Zero gives one view of the single final state. In the other modes `--gif_rotate` moves the camera over the selected states.

`--gif_frames` limits playback to 2–10000 frames (default 60). Zero includes every retained state. The recorder samples by original iteration number and keeps both endpoints. When the 1 GiB journal fills, it warns and increases the capture interval. No missing states are synthesized.

`--gif_fps` sets playback speed only (1–100, default 15). Each selected state gets one interval, including unchanged steps. Identical consecutive images share their combined delay, rounded cumulatively to 10 ms. The example records 32 states in 2.13 s. OpenGL is required. Use `--gif_size` for the square side in pixels (default 720) and `--gif_loop 0` to play once.

#### Python

```python
from pymv3d import MatViz3DLauncher, GenParams, StressParams, MatViz3DResult

mv = MatViz3DLauncher("/path/to/MatViz3D")
mv.run(GenParams(size=40, points=60, algorithm="Voronoi", material="Cu"),
       StressParams(run=True, solver="fft", mode="stiffness"), output="run.hdf5")

r = MatViz3DResult("run.hdf5")
voxels = r.voxels(0)        # (40, 40, 40) grain ids
C = r.stiffness(0)          # (6, 6) effective stiffness
```

### Publications

If you use MatViz3D in your research, please cite:

<!-- TODO: уточнити сторінки / DOI після публікації матеріалів ICoRSE 2026 -->

- Hritskova, V., Vodka, O., Shapovalova, M., Semenenko, O., Chang, L., Hartmaier, A., Shoghi, R. *Data-Driven Characterization of Probabilistic Yield Surfaces in Polycrystalline Materials via Adaptive Stress-Space Sampling*. ICoRSE (2026).
- Hritskova, V., et al. *Software development for modeling microstructures of polycrystalline materials by cellular automata*. Proc. IEEE KhPIWeek, pp. 1–6 (2024).
- Hritskova, V., et al. *Sensitivity analysis of parameters used to generate material microstructures by cellular automata*. LNNS 1473, pp. 118–129 (2025).
- Vodka, O., et al. *MatViz3D Synthetic 3D Microstructure Dataset of Single Crystal FCC Copper*. Zenodo (2026). doi:[10.5281/zenodo.17865073](https://doi.org/10.5281/zenodo.17865073)

### Authors

Department of Applied Mathematics / Mechanical Engineering, National Technical University "Kharkiv Polytechnic Institute"

<!-- TODO: звірити список і ролі з поточним складом команди -->

🗲 Oleksii Vodka ([a-vodka](https://github.com/a-vodka)) — supervisor, development \
🗲 Valeriia Hritskova ([Val2004H](https://github.com/Val2004H)) — development \
🗲 Oleh Semenenko ([HappyNext](https://github.com/HappyNext)) — development \
🗲 Nikita Mityasov ([Nekit2003](https://github.com/Nekit2003)) — development \
🗲 Mariia Shapovalova — research \
🗲 Anastasiіa Korzh, Hanna Khominich — testing \
🗲 Kateryna Skrynnyk ([Skvirell](https://github.com/Skvirell)), Violetta Katsylo — UX/UI design \
🗲 Yuliia Chepela — 3D technologies

### License

<!-- TODO: додати файл LICENSE у репозиторій -->

MIT License.

___

## Українська версія

<p align="center">
  <img src="img/README/matviz3d_window.gif" alt="Головне вікно MatViz3D: ріст зерен клітинним автоматом у 3D-в'юпорті" width="900">
</p>

**MatViz3D** — це десктопний застосунок для генерації, візуалізації та аналізу тривимірних представницьких об'ємних елементів (RVE) полікристалічних і композитних матеріалів. Мікроструктури будуються на вокселній сітці клітинними автоматами, тесселяцією Вороного та спорідненими алгоритмами росту, після чого статистично характеризуються, отримують кристалографічну текстуру й матеріал із вбудованої бази даних і передаються до мікромеханічного розв'язувача (вбудований FFT або ANSYS) для отримання ефективної жорсткості, полів напружень і деформацій та поверхні текучості Хілла.

Згенеровані RVE та набори даних використовуються як вхідні дані для побудови ймовірнісних поверхонь текучості полікристалічних матеріалів (див. [Публікації](#публікації)).

> 📖 У цьому README перелічено лише **що вміє MatViz3D**. Опис параметрів, деталі алгоритмів, формати файлів та покрокові інструкції — у **[GitHub Wiki](https://github.com/MME-NTU-KhPI/MatViz3D/wiki)**.

### Основні можливості

#### Генерація мікроструктур

Шість алгоритмів генерації на вокселній сітці; для всіх доступні періодична комірка, призначення матеріалу й текстури та покрокова анімація росту:

<details>
<summary><b>Polycrystall</b> — ріст зерен клітинним автоматом (околиця Мура / фон Неймана / радіальна)</summary>

Зерна ростуть із випадкових зародків за правилами клітинного автомата з вибором околиці: **Мура** (26 сусідів — спільні грані, ребра та вершини), **фон Неймана** (6 сусідів — лише грані) або **радіальна** (18 сусідів — грані та ребра). Тип околиці визначає форму зерен (від кубоподібних до майже рівновісних із гладкими межами). Додатково: періодичні граничні умови та режим **тонкої плівки**, коли всі зародки розміщуються на одній грані й зерна проростають крізь куб стовпчастою плівкою (`--thin-layer`, `--layer-direction`). Ріст розпаралелено через OpenMP.

| Мура (26) | фон Неймана (6) | Радіальна (18) | Тонка плівка |
|:---:|:---:|:---:|:---:|
| <img src="img/README/preview_moore.png" width="180"> | <img src="img/README/preview_neumann.png" width="180"> | <img src="img/README/preview_radial.png" width="180"> | <img src="img/README/preview_thin_film.png" width="180"> |

</details>
<details>
<summary><b>Voronoi</b> — тесселяція за метрикою Мінковського та 3D метричним тензором</summary>

Кожен воксель відноситься до найближчого зародка за узагальненою метрикою Мінковського *L<sub>p</sub>* (*p* = 1 — октаедричні, 2 — евклідові, великі *p* — кубоподібні зерна) та 3D рімановим метричним тензором **M**. Діагональний тензор розтягує зерна вздовж осей (прокатані, стовпчасті структури), позадіагональні компоненти повертають осі видовження. Пресети: *Sphere*, *Prolate (Needle)*, *Oblate (Disc)*, *Triaxial Ellipsoid*, *Superellipsoid (Cube)*, *Columnar (Z / X)*, *Rolled (Orthotropic)*, *Sheared (45° XY)*, *Custom*. Тесселяція точна й одномоментна; анімація розкриває її смугами відстані.

| Евклідова, *p* = 2 | Пресет Columnar (Z-axis) |
|:---:|:---:|
| <img src="img/README/preview_voronoi.png" width="180"> | <img src="img/README/preview_voronoi_columnar.png" width="180"> |

</details>
<details>
<summary><b>Probability</b> — стохастичний автомат з анізотропними суперелiпсоїдальними ядрами</summary>

Імовірність заповнення кожного з 26 сусідів виводиться із суперелiпсоїда |x/a|<sup>p</sup> + |y/b|<sup>p</sup> + |z/c|<sup>p</sup> ≤ 1 з півосями *a*, *b*, *c*, степенем *p* і трьома кутами Ейлера, що дає текстуровані, видовжені або сплощені зерна. Пресети форми (*Sphere*, *Prolate*, *Oblate*, *Triaxial*, *Superellipsoid*, *Custom*), два способи побудови ядра (*Volume Sampling* / *Surface Flux*), термодинамічне **число Стефана**, що обмежує швидкість росту (охолодження), та **неперервна хвильова нуклеація** — нові зародки з'являються в міру зростання частки твердої фази (початкові зародки, частки піку та завершення). Для заданого seed результат відтворюється біт у біт незалежно від кількості потоків.

| Пресет Prolate (Needle) | Хвильова нуклеація |
|:---:|:---:|
| <img src="img/README/preview_probability_needle.png" width="180"> | <img src="img/README/preview_probability_wave.png" width="180"> |

</details>
<details>
<summary><b>Composite</b> — RVE волокнистого композита</summary>

Одна, дві або три ортогональні сім'ї неперервних еліптичних волокон (1D вздовж Z, 2D вздовж X і Y, 3D вздовж X, Y, Z) на квадратній або гексагональній ґратці. Радіус волокон підбирається бісекцією так, щоб точно вийти на **задану об'ємну частку**; недосконалості — зміщення центрів, співвідношення півосей перерізу, розкид кутів у площині, дозвіл на перекриття. Матриця й волокна — два різні матеріали з бази (наприклад епоксид / вуглецеве волокно, епоксид / E-скло); обидва розв'язувачі використовують повну анізотропну (трансверсально-ізотропну) жорсткість волокна, повернуту у вісь кожного волокна.

<img src="img/README/preview_composite.png" width="180">

</details>
<details>
<summary><b>DLCA</b> — агрегація кластерів, обмежена дифузією</summary>

Частинки виконують випадкові блукання і злипаються при контакті, утворюючи фрактальні дендритоподібні агрегати — основу для пористих і каркасних структур.

<img src="img/README/preview_dlca.png" width="180">

</details>
<details>
<summary><b>Lattice</b> — періодичний RVE комірчастого метаматеріалу (TPMS, стрижні, пластини, стільники, спінодоїди, ряди Фур'є, згладжений шум, випадкові кубічні збірки, піни, вирощений міцелій)</summary>

Одна тверда фаза плюс пустота, викладена з елементарних комірок обраного сімейства: поверхні рівня TPMS (гіроїд, Schwarz P, Schwarz D, IWP) як **листові** або **каркасні** тіла, **стрижневі** ґратки (проста кубічна, BCC, FCC, октет), **шестикутні** та **увігнуті (ауксетичні) стільники**, витягнуті вздовж Z (кут стінки й відношення ребра до стінки регулюються), **спінодоїдні** випадкові поля, періодичні в кубі (ізотропні або обмежені конусами навколо осей для стовпчастих і шаруватих структур), відкрите сімейство **рядів Фур'є**, геометрія якого — вектор амплітуд і фаз хвиль, випадковий за seed або зчитаний з файлу (за бажанням із повною **кубічною симетрією**), **згладжений шум** (розмитий гауссом білий шум) як найвипадковіший друкований варіант, **кубічні збірки** — випадкові стрижні, пластини й сферичні оболонки з вікнами, повторені всіма 48 симетріями куба, тобто вільні форми на кшталт результатів топологічної оптимізації, — і **пластинчасті ґратки** на площинах {100}, {110} і {111}, окремо або разом, з круглими отворами в центрах стінок. Будь-які два сімейства можна **об'єднати** (`lattice_union`, наприклад пластини + стрижні октету), третє — **вирізати** (`lattice_subtract` зі своїм розміром: сфери у вузлах SC/BCC/FCC або циліндри вздовж осей дають вікна й канали), а поле — **згладити** перед пошуком рівня (`lattice_smooth`), що скруглює кути й стики, як галтелі. **Відносна густина є входом**: рівень, що її дає, зчитується з відсортованого поля, а досягнута густина та оцінена товщина стінки/стрижня (у вокселях) повідомляються й записуються в метадані HDF5. Кожна комірка проходить **перевірку друкованості** (плаваючі острівці, більше одного окремого тіла, стінки тонші за мінімум, нависання для найкращого з шести напрямів друку, закриті пори); вердикт і показники пишуться в ті самі метадані, а `--require_printable` зупиняє безвіконний запуск до розрахунку напружень, якщо комірка не проходить. Опційно — градієнт товщини вздовж Z, випадкове збурення товщини (розкид друку) та поворот ґратки. Базовий матеріал береться з бази (`PETG`, `PLA` або будь-який інший рядок) або, для наборів даних, задається числами: `--material_iso E,nu` (ізотропний) чи `--material_ti E,nu,r` (трансверсально-ізотропний відносно осі друку Z, E<sub>z</sub> = r·E); пустота — зерно з id 0, яке FFT-розв'язувач трактує як м'яку фазу. `lattice_cell_mm` задає фізичний розмір комірки, у якому працює перевірка друкованості. Хвилі, що задають спінодоїд, ряди Фур'є й TPMS, записуються в `geometry/lattice_wave_terms` (kx ky kz амплітуда фаза для кожної хвилі) — це вектор геометрії для мережі «властивості → геометрія». Вирощений **міцелій** грибів (`mycelium`) — біоінспіроване сімейство: гіфи живляться субстратом, галузяться, зростаються з гіфами, до яких підходять близько, і тоншають з кожним порядком гілки (`--mycelium_mode substrate`), або утворюють тканину трутовика зі скелетних і зв'язувальних гіф (`polypore`), два шари, з'єднані вертикальними якорями (`mat`), чи колонію, градієнтну вздовж Z через субстрат (`layered`); гіфи записуються в `geometry/lattice_mycelium_segments`, а `--mycelium_file` зчитує їх назад. Ще три мінімальні поверхні є як листові (**Неовіуса**, **Фішера–Коха S**, **лідиноїд**, з точних розкладів у ряд Фур'є), а також дванадцять **біоінспірованих та архітектурних форм**, кожну з яких задають три параметри `--form_a/b/c` від 0 до 1 зі своїм змістом для кожної форми: в'язана квадратна сітка **скляної губки** *Euplectella*, **хіральна** комірка (кільця на гранях і стрижні між ними; під стисканням вона закручується), **тканина** з ниток, гелікоїдна фанера **Булиганда** з клешні рака-богомола, **алмаз** «кулька-стрижень», **увігнута 3D** (ауксетична) ферма, скелет **радіолярії** (перфоровані вкладені оболонки й голки), **губчаста кістка** (стрижні й пластини Вороного, витягнуті вздовж Z), **деревина** хвойних (трахеїди з порами й річне кільце), **кістка каракатиці** (перегородки, з'єднані стінками, що до стелі стають хвилястими), **візерунок Тюрінга**, вирощений реакцією–дифузією Грея–Скотта, та **ієрархічний гіроїд**, стінки якого — дрібніший гіроїд. Усього п'ятдесят одне сімейство; `MatViz3D --help` перелічує їхні ключі. `--remove_islands` перетворює кожен плаваючий острівець на пустоту ще до перевірки друкованості й розрахунку, а `--lattice_metric_y/z` потоншує або потовщує елементи вздовж Y і Z: неперервне керування анізотропією для стрижневих і пластинчастих ґраток, кубічних збірок і листів рівної товщини (метрика 1 залишає кожну комірку незмінною біт у біт).

</details>

Старі назви (`Moore`, `Neumann`, `Radial`, `Probability Circle`, `Probability Ellipse`) і далі приймаються в командному рядку як синоніми.

#### Візуалізація та аналіз

- **3D-в'юпорт** (OpenGL): обертання, масштабування, ізометричні/диметричні ракурси, «розібраний» куб, тріада осей, легенда зерен, анімація росту з регульованою швидкістю; відображення розрахованих полів на деформованій формі з кольоровою легендою.
- **Статистика зерен**: гістограми та описові статистики 3D-властивостей зерен (об'єм, площа поверхні, радіус еквівалентної сфери, моменти інерції…) і 2D-перерізів; після розрахунку напружень — розподіли деформованого стану (повні вокселні поля або середні по зернах, оцінка густини ядром). Експорт у PNG / SVG / CSV.
- **Редактор кристалографічної текстури**: пресети `random`, `extrusion`, `rolling`, `recrystallization`, `shear`, `scattered_cube` для ґраток FCC і BCC з регульованим розсіюванням; стандартні компоненти Cube {001}<100>, Goss {110}<001>, Copper {112}<11-1>, Brass {110}<112>, S {123}<634> та аксіальні текстури; перетворення між індексами Міллера, кутами Бунге та кутами повороту ANSYS; перерізи ODF.
- **База даних матеріалів** (SQLite, редагується в застосунку): ~40 матеріалів з повною матрицею пружності з 21 константи (c11…c66) і типом ґратки — кубічні метали (Cu, Fe, Al, W, Ni…), ГЩП-метали, напівпровідники, кераміка складники композитів (Epoxy, E-glass, Al2O3, SiC, C-fiber) і пластики для друку (PETG, PLA).
- **Аналіз напружень RVE** двома взаємозамінними розв'язувачами, що пишуть однакову схему HDF5:
  - **FFT** — вбудована спектральна гомогенізація без стороннього ПЗ, з живим графіком збіжності. Дві схеми: базова нерухома точка Мулінека–Сюке та схема спряжених градієнтів (Гальоркіна), кількість ітерацій якої росте як корінь із контрасту фаз, а не лінійно; `auto` обирає CG для пористих або висококонтрастних комірок (ґратки, пустота) і базову схему в інших випадках (`--fft_scheme`, `--fft_tol`, `--fft_max_iter`). Повернута дискретизація Віллота (`--fft_discretization rotated`) збігається для справжніх пор і менше занижує жорсткість тонких стінок; жорсткість пустоти регулюється (`--fft_void_eta`). Кожен розрахунок жорсткості також повідомляє частку енергії деформації, яку несе матеріал (тут видно, коли комірку «підпирає» м'яка пустота), індекс концентрації деформацій (чутливості) і тензор чутливості 36×36, що дає зміну жорсткості комірки в першому наближенні для будь-якої зміни закону матеріалу;
  - **ANSYS** — автоматичний експорт вокселної геометрії в елементи SOLID185, генерація APDL та зчитування результатів.

  Режими: `stiffness` (6 розв'язків для одиничних деформацій → ефективні матриці податливості **S**, жорсткості **C**, матриця Пуассона й технічні модулі), `single` (один заданий макроскопічний тензор деформацій) та `dataset` (калібрування критерію Хілла на випадкових навантаженнях, далі сотні випадків навантаження на еліпсоїді Хілла з повними повоксельними полями напружень і деформацій). Результати: **поверхня пружної анізотропії** (напрямний модуль Юнга, коефіцієнт Зенера, об'ємний модуль), **тензорні гліфи та гіперлінії струму** полів на перерізах, поля Мізеса на деформованій формі.
- **Браузер набору даних** (вкладка **Dataset** панелі Data, **File → Dataset browser** або `MatViz3D --browse <тека>`): відкриває теку набору даних, записану оркестратором (`manifest.csv` + `cells/*.hdf5`), фільтрує рядки за групою, статусом чи номером, гортає їх і показує всі параметри вибраної комірки — геометрію для її сімейства, закон матеріалу, звіт друкованості, ефективні модулі, індекс чутливості, — а саму комірку виводить у 3D-в'юпорт; матриця жорсткості показується сіткою 6×6 в одних одиницях, а кнопка **Open as matrix…** відкриває її (C або S) у редакторі матриць.
- **Підбір комірок за властивостями** (вкладка **Selector**): на вході цільові E / G / ν (одне значення для всіх напрямків або по осях), відношення анізотропії (E z/E x, E max/E min, коефіцієнт Зенера, A<sup>U</sup>…), матеріал друку, діапазон густини та сімейство, на виході найближчі прийняті комірки відкритого набору даних; кожна комірка переводиться на матеріал користувача (E масштабує C точно, крок за ν і анізотропією йде через тензор чутливості комірки).
- **Генерація нейромережею** (вкладка **Neural**): латентна дифузійна модель (автоенкодер 64³ ↔ код 16³ × 4 і 3D U-Net), навчена на наборі даних Lattice, будує комірку з чистого шуму під задані властивості й матеріал друку; її виконує власний C++ код програми без ML-бібліотек, далі йдуть перевірка друкованості й видалення відірваних шматків. **Solve and compare** розраховує згенеровану комірку з налаштуваннями набору даних (на GPU через PyTorch, якщо його встановлено, інакше на CPU) і показує отримані властивості поруч із запитаними, а предиктор властивостей дає оцінку ще до розрахунку. **Перевірка запиту** заздалегідь позначає цілі, які виключає фізика (межі Фойгта та Хашина–Штрікмана, спільна межа для E і G, узгодженість чисел). Ваги моделі не зберігаються в git: див. [`tools/neural/README.md`](tools/neural/README.md).
- **Переглядач HDF5-проєктів**: відкриття збережених наборів даних, перегляд кроків навантаження на часовій шкалі, параметри генератора, ефективна жорсткість, прикладене навантаження і статистика деформованого стану — без повторного розрахунку.
- **Експорт**: PNG (з автообрізанням, 300 DPI, картками легенди), справжній векторний SVG, буфер обміну, CSV (воксели, статистики, кроки навантаження), VRML, HDF5.

#### Автоматизація

- **Командний рядок / headless-режим** (`--nogui --autostart`) для пакетної генерації та побудови наборів даних на кластері; `--help-json` виводить повну схему опцій, алгоритми, матеріали та готові рецепти у JSON для скриптів і AI-агентів.
- **Python-пакет [`pymv3d`](https://github.com/MME-NTU-KhPI/matviz3d-py)** — тонкий запускач + читач HDF5 у NumPy (воксели, орієнтації, тензори S/C/P, повоксельні поля напружень і деформацій, макровідгук).
- **Оркестратор набору даних** [`tools/dataset/make_dataset.py`](tools/dataset/README.md) — будує набори даних із комірок Lattice: вибірка Соболя за сімействами й законом матеріалу, фільтр друкованості, адаптивна сітка (64³ або 128³ за товщиною стінки), адаптивна жорсткість пустоти, таблиці Parquet і картка набору.
- **Паралельні обчислення** з OpenMP, кількість потоків визначається автоматично за числом фізичних ядер.

### Приклади

Ріст мікроструктур різними алгоритмами, записаний з 3D-в'юпорту (`--animate`):

| <img src="img/README/algo_moore.gif" alt="Polycrystall, Мура" width="385"> | <img src="img/README/algo_neumann.gif" alt="Polycrystall, фон Неймана" width="385"> |
|:---:|:---:|
| Polycrystall — Мура (26) | Polycrystall — фон Неймана (6) |

| <img src="img/README/algo_radial.gif" alt="Polycrystall, радіальна" width="385"> | <img src="img/README/algo_thin_film.gif" alt="Тонка плівка" width="385"> |
|:---:|:---:|
| Polycrystall — радіальна (18) | Polycrystall — режим тонкої плівки (`--thin-layer`) |

| <img src="img/README/algo_voronoi.gif" alt="Voronoi" width="385"> | <img src="img/README/algo_voronoi_columnar.gif" alt="Voronoi стовпчаста" width="385"> |
|:---:|:---:|
| Voronoi, евклідова метрика | Voronoi, метричний пресет *Columnar (Z-axis)* |

| <img src="img/README/algo_probability_needle.gif" alt="Probability needle" width="385"> | <img src="img/README/algo_probability_wave.gif" alt="Probability хвильова нуклеація" width="385"> |
|:---:|:---:|
| Probability — ядро *Prolate (Needle)* | Probability — хвильова нуклеація |

| <img src="img/README/algo_composite.gif" alt="Composite" width="385"> | <img src="img/README/algo_dlca.gif" alt="DLCA" width="385"> |
|:---:|:---:|
| Composite — 2D гексагональне укладання волокон, V<sub>f</sub> = 0.4 | DLCA — агрегація кластерів |

<!-- TODO (знімки інших вікон, додати коли будуть готові):
| <img src="img/README/screenshot_statistics.png" width="385"> | <img src="img/README/screenshot_texture.png" width="385"> |
| Статистика зерен | Редактор кристалографічної текстури |
| <img src="img/README/screenshot_stress.png" width="385"> | <img src="img/README/screenshot_anisotropy.png" width="385"> |
| Аналіз напружень | Поверхня пружної анізотропії |
| <img src="img/README/screenshot_materials.png" width="385"> | <img src="img/README/screenshot_hdf5.png" width="385"> |
| База даних матеріалів | Переглядач HDF5-проєктів |
-->

### Встановлення

#### Готові збірки

Завантажте інсталятор або пакет для вашої платформи зі сторінки [Releases](https://github.com/MME-NTU-KhPI/MatViz3D/releases):

| Платформа | Файл |
|---|---|
| Windows | `MatViz3D-Setup.exe` |
| Linux (Debian/Ubuntu) | `matviz3d_*.deb` |
| Linux (Fedora/RHEL) | `matviz3d-*.rpm` |

Для розв'язувача ANSYS додатково потрібен ліцензований ANSYS Mechanical APDL, доступний через `PATH`; FFT-розв'язувач не має зовнішніх залежностей.

#### Збірка з вихідних кодів

Вимоги:

- **Qt 6.6.3** або новіша (розробка ведеться на 6.8; модулі `quick`, `quickcontrols2`, `sql`, `printsupport`, `opengl`, `widgets`, `openglwidgets`, `quickwidgets`, `concurrent`, `qt5compat`)
- Компілятор C++17 з підтримкою **OpenMP** (GCC / MinGW / Clang)
- Бібліотека **HDF5** (визначається автоматично у `MatViz3D.pro`: `C:\Program Files\HDF_Group\HDF5\<version>` на Windows, `/usr/include/hdf5/serial` на Linux)
- OpenGL

```bash
# Залежності (Ubuntu)
sudo apt-get install build-essential libgl1-mesa-dev libglu1-mesa-dev \
                     mesa-common-dev libhdf5-dev

git clone https://github.com/MME-NTU-KhPI/MatViz3D.git
cd MatViz3D
qmake6 MatViz3D.pro CONFIG+=release
make -j$(nproc)
```

```bat
:: Windows (MinGW з інсталятора Qt)
C:\Qt\6.8.1\mingw_64\bin\qtenv2.bat
qmake MatViz3D.pro CONFIG+=release
mingw32-make -j4
```

<!-- TODO: перевірити та вказати гілку за замовчуванням (зараз збірка йде з qml-development) -->

### Використання

#### Графічний інтерфейс

1. Запустіть застосунок.
2. Задайте розмір куба та кількість зародків (або їх концентрацію у % об'єму).
3. Оберіть алгоритм генерації — панель параметрів підлаштовується під нього (околиця, метричний пресет, форма ядра, укладання волокон…).
4. Натисніть **START** і спостерігайте за ростом у 3D-в'юпорті (анімацію та її швидкість вмикають на панелі інструментів).
5. Обертайте, масштабуйте, ріжте та «розбирайте» куб; відкрийте **Statistics** для гістограм властивостей зерен.
6. За потреби задайте текстуру (**Window → Texture**) і матеріал (**Window → Materials**).
7. Запустіть **Window → Stress analysis**: оберіть FFT або ANSYS та режим (stiffness / single / dataset); перегляньте модулі, поверхню анізотропії та поля на деформованій формі.
8. Збережіть структуру або весь набір даних у HDF5 і відкрийте його пізніше у вікні **HDF5 project**; експортуйте зображення та CSV-таблиці.

#### Командний рядок

```bash
# Періодичний полікристал Вороного, 30³ вокселів, 50 зерен, мідь
MatViz3D --nogui --autostart --algorithm Voronoi --size 30 --points 50 --periodic \
         --material Cu --seed 42 --output voronoi.hdf5

# Клітинний автомат (Мура), режим тонкої плівки
MatViz3D --nogui --autostart --algorithm Polycrystall --neighborhood Moore --size 64 \
         --points 60 --thin-layer --layer-direction +Z --output film.hdf5

# Видовжені зерна: імовірнісний автомат з повернутим суперелiпсоїдальним ядром
MatViz3D --nogui --autostart --algorithm Probability --size 80 --concentration 0.05 \
         --halfaxis_a 3.0 --halfaxis_b 1.0 --halfaxis_c 1.0 --orientation_angle_c 30 \
         --stefan_number 100 --output elongated.hdf5

# 2D гексагональний композит вуглець/епоксид, 40 % волокон
MatViz3D --nogui --autostart --algorithm Composite --size 40 --composite_dim 2d \
         --composite_packing hexagonal --fiber_volume_fraction 0.4 \
         --matrix_material Epoxy --fiber_material C-fiber --output composite.hdf5

# Ефективна жорсткість (6 FFT-розв'язків) алюмінієвого полікристала з текстурою прокатки
MatViz3D --nogui --autostart --algorithm Voronoi --size 32 --points 60 --material Al \
         --texture rolling --scatter 11 \
         --run_stress_calc --solver fft --stress_mode stiffness --output stiffness.hdf5

# Повний набір даних: калібрування Хілла + 300 навантажень з повоксельними полями
MatViz3D --nogui --autostart --algorithm Polycrystall --size 32 --points 60 --material Cu \
         --run_stress_calc --solver fft --stress_mode dataset --num_rnd_loads 150 --output dataset.hdf5

# Комірка Lattice як рядок набору даних: одна листова комірка гіроїда 12 мм, матеріал числами,
# код виходу 3, якщо не друкується, дискретизація Віллота, лише жорсткість, без повоксельних полів
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family gyroid_sheet --size 64 \
         --cells_per_edge 1 --relative_density 0.3 --lattice_cell_mm 12 --material_iso 2.0,0.38 \
         --require_printable --no_fields --run_stress_calc --solver fft --stress_mode stiffness \
         --fft_discretization rotated --fft_tol 1e-5 --output cell.hdf5

# Пластини {100} з отворами, об'єднані зі стрижнями октету: лише геометрія і звіт друкованості
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family plate_sc --plate_hole 0.45 \
         --lattice_union octet --size 64 --cells_per_edge 1 --relative_density 0.3 \
         --lattice_cell_mm 15 --output plates.hdf5

# Об'ємні стільники: піна Кельвіна (зрізані октаедри) з вікном у кожній грані
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family foam_kelvin --foam_mode windows \
         --foam_frame 0.25 --size 64 --cells_per_edge 1 --relative_density 0.3 --lattice_cell_mm 15 \
         --output kelvin.hdf5

# Вирощений міцелій: тканина трутовика, прямі скелетні гіфи, зв'язані зв'язувальними
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family mycelium --mycelium_mode polypore \
         --seed 3 --size 128 --cells_per_edge 1 --relative_density 0.2 --lattice_cell_mm 12 \
         --output polypore.hdf5

# Пластини {100}, зроблені тетрагональними: пластини, перпендикулярні до Z, тонші, решта товща (E_z / E_x близько 1,17)
MatViz3D --nogui --autostart --algorithm Lattice --lattice_family plate_sc --lattice_metric_z 1.5 \
         --remove_islands --size 64 --cells_per_edge 1 --relative_density 0.35 --lattice_cell_mm 14 \
         --material_iso 2.0,0.38 --run_stress_calc --solver fft --stress_mode stiffness \
         --fft_discretization rotated --no_fields --output plate_tetragonal.hdf5

# GUI: вкладка Neural, згенерувати комірку з seed 12345 під цілі форми й розрахувати її
MatViz3D --neural 12345 --neural_compare
```

> **Примітка:** у headless-режимі структура записується у `--output` разом із результатами розрахунку напружень; найдешевший запуск, який зберігає вокселну сітку, — `--stress_mode stiffness`.

<details>
<summary>Повний перелік опцій (<code>MatViz3D --help</code>, машиночитаний варіант: <code>--help-json</code>)</summary>

| Опція | Опис |
|---|---|
| **Виконання** | |
| `--nogui` | Headless-режим без інтерфейсу (потребує `--autostart`) |
| `--autostart` | Автоматично запустити генерацію |
| `--animate` | Ростити структуру ітерація за ітерацією |
| `--nologo` | Не друкувати ASCII-банер |
| `--np <n>` | Кількість потоків OpenMP (за замовчуванням — фізичні ядра) |
| `--seed <n>` | Зерно генератора випадкових чисел (за замовчуванням — поточний час) |
| `--output <file>` | Вихідний HDF5-файл (за замовчуванням `current_ls.hdf5`) |
| `--help`, `--version`, `--help-json` | Довідка, версія, JSON-схема CLI |
| `--browse <path>` | GUI: відкрити вкладку Dataset на теці набору, її `manifest.csv` або одному файлі комірки |
| `--select <targets>` | GUI, разом із `--browse`: відкрити вкладку Selector і знайти комірки під ці цілі, наприклад `E=150,nu=0.3,mat_e=2.0` (модулі в МПа) |
| `--neural <seed>` | GUI: відкрити вкладку Neural і згенерувати комірку з цим seed (0 — новий seed) |
| `--neural_compare` | GUI, разом із `--neural`: розрахувати згенеровану комірку й показати отримані властивості поруч із запитаними |
| **Сітка та зародки** | |
| `--size <n>` | Розмір ребра куба у вокселях |
| `--points <n>` | Кількість зародків / зерен |
| `--concentration <%>` | Концентрація зародків у % об'єму (має пріоритет над `--points`) |
| `--algorithm <name>` | `Voronoi`, `Polycrystall`, `Probability`, `Composite`, `DLCA`, `Lattice` (синоніми: `Moore`, `Neumann`, `Radial`, `Probability Circle`, `Probability Ellipse`) |
| `--periodic` | Періодичні граничні умови |
| `--neighborhood <stencil>` | Околиця Polycrystall: `Moore`, `Neumann`, `Radial` |
| `--thin-layer`, `--layer-direction <±X\|±Y\|±Z>` | Режим тонкої плівки: усі зародки на одній грані |
| **Voronoi** | |
| `--minkowski_p <p>` | Показник Мінковського (1 — манхеттенська, 2 — евклідова, великий → Чебишова) |
| `--voronoi_metric_preset <name>` | `Sphere (Circle)`, `Prolate (Needle)`, `Oblate (Disc)`, `Triaxial Ellipsoid`, `Superellipsoid (Cube)`, `Columnar (Z-axis)`, `Columnar (X-axis)`, `Rolled (Orthotropic)`, `Sheared (45 deg XY)`, `Custom` |
| `--voronoi_metric <mxx,myy,mzz[,mxy,myz,mxz]>`, `--voronoi_mxx` … `--voronoi_mxz` | Компоненти метричного тензора |
| **Probability** | |
| `--prob_preset <name>` | Пресет форми ядра (ті самі назви, що вище) |
| `--prob_matrix_mode <volume\|surface>` | Побудова ядра: об'ємне семплювання / поверхневий потік |
| `--halfaxis_a/b/c <v>` | Півосі ядра |
| `--orientation_angle_a/b/c <deg>` | Повороти ядра навколо X / Y / Z |
| `--ellipse_order <p>` | Степінь суперелiпсоїда |
| `--stefan_number <v>` | Число Стефана (охолодження) |
| `--wave_generation`, `--initial_nuclei <n>`, `--wave_peak_fraction <0..1>`, `--wave_end_fraction <0..1>` | Неперервна хвильова нуклеація |
| `--grain_smooth <0..10>` | Очищення після росту, також для Polycrystall (за замовчуванням 0 = вимкнено): N проходів мажоритарного фільтра 3×3×3 по межах зерен, потім у кожного зерна лишається найбільша зв'язна частина. Розв'язувач, CSV, HDF5 і 3D-вигляд отримують очищений куб. Дрібні зерна можуть зникнути; номери не змінюються, тому кількість зерен – це `geometry/numGrains`, а `numPoints` – кількість зародків. |
| **Composite** | |
| `--composite_dim <1d\|2d\|3d>`, `--composite_packing <square\|hexagonal>` | Сім'ї волокон і ґратка |
| `--fiber_volume_fraction <0..1>`, `--fibers_per_row <n>` | Цільова V<sub>f</sub> і густота ґратки |
| `--fiber_aspect_ratio <a/b>`, `--fiber_angle_scatter <deg>`, `--fiber_center_jitter <0..1>`, `--fiber_allow_overlap` | Недосконалості |
| `--matrix_material <name>`, `--fiber_material <name>` | Два складники |
| **Lattice** | |
| `--lattice_family <name>` | Сімейство комірки (54): TPMS `gyroid_sheet` … `iwp_skeletal`; стрижні `simple_cubic`, `bcc`, `fcc`, `octet`; пластини `plate_sc`, `plate_bcc`, `plate_fcc` та їх поєднання до `plate_sc_bcc_fcc`; примітиви `spheres_sc/bcc/fcc`, `cylinders_axes`; стільники `honeycomb`, `reentrant`; випадкові `spinodoid`, `fourier_sheet/skeletal`, `noise_sheet/skeletal`, `cubic_assembly`; піни (об'ємні стільники) `foam_kelvin`, `foam_rhombic`, `foam_weaire_phelan`, `foam_random`; вирощений міцелій `mycelium`; поверхні `neovius_sheet`, `fischer_koch_sheet`, `lidinoid_sheet`; форми `glass_sponge`, `chiral_twist`, `woven`, `bouligand`, `diamond_ball_stick`, `reentrant_3d`, `radiolarian`, `trabecular_bone`, `wood`, `cuttlebone`, `turing`, `hierarchical_gyroid`; кубічні комірки зі стінок `perf_plates`, `tube_lattice`, `box_shell` |
| `--cells_per_edge <n>`, `--relative_density <0..1>`, `--lattice_cell_mm <mm>` | Комірок на ребро куба, цільова частка твердого, фізичний розмір комірки |
| `--lattice_grading <g>`, `--lattice_jitter <j>`, `--orientation_angle_a/b/c <deg>` | Градієнт товщини вздовж Z, випадкове збурення товщини, поворот ґратки (ламає періодичність) |
| `--lattice_uniform_wall` | Листи рівної товщини (\|f\| / \|∇f\|) |
| `--spinodoid_theta_x/y/z <deg>` | Півкути конусів спінодоїда (0 — закрито, 5..90) |
| `--fourier_terms <n>`, `--fourier_kmin/kmax <k>`, `--fourier_decay <p>`, `--fourier_symmetry <none\|cubic>`, `--fourier_file <path>` | Випадковий ряд Фур'є, повна кубічна симетрія, хвилі з файлу |
| `--noise_smooth <frac>` | Згладжений шум: ширина розмиття в частках ребра куба |
| `--plate_hole <d>` | Пластинчасті ґратки: діаметр отворів у центрах стінок, у частках комірки |
| `--lattice_union <family>`, `--lattice_subtract <family>`, `--lattice_subtract_size <s>`, `--lattice_smooth <sigma>` | Об'єднання з другим сімейством, вирізання третього, згладжування поля (галтелі) |
| `--honeycomb_angle <deg>`, `--honeycomb_rib <ratio>` | Кут стінки стільника (< 0 — ауксетичні) і відношення ребра до стінки |
| `--assembly_struts/plates/shells/holes <n>`, `--assembly_spread <s>`, `--assembly_file <path>` | Кубічна збірка: елементи в 1/48 комірки, розкид товщини або елементи з файлу |
| `--foam_mode <walls\|windows\|edges>`, `--foam_frame <f>`, `--foam_bubbles <n>`, `--foam_file <path>` | Піни: закриті комірки, вікно в кожній грані (рамка понад половину стінки, у розмірах комірки) або відкриті комірки; кількість комірок випадкової піни або точки з файлу |
| `--mycelium_mode <substrate\|polypore\|mat\|layered>`, `--mycelium_length`, `--mycelium_spores`, `--mycelium_unit`, `--mycelium_angle`, `--mycelium_wiggle`, `--mycelium_fuse`, `--mycelium_taper`, `--mycelium_binding`, `--mycelium_align`, `--mycelium_anchors`, `--mycelium_poor`, `--mycelium_file <path>` | Міцелій: режим росту; довжина гіф на комірку, спори, довжина на одну гілку, кут гілки, звивистість кінчиків, відстань зростання (0 — дерево), товщина гілки щодо батьківської (довжини в ребрах комірки); частка зв'язувальних гіф трутовика і нахил його скелетних гіф до Z, частка якорів мату, субстрат біля граней для градієнтного режиму; або гіфи з файлу |
| `--form_a`, `--form_b`, `--form_c` | Біоінспіровані / архітектурні форми: три параметри форми від 0 до 1 (типово 0,5), наприклад для скляної губки зсув діагоналей / їхня товщина / в'язі в горизонтальних площинах, для радіолярії радіус оболонки / розмір пор / товщина голок, для кістки число комірок / витягнення вздовж Z / частка пластин; журнал і Dataset Browser називають їх для кожної форми |
| `--lattice_metric_y <f>`, `--lattice_metric_z <f>` | Метрика товщини вздовж Y / Z (0,25..4, типово 1): анізотропні стрижні, пластини, кубічні збірки й листи рівної товщини |
| **Друкованість** | |
| `--print_min_wall_mm <mm>`, `--print_max_overhang_deg <deg>` | Найтонша стінка і найкрутіше нависання (0,8 мм, 45°) |
| `--print_max_thin_fraction`, `--print_max_island_vox`, `--print_max_components`, `--print_max_unsupported_fraction` | Допуски (0,02; 8 вокселів; 1 тіло; 0,05) |
| `--print_min_directions <0..3>` | У скількох незалежних напрямках тверда фаза має з'єднуватися з сусідніми комірками (типово 3; шар з'єднується у 2, стрижень в 1; 0 = без перевірки) |
| `--require_printable` | Headless: вийти з кодом 3 до розрахунку напружень, якщо комірка не проходить |
| `--remove_islands` | Перетворити кожен плаваючий острівець (будь-якого розміру) на пустоту до перевірки й розрахунку |
| **Матеріал і текстура** | |
| `--material <name>` | Матеріал із бази (Cu, Fe, Al, W, PETG, PLA, …) |
| `--material_iso <E,nu>`, `--material_ti <E,nu,r>` | Матеріал числами (ГПа): ізотропний або трансверсально-ізотропний відносно Z з E<sub>z</sub> = r·E |
| `--texture <preset>` | `random`, `extrusion`, `rolling`, `recrystallization`, `shear`, `scattered_cube` |
| `--lattice <fcc\|bcc>`, `--scatter <deg>` | Перевизначення ґратки та розсіювання текстури |
| **Аналіз напружень** | |
| `--run_stress_calc` | Запустити гомогенізацію після генерації |
| `--solver <fft\|ansys>` | Розв'язувач (за замовчуванням `ansys`) |
| `--stress_mode <stiffness\|single\|dataset>` | Режим (за замовчуванням `dataset`) |
| `--eps <exx,eyy,ezz,exy,eyz,exz>` | Заданий тензор деформацій для `single` |
| `--num_rnd_loads <n>` | Кількість випадкових навантажень для калібрування Хілла в `dataset` |
| `--fft_scheme <auto\|basic\|cg>`, `--fft_tol <tol>`, `--fft_max_iter <n>` | Схема FFT, допуск (1e-5) і стеля ітерацій (1000) |
| `--fft_discretization <continuous\|rotated>` | Оператор Гріна: Мулінека–Сюке або повернута схема Віллота (стійка для пор) |
| `--fft_void_eta <eta>` | Жорсткість пустоти як частка C11 матеріалу (типово 1e-4) |
| `--no_fields` | Не зберігати повоксельні поля (≈ 40 МБ → 1 МБ при 64³) |
| `--working_directory <dir>` | Робоча директорія ANSYS |

</details>

#### Запис GIF

На панелі інструментів натисніть стрілку біля GIF, щоб вибрати режим, роздільну здатність, ліміт кадрів, швидкість відтворення, обертання камери та повторення. Натисніть **Custom**, щоб ввести своє значення. Налаштування зберігаються між сеансами. Натисніть піктограму GIF, щоб записати наступний запуск **START**. Для цього запуску діє вибраний режим запису незалежно від перемикача анімації. Після генерації виберіть файл. Вікно збереження показує тривалість відтворення.

```bash
MatViz3D --nogui --autostart --algorithm Polycrystall --size 64 --points 30 --seed 42 \
         --fft_gpu 0 --gif growth.gif --gif_frames 0 --gif_fps 15
```

- `--gif_mode generation` (типово) записує початкову сітку й завершені ітерації Polycrystall, Probability та DLCA. Для Voronoi, Composite, Lattice і невідомих плагінів у цьому режимі доступні лише початкова й кінцева сітки. Проміжні зміни всередині кроку не реконструюються.
- `--gif_mode animation` або `--animate` записує демонстрацію алгоритму. Вона може імітувати поступову появу структури. Несумісні режими в командному рядку спричиняють помилку.
- `--gif_mode turntable` обертає готову структуру. Додатний ліміт кадрів визначає кількість ракурсів. Нуль дає один ракурс єдиного кінцевого стану. В інших режимах `--gif_rotate` обертає камеру під час показу вибраних станів.

`--gif_frames` задає верхню межу кількості кадрів від 2 до 10000 (типово 60). Нуль включає всі збережені стани. Кадри вибираються за початковими номерами ітерацій зі збереженням першого й останнього станів. Коли журнал заповнюється (1 ГіБ), програма виводить попередження й збільшує інтервал запису. Пропущені стани не відтворюються штучно.

`--gif_fps` задає лише швидкість відтворення (1–100, типово 15). Кожен вибраний стан займає один інтервал, зокрема й крок без змін. Однакові сусідні зображення об’єднуються зі збереженням сумарної тривалості та округленням накопиченого часу до 10 мс. У прикладі 32 стани відтворюються за 2,13 с. Потрібен OpenGL. `--gif_size` задає сторону квадратного кадру в пікселях (типово 720), а `--gif_loop 0` вимикає повторення.

#### Python

```python
from pymv3d import MatViz3DLauncher, GenParams, StressParams, MatViz3DResult

mv = MatViz3DLauncher("/path/to/MatViz3D")
mv.run(GenParams(size=40, points=60, algorithm="Voronoi", material="Cu"),
       StressParams(run=True, solver="fft", mode="stiffness"), output="run.hdf5")

r = MatViz3DResult("run.hdf5")
voxels = r.voxels(0)        # (40, 40, 40) ідентифікатори зерен
C = r.stiffness(0)          # (6, 6) ефективна жорсткість
```

### Публікації

Якщо ви використовуєте MatViz3D у своїх дослідженнях, будь ласка, цитуйте:

<!-- TODO: уточнити сторінки / DOI після публікації матеріалів ICoRSE 2026 -->

- Hritskova, V., Vodka, O., Shapovalova, M., Semenenko, O., Chang, L., Hartmaier, A., Shoghi, R. *Data-Driven Characterization of Probabilistic Yield Surfaces in Polycrystalline Materials via Adaptive Stress-Space Sampling*. ICoRSE (2026).
- Hritskova, V., et al. *Software development for modeling microstructures of polycrystalline materials by cellular automata*. Proc. IEEE KhPIWeek, pp. 1–6 (2024).
- Hritskova, V., et al. *Sensitivity analysis of parameters used to generate material microstructures by cellular automata*. LNNS 1473, pp. 118–129 (2025).
- Vodka, O., et al. *MatViz3D Synthetic 3D Microstructure Dataset of Single Crystal FCC Copper*. Zenodo (2026). doi:[10.5281/zenodo.17865073](https://doi.org/10.5281/zenodo.17865073)

### Автори

Національний технічний університет «Харківський політехнічний інститут»

<!-- TODO: звірити список і ролі з поточним складом команди -->

🗲 Водка Олексій Олександрович ([a-vodka](https://github.com/a-vodka)) — науковий керівник, розробка \
🗲 Гріцкова Валерія Іванівна ([Val2004H](https://github.com/Val2004H)) — розробка \
🗲 Семененко Олег Сергійович ([HappyNext](https://github.com/HappyNext)) — розробка \
🗲 Мітясов Нікіта Олександрович ([Nekit2003](https://github.com/Nekit2003)) — розробка \
🗲 Шаповалова Марія Ігорівна — дослідження \
🗲 Корж Анастасія Сергіївна, Хомініч Ганна — тестування \
🗲 Скринник Катерина Юріївна ([Skvirell](https://github.com/Skvirell)), Кацило Віолетта — UX/UI дизайн \
🗲 Чепела Юлія Володимирівна — 3D-технології

### Ліцензія

<!-- TODO: додати файл LICENSE у репозиторій -->

Ліцензія MIT.
