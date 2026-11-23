# `gdasapp::incrqc` — Increment Quality Control

🩹🛠️ This module provides quality control (QC) functionality to ensure that the analysis increment remains within physically meaningful bounds.


The QC process ensures:
- The final analysis state stays within user-defined physical bounds.
- The increment does not add new unstable cells to the background.
- The steric height increment remains within specified limits.

## Overview

### Functions

#### `double adjustAnalysisBounds(double xB, double dX, double minBound, double maxBound)`

Adjusts a scalar increment so that the analysis value does not exceed the defined bounds.

- **Parameters**:
  - `xB`: Background value.
  - `dX`: Proposed increment.
  - `minBound`: Minimum allowed analysis value.
  - `maxBound`: Maximum allowed analysis value.
- **Returns**: A possibly adjusted `dX` such that `xB + dX` is within bounds.

#### `void qcIncrementFields(atlas::FieldSet& xbFs, atlas::FieldSet& dxFs, const eckit::Configuration& config, const atlas::FunctionSpace& fspace)`

Main routine, in `gdas_marine_incr_qc.h`, that performs in-place quality control on the increment
fields `dxFs`. It is model independent: it is called by `MarineIncrHandler::qcIncrement`
(`gdas_marine_incr_handler.h`) for both soca and i-jedi, once the sea surface height increment holds
the steric height increment (from a linear variable change such as BalanceSOCA, or from the UNESCO
equation of state with `steric increment: method: unesco`).

- **Parameters**:
  - `xbFs`: Background fields.
  - `dxFs`: Increment fields to be quality-controlled. Modified in place.
  - `config`: Configuration with QC parameters and bounds.
  - `fspace`: Node columns function space of the geometry.

## Key Features

### 1. **Water Column Stability**

This check ensures that the increment does not introduce **new static instabilities** into the water column.

#### Method

The check operates iteratively (with a user-defined number of iterations), and for each grid point (node) it:

1. **Computes density** using the UNESCO 1983 equation of state (Fofonoff & Millard, 1983) for both the background and the analysis (i.e., `background + increment`) at every vertical level.
2. **Calculates vertical density gradients** (∂ρ/∂z) for both background and analysis.
3. **Identifies instability conditions**:
   - The analysis introduces a static instability (∂ρ/∂z < 0) where the background was stable (∂ρ/∂z ≥ 0).
   - The analysis increases the level of instability already present in the background.
4. **Applies a local correction** by scaling down temperature and salinity increments at affected levels based on the ratio of the analysis gradient to a user-defined minimum stable density gradient (`min stable density gradient`). The unit-less correction factor is clamped between 0.1 and 1.0.
5. **Smooths corrected values** using neighboring points to reduce grid noise and introduce local consistency.
6. **back to step 1** until the maximum number of iteration is reached.

#### Stability Correction Details

**Nomenclature:**
\( \rho^{\text{bkg}}_k = \rho(T^{\text{bkg}}_k, S^{\text{bkg}}_k) \): background density at level \(k\)
\( \rho^{\text{ana}}_k = \rho(T^{\text{bkg}}_k + \delta T_k, S^{\text{bkg}}_k + \delta S_k) \): analysis (background + increment) density at level \(k\)
\( z_k \): depth at level \(k\) (positive downward)
\( \frac{\partial \rho^{\text{bkg}}}{\partial z} \big|_k = \frac{\rho^{\text{bkg}}_k - \rho^{\text{bkg}}_{k-1}}{z_k - z_{k-1}} \)
\( \frac{\partial \rho^{\text{ana}}}{\partial z} \big|_k = \frac{\rho^{\text{ana}}_k - \rho^{\text{ana}}_{k-1}}{z_k - z_{k-1}} \)
\( \rho_{z}^{\text{min}} = \frac{\rho_0 N^2}{g}\) where \( N^2 \) is the Brunt–Väisälä frequency for a weakly stratified ocean.

The increment is flagged as **potentially destabilizing** if either:

