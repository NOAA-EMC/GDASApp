# SocaDiagB: Standalone Parametric Background Error Estimation Tool

`gdas_soca_diagb.x` estimates the **standard deviation of the unbalanced background error**
(the diagonal **D** of the marine B) for the ocean and sea-ice variables in GDAS. It combines:

- a **flow-dependent** part: the local spatial variance of the background (or of a T/S
  climatology), computed over a mesh stencil that is grown by iterative averaging,
- a **static** part: a prescribed stddev per variable (a fraction of the background for sea ice
  thickness and snow depth),
- a **vertical Gaspari-Cohn taper** of both parts that depends on depth and bathymetry,
- **sea-ice specific treatment**: a concentration floor for the ratio variables, caps, and a bound
  on the ice/snow variance ratio seen by freeboard observations,
- an optional **deep T/S floor**.

It needs only a background state and the model geometry, so the estimate is **ensemble-free**.
Everything is tuned in a YAML configuration file.

The same algorithm is available for any model in the model-generic `MarineBParams` application
([utils/marine/gdas_marine_bparams.h](../../marine/gdas_marine_bparams.h)), which shares the
helpers in [gdas_marine_stddev_utils.h](../../marine/gdas_marine_stddev_utils.h) and
[gdas_marine_climatology.h](../../marine/gdas_marine_climatology.h) and uses the same
configuration keys.

---

## Formulation

### Overview

For each variable $v$, at node $i$ and level $k$ (layer-centre depth $z$, local bathymetry $h$):

$$
\sigma_D = r_\text{dyn}\,\text{GC99}\left(\frac{z}{L_\text{dyn}(h)}\right)\sigma_\text{dyn}
         + r_\text{static}\,\text{GC99}\left(\frac{z}{L_\text{static}(h)}\right)\sigma_{\text{static},v}
$$

where:
- $\sigma_\text{dyn}$: flow-dependent stddev from the local moments of the background (Step 1)
- $\sigma_{\text{static},v}$: static stddev of variable $v$ (Step 3)
- $r_\text{dyn}$, $r_\text{static}$: `rescale dynamic`, `rescale static`
- $\text{GC99}$, $L_\text{dyn}$, $L_\text{static}$: vertical taper (Step 2)

The two **standard deviations** are added, not the variances. The result is then modified, in
this order, by the deep T/S floor, the caps, the sea-ice concentration floor and the hi/hs
variance-ratio clip (Steps 4 to 6). Land points (zero bathymetry) are left out of Steps 2 to 5.

The processing order in the code is:

1. Read the background and replace missing values (land fill) with 0
2. Optionally replace T/S by a monthly climatology interpolated in time (Step 1b)
3. Compute layer-centre depths and bathymetry from `sea_water_cell_thickness`
4. Build the sea-ice concentration mask (Step 5)
5. Accumulate the local moments and compute $\sigma_\text{dyn}$ (Step 1)
6. Vertical taper and static part (Steps 2, 3), deep floor (Step 4), caps and concentration
   floor (Step 5)
7. Clip the hi/hs variance ratio (Step 6)
8. Write the result, interpolated to the output geometry if one is given

---

### Step 1: Iterative Local Variance Estimation

The flow-dependent part is the local variance of the background. It is computed from local
statistical moments over a **fixed 1-ring stencil** that is **smoothed iteratively**.

#### Neighborhood Definition

At each node `i` and level `k`, the neighborhood `N(i, k)` is made of:
- the central node and its **immediate horizontal neighbors** (1-ring stencil, from the mesh
  edge connectivity, with a 1-node halo across MPI tasks),
- restricted to the nodes whose layer `k` is thicker than 0.1 m (thinner layers are vanished
  layers or land),
- restricted to unmasked nodes for `sea_ice_thickness` and `sea_ice_snow_thickness` when
  `min aice` is set (Step 5).

The stencil is fixed. Instead of expanding it, the moments are **smoothed repeatedly**, which
implicitly extends the spatial support.

**Why iterative smoothing?** It has several advantages over expanding the stencil radius:
1. **Memory efficiency**: only the immediate neighbors are stored and accessed
2. **Numerical stability**: repeated local averaging of the moments follows the principles of
   Chan et al. (1983)
3. **Tunable spatial scale**: each iteration extends the support by about one grid spacing, so
   `stencil growth iterations` (`K`) sets the horizontal scale of the variance estimate (the
   exact relationship depends on the grid)
