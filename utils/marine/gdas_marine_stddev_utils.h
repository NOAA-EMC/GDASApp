#pragma once

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

#include "atlas/array.h"

// Helpers of the parametric marine background error stddev, shared by soca's SocaDiagB
// (utils/soca/diagb) and the model-generic MarineBParams (gdas_marine_bparams.h)

namespace gdasapp {
namespace marine {

// -----------------------------------------------------------------------------
/**
 * @brief Computes a local Gaspari-Cohn e-folding scale adjusted by depth.
 *
 * If the depth/e-folding ratio is too small, a reduced scale is returned to avoid
 * underestimation of correlation length scales in shallow water.
 *
 * @param depth Local ocean depth.
 * @param eFoldingLength Nominal e-folding length.
 * @param minRatio Minimum acceptable depth/e-folding ratio.
 * @return Adjusted e-folding scale.
 */
inline double computeLocalGCScale(const double depth, const double eFoldingLength,
                                  const double minRatio) {
    return std::min((depth / minRatio) / 0.316, eFoldingLength / 0.316);
}

// -----------------------------------------------------------------------------
/**
 * @brief Computes local mean of a field over a vertical depth bin and horizontal neighbors.
 *
 * Computes the average of `localSum_copy` over all neighboring nodes and levels that fall
 * within a depth bin centered at the target level. Skips land points and thin layers.
 *
 * @param jnode Current node index.
 * @param level Current vertical level index.
 * @param neighbors List of horizontal neighbor node indices.
 * @param layerThickness Field with vertical layer thicknesses.
 * @param localSum_copy Read-only copy of the input field to be averaged.
 * @param localSum Output field to store the computed mean.
 * @param layerDepth Field with depth of each layer.
 * @param vertBinSize Multiplier controlling size of depth bin (relative to layer thickness).
 * @param depthMin Minimum depth for applying the averaging.
 * @param nodeMask Optional per-node validity mask (1 = keep, 0 = exclude). An empty
 *        vector disables masking. Masked nodes are zeroed and contribute nothing to
 *        their neighbours' stencils.
 */
inline void localMean(const int jnode,
              const int level,
              const std::vector<int> neighbors,
              const atlas::array::ArrayView<const double, 2> layerThickness,
              const atlas::array::ArrayView<const double, 2>& localSum_copy,
              atlas::array::ArrayView<double, 2>& localSum,
              const atlas::array::ArrayView<const double, 2> layerDepth,
              const double vertBinSize = 1.0,
              const double depthMin = 50.0,
              const std::vector<int>& nodeMask = std::vector<int>()) {
    auto nLayers = layerThickness.shape(1);
    const double targetDepth = layerDepth(jnode, level);
    std::vector<double> local;

    const bool masked = !nodeMask.empty();
    if (masked && nodeMask[jnode] == 0) {
        localSum(jnode, level) = 0.0;
        return;
    }

    for (int ll = 0; ll < nLayers; ++ll) {
        double neighborDepth = layerDepth(jnode, ll);
        if (std::abs(layerThickness(jnode, ll)) < 0.1) continue;

        if (std::abs(neighborDepth - targetDepth) <= vertBinSize * layerThickness(jnode, level)) {
            for (int nn : neighbors) {
                if (masked && nodeMask[nn] == 0) continue;
                if (std::abs(layerThickness(nn, level)) > 0.1) {
                    local.push_back(localSum_copy(nn, level));
                }
            }
        }
    }

    if (local.size() > 1) {
        localSum(jnode, level) = std::accumulate(local.begin(), local.end(), 0.0) / local.size();
    }

    if (std::abs(layerThickness(jnode, level)) <= 0.1) {
        localSum(jnode, level) = 0.0;
    }
}

// -----------------------------------------------------------------------------
/**
 * @brief Maximum allowed parametric variance ratio sigma_hi^2 / sigma_hs^2
 *        implied by a maximum allowed freeboard-increment ratio rmax.
 *
 * For laser freeboard, H = alpha*hi + beta*hs with
 *   alpha = (rhoWater - rhoIce) / rhoWater,
 *   beta  = (rhoWater - rhoSnow) / rhoWater,
 * and, ignoring balance/correlation (K = C = I), the freeboard-induced
 * increment ratio satisfies delta_hi / delta_hs = alpha*sigma_hi^2 /
 * (beta*sigma_hs^2). Requiring delta_hi/delta_hs <= rmax therefore bounds
 * the variance ratio at qmax = rmax * beta/alpha
 *   = rmax * (rhoWater - rhoSnow) / (rhoWater - rhoIce).
 *
 * @param rmax Maximum allowed freeboard-induced increment ratio delta_hi/delta_hs.
 * @param rhoIce Sea ice density.
 * @param rhoSnow Snow density.
 * @param rhoWater Sea water density.
 * @return qmax, the maximum allowed sigma_hi^2 / sigma_hs^2 ratio.
 */
inline double computeHiHsQmax(double rmax, double rhoIce, double rhoSnow, double rhoWater) {
  return rmax * (rhoWater - rhoSnow) / (rhoWater - rhoIce);
}

// -----------------------------------------------------------------------------
/**
 * @brief Clips a single (var_hi, var_hs) pair so that var_hi <= qmax * var_hs,
 *        preserving var_hi + var_hs when the constraint is active.
 *
 * Bins already satisfying the constraint are left unchanged. When
 * var_hi > qmax * var_hs, both variances are redistributed so their sum is
 * preserved and the new ratio is exactly qmax:
 *   V     = var_hi + var_hs
 *   var_hs' = V / (1 + qmax)
 *   var_hi' = qmax * var_hs'
 *
 * The triggering comparison avoids dividing by var_hs, so it stays
 * well-defined (and correctly triggers) when var_hs == 0.
 *
 * @param varHi Ice-thickness background-error variance, updated in place.
 * @param varHs Snow-depth background-error variance, updated in place.
 * @param qmax Maximum allowed varHi / varHs ratio.
 */
inline void clipHiHsVariance(double & varHi, double & varHs, double qmax) {
  if (varHi > qmax * varHs) {
    const double totalVar = varHi + varHs;
    varHs = totalVar / (1.0 + qmax);
    varHi = qmax * varHs;
  }
}

// -----------------------------------------------------------------------------
/**
 * @brief Clips the sigma_hi / sigma_hs parametric variance ratio.
 *
 * Applies clipHiHsVariance node-by-node, level-by-level, to the standard deviation fields
 * for sea ice thickness and snow depth, so that sigma_hi^2 / sigma_hs^2 <= qmax everywhere.
 * It runs on the full stddev, after the static B has been added.
 *
 * @param sigmaHi Standard deviation for sea_ice_thickness, updated in place.
 * @param sigmaHs Standard deviation for sea_ice_snow_thickness, updated in place.
 * @param qmax Maximum allowed sigma_hi^2 / sigma_hs^2 ratio.
 */
inline void clipHiHsVarianceRatio(atlas::array::ArrayView<double, 2> & sigmaHi,
                                  atlas::array::ArrayView<double, 2> & sigmaHs,
                                  const double qmax) {
    for (atlas::idx_t jnode = 0; jnode < sigmaHi.shape(0); ++jnode) {
        for (atlas::idx_t level = 0; level < sigmaHi.shape(1); ++level) {
            double varHi = sigmaHi(jnode, level) * sigmaHi(jnode, level);
            double varHs = sigmaHs(jnode, level) * sigmaHs(jnode, level);
            clipHiHsVariance(varHi, varHs, qmax);
            sigmaHi(jnode, level) = std::sqrt(varHi);
            sigmaHs(jnode, level) = std::sqrt(varHs);
        }
    }
}

}  // namespace marine
}  // namespace gdasapp