1. The background is stable:
   \[
   \frac{\partial \rho^{\text{bkg}}}{\partial z} \big|_k \geq 0
   \quad \text{and} \quad
   \frac{\partial \rho^{\text{ana}}}{\partial z} \big|_k < 0
   \]
2. The background is already unstable but the analysis makes it worse:
   \[
   \frac{\partial \rho^{\text{bkg}}}{\partial z} \big|_k < 0
   \quad \text{and} \quad
   \frac{\partial \rho^{\text{ana}}}{\partial z} \big|_k < \frac{\partial \rho^{\text{bkg}}}{\partial z} \big|_k
   \]

In these cases, a correction factor is applied to the temperature and salinity increments:
\[
\delta T_k \leftarrow \delta T_k \cdot \left(1 - 0.5 \cdot \text{clamp}\left(\frac{|\frac{\partial \rho^{\text{ana}}}{\partial z}|_k}{\rho_{z}^{\text{min}}}, 0.1, 1.0\right)\right)
\]
\[
\delta S_k \leftarrow \delta S_k \cdot \left(1 - 0.5 \cdot \text{clamp}\left(\frac{|\frac{\partial \rho^{\text{ana}}}{\partial z}|_k}{\rho_{z}^{\text{min}}}, 0.1, 1.0\right)\right)
\]

Finally, corrected values are optionally smoothed using neighbor averages:
\[
\delta T_k \leftarrow \overline{\delta T}_k^{\text{neighbors}}
\]
\[
\delta S_k \leftarrow \overline{\delta S}_k^{\text{neighbors}}
\]


#### Notes

- Depth increases positively downward, so stable stratification corresponds to ∂ρ/∂z>0.
- Corrections are only applied where bathymetry is positive and layer thickness is non-zero.
- Neighbor information is used to perform **localized smoothing** of the corrected increments for both temperature and salinity.
- This procedure is intended to maintain hydrostatic stability and avoid introducing artificial density inversions that can degrade the forecast.

### 2. **Steric Height Limit**

This check constrains the **sea surface height (SSH) increment** derived from temperature and salinity changes to remain within physically meaningful limits.

#### Method

For each node, the check:

1. **Evaluates the SSH increment** derived from temperature and salinity profiles.
2. **Checks if the absolute SSH increment exceeds** a configured maximum (`increment max.steric`).
3. If the threshold is exceeded:
   - **Computes a rescaling factor** based on the ratio of the maximum allowed SSH increment to the current value.
   - **Scales down the temperature and salinity increments** by this factor to reduce their effect on SSH.
4. **Recomputes the steric height increment** using the rescaled temperature and salinity profiles.
5. **Updates the SSH increment** to match the recomputed steric height.

#### Notes

- Layer thickness is used as a vertical integration weight in computing steric height.
- The routine supports optional debugging output, including:
  - Original and rescaled SSH increment
  - Computed steric height using 3 alternative formulations
- This constraint ensures the increment does not introduce unrealistically large SSH adjustments that could degrade ocean model balance or lead to unrealistic surface gravity waves.

### 3. **Hard Bounds Enforcement**

- Brute-force check to make sure analysis values of temperature and salinity remain within defined minimum and maximum values.
- Adjusts the increment field accordingly.

## Required Configuration Parameters

The `eckit::Configuration` object must include:

```yaml
state bounds:
  sea_water_potential_temperature: [min_temp, max_temp]
  sea_water_salinity: [min_salt, max_salt]

increment max:
  steric: 0.5  # Maximum allowed steric height increment [m]

increment stability iterations: 5
min stable density gradient: 1e-4
steric increment:
  linear variable changes:
  - linear variable change name: BalanceSOCA
# or, without a balance operator (i-jedi):
# steric increment:
#   method: unesco
```

### References

- Pedlosky, J. (1987). *Geophysical Fluid Dynamics*. Springer.
- Lellouche, J.-M. et al. (2018). Recent updates to the Copernicus Marine Service global ocean... *Ocean Sci.*, 14, 1093–1126.