4. **Computational cost**: linear in the number of iterations rather than quadratic in the
   stencil radius
5. **Mesh adaptivity**: works on unstructured meshes, and across the tripolar fold and MPI
   boundaries, where multi-ring connectivity is awkward

#### Iterative Smoothing

Let $x_b(i, k)$ be the background value at node $i$, level $k$. Two fields are initialized:
- $\text{sum}_1(i, k) = x_b(i, k)$
- $\text{sum}_2(i, k) = x_b(i, k)^2$

Then, `K` times:
1. halo exchange of $\text{sum}_1$ and $\text{sum}_2$
2. at each owned node and level, replace $\text{sum}_1$ and $\text{sum}_2$ by their mean over
   $N(i,k)$, computed from a copy of the previous iterate:

$$
\text{sum}_p(i, k) \leftarrow \frac{1}{n(i,k)} \sum_{j \in N(i,k)} \text{sum}_p(j, k), \quad p = 1, 2
$$

where $n(i,k)$ is the number of points in $N(i,k)$. If fewer than two points qualify, the value
is left unchanged; nodes whose own layer is thinner than 0.1 m, and masked nodes, are set to 0.

After `K` iterations, $\mu_K = \text{sum}_1$ and $E_K[x_b^2] = \text{sum}_2$, and

$$
\sigma_\text{dyn}^2(i, k) = \max\left(E_K[x_b^2](i, k) - \mu_K(i, k)^2,\ 10^{-10}\right)
$$

`sea_water_cell_thickness` is only used for depth and bathymetry: it is not smoothed and gets no
meaningful background error.

#### Step 1b: T/S from climatology (optional)

With a `climatology` block, the T and S used for the moments are read from **monthly climatology
files** linearly interpolated in time to `climatology.date` (default: the cycle date). Each
monthly file is valid at 00Z on day `mid month day` (default 15) of its month, and December and
January wrap across the year boundary. `%MM%` in `ocn_filename` is replaced by the two-digit
month, and the files are read as increments.

A background-based $\sigma_\text{dyn}$ can feed back on itself through cycling; a climatology
cannot. Layer thicknesses, SSH, currents and sea ice still come from the background.

---

### Step 2: Vertical Gaspari-Cohn Taper

Both parts are tapered with depth using the Gaspari-Cohn (1999) function, with a scale that
depends on the local bathymetry $h$ (the sum of the layer thicknesses):

$$
L(h) = \frac{\min\left( h / \text{minRatio},\ L_\text{efold} \right)}{0.316}
$$

with:
- $L_\text{efold}$ = `vertical e-folding scale dynamic` for $L_\text{dyn}$, and
  `vertical e-folding scale static` for $L_\text{static}$
- $\text{minRatio}$ = `min efold depth ratio`: in shallow water the scale shrinks to
  $h/\text{minRatio}$
- $z$: depth of the layer centre

$\text{GC99}(r)$ is 1 at the surface and reaches 0 at $r = 1$, that is at
$z = \min(h/\text{minRatio}, L_\text{efold}) / 0.316$, about 3.2 times the nominal scale.

The 2D variables (SSH, sea ice) sit at the depth of the first layer centre, so their taper is
close to 1.

---

### Step 3: Static Part

| variable | $\sigma_{\text{static},v}$ |
|---|---|
| `sea_water_potential_temperature` | `static sig B.sigT` |
| `sea_water_salinity` | `static sig B.sigS` |
| `sea_ice_area_fraction` | `static sig B.sigSic` |
| `sea_ice_thickness` | `sigHi`, or $\max(\text{fracHi}\,\lvert x_b \rvert,\ \text{sigHi})$ if `fracHi` > 0 |
| `sea_ice_snow_thickness` | `sigHs`, or $\max(\text{fracHs}\,\lvert x_b \rvert,\ \text{sigHs})$ if `fracHs` > 0 |
| all others (currents, SSH) | 0 |

**Ice only where there is ice.** When `sea_ice_area_fraction` is in the variable list, the static
part of the three sea-ice variables is set to 0 where the background concentration is 0.

**Fractional static B for ice thickness and snow depth.** `sea_ice_thickness` and
`sea_ice_snow_thickness` span two orders of magnitude across the pack, so a single flat value is
either too large at the ice edge or too small in thick multiyear ice. With `fracHi`/`fracHs` > 0
the static stddev is a fraction of the background, which gives it the spatial structure of the
state and lets the $\sigma_{hi}/\sigma_{hs}$ split follow the physics.

