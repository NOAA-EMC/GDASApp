#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "atlas/field.h"
#include "atlas/functionspace/NodeColumns.h"
#include "atlas/mesh.h"
#include "atlas/mesh/actions/BuildEdges.h"
#include "atlas/mesh/actions/BuildHalo.h"
#include "atlas/mesh/Connectivity.h"
#include "atlas/mesh/Mesh.h"
#include "atlas/util/Earth.h"
#include "atlas/util/Geometry.h"
#include "atlas/util/Point.h"

#include "eckit/config/LocalConfiguration.h"

#include "oops/util/DateTime.h"
#include "oops/util/Duration.h"
#include "oops/util/missingValues.h"

#include "utils/marine/gdas_marine_climatology.h"
#include "utils/marine/gdas_marine_mesh.h"
#include "utils/marine/gdas_marine_stddev_utils.h"

namespace gdasapp {
namespace diagb {
namespace utils {

// -----------------------------------------------------------------------------
/// @brief Configuration structure for SOCA diagnostic background error settings.
///
/// Holds all tunable parameters used in the diagnostic background error
/// estimation for SOCA, including variance partitioning, rescaling factors,
/// and vertical binning.
struct SocaDiagBConfig {
    util::DateTime cycleDate;       ///< Cycle date of the analysis
    oops::Variables socaVars;       ///< Control and auxilary variables
    double sshMax;                  ///< Max SSH stddev for unbalanced component
    double depthMin;                ///< Min depth for applying 3D variance logic
    double rescale_dyna;            ///< Rescale factor for dynamic component
    double rescale_static;          ///< Rescale factor for static component
    double vert_efold_static;       ///< E-folding scale for static vertical correlation
    double vert_efold_dynamic;      ///< E-folding scale for dynamic vertical correlation
    double efoldRatio;              ///< Min ratio of depth/e-folding
    double vertBinSize;             ///< Vertical binning size (mult of cell thickness)
    double aiceMax;                 ///< Max sea ice concentration stddev for unbalanced component
    double hiMax;                   ///< Max sea ice thickness stddev for unbalanced component
    double minAice;                 ///< Concentration floor below which hi/hs are not a field
    double sigT;                    ///< Static B error stddev for surface temperature
    double sigS;                    ///< Static B error stddev for surface salinity
    double sigSic;                  ///< Static B error stddev for sea ice concentration
    double sigHi;                   ///< Static B error stddev for sea ice thickness/volume;
                                    ///< a FLOOR under fracHi when fracHi > 0
    double sigHs;                   ///< Static B error stddev for snow depth/volume;
                                    ///< a FLOOR under fracHs when fracHs > 0
    double fracHi;                  ///< Fractional static B for ice thickness (of the bkg)
    double fracHs;                  ///< Fractional static B for snow thickness (of the bkg)
    int stencilGrowthIterations;   ///< Number of halo stencil growth iterations

    /// Deep floor: a T/S stddev added in quadrature below deepFloorDepth, independent
    /// of the e-folding scales and of the depth ratio, so that D does not vanish where
    /// deep observations (Argo, Deep Argo) need a non-zero background error.
    double deepFloorT;              ///< Floor stddev for temperature (0 disables)
    double deepFloorS;              ///< Floor stddev for salinity (0 disables)
    double deepFloorDepth;          ///< Depth (m) at which the floor is fully on
    double deepFloorTransition;     ///< Thickness (m) of the smooth ramp above it

    /// Climatology: when present, the T/S whose spatial std makes the dynamic
    /// component are read from monthly climatology files interpolated to climDate,
    /// instead of taken from the background (which can feed back on itself in cycling).
    bool useClimatology = false;
    eckit::LocalConfiguration climConf;  ///< basename, ocn_filename (with %MM%), ...
    util::DateTime climDate;             ///< Time the climatology is interpolated to
    int climMidDay = 15;                 ///< Day of the month each monthly file is valid at

    /// Max allowed freeboard-induced increment ratio delta_hi/delta_hs, used to
    /// clip the parametric sigma_hi^2/sigma_hs^2 ratio (see gdas_marine_stddev_utils.h)
    double rmax;
    double rhoIce;                  ///< Sea ice density (kg/m^3) used to derive the rmax clip
    double rhoSnow;                 ///< Snow density (kg/m^3) used to derive the rmax clip
    double rhoWater;                ///< Sea water density (kg/m^3) used to derive the rmax clip