`sigHi`/`sigHs` then act as a **floor** under the fractional value, not as a value it replaces.
A pure fraction lets $\sigma_{hs}$ collapse to millimetres where the snow is thin, which drives
$\sigma_{hi}^2/\sigma_{hs}^2$ to very large values and hands the ice/snow split over to the clip
of Step 6; snow depth error does not vanish with snow depth. With a zero fraction (the default),
the flat `sigHi`/`sigHs` are used.

---

### Step 4: Deep T/S Floor (optional)

To keep a non-zero background error at depth (for Argo and Deep Argo), where the tapers of
Step 2 have gone to zero, a floor $f_v$ is added **in quadrature** to T and S, in layers thicker
than 0.1 m:

$$
\sigma_D \leftarrow \sqrt{\sigma_D^2 + \left( w(z)\, f_v \right)^2}
$$

$w(z) = x^2(3 - 2x)$, with $x = \text{clamp}\left( (z - (d - t)) / t,\ 0,\ 1 \right)$, is a
smoothstep that ramps from 0 at depth $d - t$ to 1 at depth $d$, where $d$ = `deep floor.depth`
and $t$ = `deep floor.transition`. It is independent of the e-folding scales and of
`min efold depth ratio`. A floor of 0 (the default) disables it.

---

### Step 5: Caps and Sea-Ice Concentration Floor

**Caps**, applied after Steps 2 to 4:
- `sea_surface_height_above_geoid`: $\sigma_D \leftarrow \min(\sigma_D, \text{max ssh})$. The
  default is **0**: there is no unbalanced SSH error unless `max ssh` is set, and the SSH
  increment comes from the balance operator only.
- `sea_ice_area_fraction`: capped at `max aice` (unbounded by default)
- `sea_ice_thickness`: capped at `max hi` (unbounded by default). The clip of Step 6 only bounds
  the hi/hs *ratio*, so `max hi` is needed to stop both variances growing together.

**Concentration floor** (`min aice` > 0, and `sea_ice_area_fraction` in the variable list):
`sea_ice_thickness` and `sea_ice_snow_thickness` are the ratios hi/aice and hs/aice, which are
undefined as aice goes to 0 (a sliver at aice ~ 1e-4 holding a physical volume reads as hundreds
of metres of ice). Where the background aice is below the floor, these two variables:
- are excluded from the stencils of Step 1, so they do not pollute their neighbors' moments,
- get $\sigma_D = 0$, so they neither acquire nor spread an increment.

`sea_ice_area_fraction` itself is deliberately **not** masked, so that the analysis can still
move the ice edge.

---

### Step 6: Clip of the hi/hs Variance Ratio

When both `sea_ice_thickness` and `sea_ice_snow_thickness` are analysed, a laser total freeboard
observation $H = \alpha\, hi + \beta\, hs$ splits its increment between ice and snow in
proportion to their variances. Ignoring balance and correlations,

$$
\frac{\delta hi}{\delta hs} = \frac{\alpha\,\sigma_{hi}^2}{\beta\,\sigma_{hs}^2},
\qquad
\alpha = \frac{\rho_w - \rho_i}{\rho_w}, \quad \beta = \frac{\rho_w - \rho_s}{\rho_w}
$$

Bounding this ratio by `rmax` bounds the variance ratio at

$$
q_\text{max} = \text{rmax}\,\frac{\beta}{\alpha} = \text{rmax}\,\frac{\rho_w - \rho_s}{\rho_w - \rho_i}
$$

Wherever $\sigma_{hi}^2 > q_\text{max}\,\sigma_{hs}^2$, the two variances are redistributed so
that their **sum is preserved** and their ratio is exactly $q_\text{max}$:

$$
V = \sigma_{hi}^2 + \sigma_{hs}^2, \qquad
\sigma_{hs}^2 \leftarrow \frac{V}{1 + q_\text{max}}, \qquad
\sigma_{hi}^2 \leftarrow q_\text{max}\,\sigma_{hs}^2
$$

The clip runs on the **full** stddev, after the static part, the caps and the concentration
floor.

**Choosing `rmax`.** At the clip boundary the freeboard variance splits as
(ice share)/(snow share) = $(\alpha/\beta)\,\text{rmax}$, so ice can only dominate the freeboard
if `rmax` exceeds $\beta/\alpha$ (about 6.4 for laser total freeboard, 3.0 for radar ice
freeboard). The default of 3.0 therefore never lets ice lead laser freeboard. `rmax` is meant as
a guard on outliers, not as the thing that sets the split: pick it above the $q$ that the static
part of Step 3 produces. $q_\text{max}$ uses the laser $\beta$; for radar freeboard $\beta$ is
negative, so the ice and snow increments have opposite signs and the bound is a laser statement
applied to both.

Keep `rho water` equal to the `seawater density` of the freeboard operators in
`parm/jcb-gdas/observations/marine/icefb_*`, so that $q_\text{max}$ constrains the operator it is
meant to constrain.

---

## Configuration

### Top-level blocks

| key | description |
|---|---|
| `date` | cycle date |
| `variables.name` | variables to process. `sea_water_cell_thickness` is required (depth and bathymetry). Supported: `sea_water_potential_temperature`, `sea_water_salinity`, `eastward_sea_water_velocity`, `northward_sea_water_velocity`, `sea_surface_height_above_geoid`, `sea_ice_area_fraction`, `sea_ice_thickness`, `sea_ice_snow_thickness` |
| `geometry` | soca geometry of the background |
| `output geometry` | optional; soca geometry the result is interpolated to (default: `geometry`) |
| `background` | soca read configuration of the background |
| `background error` | soca write configuration of the output stddev |
| `climatology` | optional; T/S climatology for the dynamic part (Step 1b) |

### Parameters

| key | default | description |
|---|---|---|
| `stencil growth iterations` | 2 | number of smoothing iterations `K` (Step 1) |
| `vertical bin size` | 1.0 | depth bin, in units of the local layer thickness (see Known limitations) |
| `min depth` | 500.0 | read but unused (see Known limitations) |
| `rescale dynamic` | 1.0 | $r_\text{dyn}$ |
| `rescale static` | 1.0 | $r_\text{static}$ |
| `vertical e-folding scale dynamic` | 300.0 | $L_\text{efold}$ of the dynamic part (m) |
| `vertical e-folding scale static` | 300.0 | $L_\text{efold}$ of the static part (m) |
| `min efold depth ratio` | 3.0 | minRatio (Step 2) |
| `static sig B.sigT` | 0.5 | static T stddev (degC) |
| `static sig B.sigS` | 0.1 | static S stddev (psu) |
| `static sig B.sigSic` | 0.01 | static sea ice concentration stddev |
| `static sig B.sigHi` | 0.1 | static ice thickness stddev (m); a floor when `fracHi` > 0 |
| `static sig B.sigHs` | 0.01 | static snow depth stddev (m); a floor when `fracHs` > 0 |
| `static sig B.fracHi` | 0.0 | fractional static ice thickness stddev (0: off) |
| `static sig B.fracHs` | 0.0 | fractional static snow depth stddev (0: off) |
| `deep floor.sigT` | 0.0 | deep T floor (0: off) |
| `deep floor.sigS` | 0.0 | deep S floor (0: off) |
| `deep floor.depth` | 1000.0 | depth $d$ at which the floor is fully on (m) |
| `deep floor.transition` | 500.0 | thickness $t$ of the ramp above $d$ (m) |
| `max ssh` | 0.0 | SSH stddev cap (m) |
| `max aice` | unbounded | sea ice concentration stddev cap |
| `max hi` | unbounded | ice thickness stddev cap (m) |
| `min aice` | 0.0 | concentration floor for hi/hs (0: off) |
| `rmax` | 3.0 | max freeboard-induced $\delta hi/\delta hs$ (Step 6) |
| `rho ice` | 917.0 | ice density (kg/m³) |
| `rho snow` | 330.0 | snow density (kg/m³) |
| `rho water` | 1025.0 | sea water density (kg/m³) |

### `climatology` block

| key | default | description |
|---|---|---|
| `basename` | | directory of the monthly files |
| `ocn_filename` | | file name, with `%MM%` for the two-digit month |
| `date` | cycle date | time the climatology is interpolated to |
| `mid month day` | 15 | day of the month each monthly file is valid at |

---

## Output

A soca increment file (`background error`) holding $\sigma_D$ for every variable in
`variables.name`, on `output geometry` if one is given.

---

## Usage

```
gdas_soca_diagb.x diagb.yaml
```