    /**
     * @brief Extracts and builds a SocaDiagBConfig from a given configuration.
     *
     * This function parses the provided `eckit::Configuration` object and fills
     * out a `SocaDiagBConfig` with all necessary parameters. Used to configure
     * the diagnostic background error estimation.
     *
     * @param fullConfig Configuration object containing all relevant parameters.
     * @return Populated SocaDiagBConfig instance.
     */
     void setup(const eckit::Configuration & fullConfig) {
        // --- Date ---
        std::string strdt;
        fullConfig.get("date", strdt);
        cycleDate = util::DateTime(strdt);

        // --- Variables ---
        socaVars = oops::Variables(fullConfig, "variables.name");
        depthMin = fullConfig.getDouble("min depth", 500.0);

        // --- Static B ---
        sigT = fullConfig.getDouble("static sig B.sigT", 0.5);
        sigS = fullConfig.getDouble("static sig B.sigS", 0.1);
        sigSic = fullConfig.getDouble("static sig B.sigSic", 0.01);
        sigHi = fullConfig.getDouble("static sig B.sigHi", 0.1);
        sigHs = fullConfig.getDouble("static sig B.sigHs", 0.01);
        // Fractional static B for the ice ratio variables: sigma = frac * |background|
        // instead of a flat scalar. When non-zero, sigHi/sigHs become a floor under
        // the fractional value. Zero (the default) keeps the flat scalar behaviour.
        fracHi = fullConfig.getDouble("static sig B.fracHi", 0.0);
        fracHs = fullConfig.getDouble("static sig B.fracHs", 0.0);
        rescale_static = fullConfig.getDouble("rescale static", 1.0);
        vert_efold_static = fullConfig.getDouble("vertical e-folding scale static", 300.0);

        // --- Dynamic B ---
        rescale_dyna = fullConfig.getDouble("rescale dynamic", 1.0);
        vert_efold_dynamic = fullConfig.getDouble("vertical e-folding scale dynamic", 300.0);
        sshMax = fullConfig.getDouble("max ssh", 0.0);
        aiceMax = fullConfig.getDouble("max aice", std::numeric_limits<double>::max());
        hiMax = fullConfig.getDouble("max hi", std::numeric_limits<double>::max());

        // Sea ice thickness and snow thickness are the ratios hi/aice, hs/aice,
        // which are undefined as aice -> 0. Cells below this concentration floor
        // are excluded from the variance stencils and get a zero background
        // error, so that slivers neither generate nor receive an increment.
        // A floor of 0.0 disables the masking (previous behaviour).
        minAice = fullConfig.getDouble("min aice", 0.0);

        // --- Depth dependent decay ---
        efoldRatio = fullConfig.getDouble("min efold depth ratio", 3.0);

        // --- Stencil size/growth ---
        stencilGrowthIterations = fullConfig.getDouble("stencil growth iterations", 2);
        vertBinSize = fullConfig.getDouble("vertical bin size", 1.0);

        // --- Deep floor for T/S ---
        // sigma = sqrt(sigma^2 + (w(z) * floor)^2), w ramping smoothly from 0 at
        // depth - transition to 1 at depth. Zero floors (the default) keep the
        // previous behaviour.
        deepFloorT = fullConfig.getDouble("deep floor.sigT", 0.0);
        deepFloorS = fullConfig.getDouble("deep floor.sigS", 0.0);
        deepFloorDepth = fullConfig.getDouble("deep floor.depth", 1000.0);
        deepFloorTransition = fullConfig.getDouble("deep floor.transition", 500.0);

        // --- T/S climatology for the dynamic component ---
        useClimatology = fullConfig.has("climatology");
        if (useClimatology) {
          climConf = eckit::LocalConfiguration(fullConfig, "climatology");
          climMidDay = climConf.getInt("mid month day", 15);
          climDate = climConf.has("date") ? util::DateTime(climConf.getString("date"))
                                          : cycleDate;
        }

        // --- hi/hs parametric variance ratio limit ---
        // Densities (kg/m^3) default to standard CICE values, but are
        // configurable since they feed into the rmax -> qmax conversion.
        rmax = fullConfig.getDouble("rmax", 3.0);
        rhoIce = fullConfig.getDouble("rho ice", 917.0);
        rhoSnow = fullConfig.getDouble("rho snow", 330.0);
        rhoWater = fullConfig.getDouble("rho water", 1025.0);
    }
    /**
     * @brief Prints the configuration.
     *
     * Logs all configuration parameters with appropriate labels for diagnostics
     * and debugging purposes.
     */
    void print() const {
      oops::Log::debug() << "Background Error Configuration:" << std::endl;
      oops::Log::debug() << "  Cycle date: " << cycleDate << std::endl;
      oops::Log::debug() << "  Variables: " << socaVars << std::endl;
      oops::Log::debug() << "  Max SSH stddev: " << sshMax << std::endl;
      oops::Log::debug() << "  Max sea ice concentration stddev: " << aiceMax << std::endl;
      oops::Log::debug() << "  Max sea ice thickness stddev: " << hiMax << std::endl;
      oops::Log::debug() << "  Min sea ice concentration for hi/hs: " << minAice << std::endl;
      oops::Log::debug() << "  Min depth: " << depthMin << std::endl;
      oops::Log::debug() << "  Dynamic rescale factor: " << rescale_dyna << std::endl;
      oops::Log::debug() << "  Static rescale factor: " << rescale_static << std::endl;
      oops::Log::debug() << "  Static vertical e-folding: " << vert_efold_static << std::endl;
      oops::Log::debug() << "  Dynamic vertical e-folding: " << vert_efold_dynamic << std::endl;
      oops::Log::debug() << "  Min e-folding/depth ratio: " << efoldRatio << std::endl;
      oops::Log::debug() << "  Vertical bin size: " << vertBinSize << std::endl;
      oops::Log::debug() << "  Static stddev (T): " << sigT << std::endl;
      oops::Log::debug() << "  Static stddev (S): " << sigS << std::endl;
      oops::Log::debug() << "  Static stddev (SIC): " << sigSic << std::endl;
      oops::Log::debug() << "  Static stddev (Hi): " << sigHi << std::endl;
      oops::Log::debug() << "  Static stddev (Hs): " << sigHs << std::endl;
      oops::Log::debug() << "  Static fraction (Hi): " << fracHi << std::endl;
      oops::Log::debug() << "  Static fraction (Hs): " << fracHs << std::endl;
      oops::Log::debug() << "  Stencil growth iterations: " << stencilGrowthIterations << std::endl;
      oops::Log::debug() << "  Deep floor (T/S): " << deepFloorT << " / " << deepFloorS
                         << " below " << deepFloorDepth << " m, ramp " << deepFloorTransition
                         << " m" << std::endl;
      oops::Log::debug() << "  T/S climatology for the dynamic component: "
                         << (useClimatology ? climConf.getString("basename", "") : "no")
                         << std::endl;
      oops::Log::debug() << "  Max hi/hs freeboard-increment ratio (rmax): " << rmax << std::endl;
      oops::Log::debug() << "  Ice density (rho ice): " << rhoIce << std::endl;
      oops::Log::debug() << "  Snow density (rho snow): " << rhoSnow << std::endl;
      oops::Log::debug() << "  Water density (rho water): " << rhoWater << std::endl;
    }
};
// -----------------------------------------------------------------------------
/// Mesh with edges and a 1-node halo (moved to gdas_marine_mesh.h, model independent)
using gdasapp::marine::MeshBundle;
using gdasapp::marine::get_neighbors_of_node;

template <typename GEOMETRY>
inline MeshBundle buildMeshConnectivity(const GEOMETRY & geom) {
  return gdasapp::marine::buildMeshConnectivity(geom.functionSpace());
}

// -----------------------------------------------------------------------------

// deepFloorWeight, ClimWeights, climatologyWeights and replaceMissingWithZero are shared with the
// model-generic marine B parameters (utils/marine/gdas_marine_climatology.h)
using gdasapp::marine::deepFloorWeight;
using gdasapp::marine::ClimWeights;
using gdasapp::marine::climatologyWeights;
using gdasapp::marine::replaceMissingWithZero;

// computeLocalGCScale, localMean and the hi/hs variance-ratio clip are shared with the
// model-generic marine B parameters (utils/marine/gdas_marine_stddev_utils.h)
using gdasapp::marine::computeLocalGCScale;
using gdasapp::marine::localMean;
using gdasapp::marine::computeHiHsQmax;
using gdasapp::marine::clipHiHsVariance;
using gdasapp::marine::clipHiHsVarianceRatio;

// -----------------------------------------------------------------------------

/**
 * @brief Read configuration for one monthly climatology file.
 *
 * Copies the `climatology` block, replaces %MM% in `ocn_filename` with the
 * two-digit month and reads it as an increment (read_from_file 3).
 */
inline eckit::LocalConfiguration climatologyFileConfig(const eckit::LocalConfiguration & climConf,
                                                       const int month) {
  eckit::LocalConfiguration conf(climConf);
  conf.set("ocn_filename",
           gdasapp::marine::substituteMonth(climConf.getString("ocn_filename"), month));
  conf.set("read_from_file", 3);
  return conf;
}

}  // namespace utils
}  // namespace diagb
}  // namespace gdasapp