In the global workflow the configuration is rendered from
[parm/jcb-gdas/algorithm/marine/soca_diagb.yaml.j2](../../../parm/jcb-gdas/algorithm/marine/soca_diagb.yaml.j2),
whose comments record how the operational values were tuned, and run in the marine B-matrix job.
The ctest configuration is
[utils/soca/test/testinput/gdas_soca_diagb.yaml](../test/testinput/gdas_soca_diagb.yaml).

### Example

```yaml
date: '2025-06-01T00:00:00Z'

variables:
  name:
  - sea_water_potential_temperature
  - sea_water_salinity
  - eastward_sea_water_velocity
  - northward_sea_water_velocity
  - sea_water_cell_thickness
  - sea_surface_height_above_geoid
  - sea_ice_area_fraction
  - sea_ice_thickness
  - sea_ice_snow_thickness

geometry:
  geom_grid_file: soca_gridspec.nc
  mom6_input_nml: mom_input.nml
  fields metadata: fields_metadata.yaml

output geometry:
  geom_grid_file: ./anl_geom/soca_gridspec.nc
  mom6_input_nml: ./anl_geom/mom_input.nml
  fields metadata: fields_metadata.yaml

background:
  date: '2025-06-01T00:00:00Z'
  basename: ./bkg/
  ocn_filename: ocean.bkg.f009.nc
  ice_filename: ice.bkg.f009.nc
  read_from_file: 1

background error:
  datadir: ./staticb/
  date: '2025-05-31T21:00:00Z'
  exp: bkgerr_parametric_stddev
  type: incr

# Optional: T/S of the dynamic part from a monthly climatology
climatology:
  basename: ./clim/
  ocn_filename: ocean.clim_%MM%.nc
  date: '2025-05-31T21:00:00Z'
  mid month day: 15

stencil growth iterations: 100
vertical bin size: 1.0
vertical e-folding scale dynamic: 1500.0
vertical e-folding scale static: 300.0
min efold depth ratio: 2.0
rescale dynamic: 0.432
rescale static: 1.0

static sig B:
  sigT: 0.134
  sigS: 0.0312
  sigSic: 0.02
  sigHi: 0.0     # floor under fracHi * hi
  sigHs: 0.05    # floor under fracHs * hs
  fracHi: 0.2
  fracHs: 0.5

deep floor:
  sigT: 0.05
  sigS: 0.010
  depth: 600.0
  transition: 300.0

max ssh: 0.0
max aice: 0.5
max hi: 0.5
min aice: 0.1

rmax: 8.0
rho ice: 917.0
rho snow: 330.0
rho water: 1026.0
```

---

## Known limitations

- **`vertical bin size` has no effect.** The stencil loops over the levels of the central node
  that fall in the depth bin, but for each of them it samples the neighbors at the *same* level
  `k`. Every neighbor is therefore counted the same number of times, and the mean is the plain
  horizontal 1-ring mean at level `k` whatever the bin size.
- **`min depth` is unused.** It is read and passed to the stencil average, but not used there.

---

## 📚 References

- Keppenne, C. L., Rienecker, M. M., Kovach, R. M., & Vernieres, G. (2013).
  *Ensemble Data Assimilation without Ensembles: Methodology and Application to Ocean Data Assimilation*.
  NASA Technical Memorandum NASA/TM-2013-104606.
  [https://ntrs.nasa.gov/api/citations/20140011280/downloads/20140011280.pdf](https://ntrs.nasa.gov/api/citations/20140011280/downloads/20140011280.pdf)

- Chan, T. F., Golub, G. H., & LeVeque, R. J. (1983).
  *Algorithms for computing the sample variance: Analysis and recommendations*.
  The American Statistician, **37**(3), 242–247.
  https://doi.org/10.1080/00031305.1983.10483115

- Gaspari, G., & Cohn, S. E. (1999).
  *Construction of correlation functions in two and three dimensions*.
  Quarterly Journal of the Royal Meteorological Society, **125**(554), 723–757.
  https://doi.org/10.1002/qj.49712555417

> ⚙️ The iterative local variance estimation method used in this application was inspired by the SAFE/FAST methodology introduced in Keppenne et al. (2013). While our approach differs in implementation — using fixed stencils and iterative smoothing rather than time-lagged regression — the underlying idea of extracting flow-dependent error structure from a single model trajectory directly traces back to their work. The iterative averaging algorithm for computing variance follows the principles described in Chan et al. (1983), where repeated local averaging over fixed neighborhoods provides a numerically stable approach to spatial variance estimation without requiring explicit storage of all neighboring values.
