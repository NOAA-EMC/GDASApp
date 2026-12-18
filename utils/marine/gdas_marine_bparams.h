#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <vector>

#include "atlas/field.h"
#include "atlas/functionspace.h"
#include "atlas/functionspace/NodeColumns.h"
#include "atlas/mesh.h"
#include "atlas/mesh/actions/BuildEdges.h"
#include "atlas/mesh/actions/BuildHalo.h"
#include "atlas/util/Earth.h"
#include "atlas/util/Point.h"

#include "eckit/config/LocalConfiguration.h"
#include "eckit/exception/Exceptions.h"

#include "oops/base/Geometry.h"
#include "oops/base/Increment.h"
#include "oops/base/State.h"
#include "oops/base/Variables.h"
#include "oops/generic/gc99.h"
#include "oops/mpi/mpi.h"
#include "oops/runs/Application.h"
#include "oops/util/ConfigFunctions.h"
#include "oops/util/DateTime.h"
#include "oops/util/Logger.h"

#include "gdas_marine_climatology.h"
#include "gdas_marine_mesh.h"
#include "gdas_marine_ocean_utils.h"
#include "gdas_marine_read_nc_interp.h"
#include "gdas_marine_stddev_utils.h"

namespace gdasapp {

/**
 * @brief Marine static-B parameters, independent of the model interface
 *
 * Computes the parameters of the marine static background error covariance on a model
 * geometry, through the generic oops interfaces only, so the same code serves soca and i-jedi.
 *
 * horizontal scales: decorrelation length scales for the horizontal diffusion operator,
 *   rh = 3.57 * clamp(base + rossby mult * rossby_radius, >= min grid mult * sqrt(area),
 *                     [min value, max value])
 *   (3.57 converts a Gaussian sigma to a Gaspari-Cohn half width), optionally tapered to zero
 *   around listed islands. The rossby radius is taken from a geometry field or interpolated
 *   from a rossby radius file.
 *
 * vertical scales: decorrelation length scales, in model layers, for the vertical diffusion
 *   operator, following soca's calc_scales.py: the mixed layer depth is smoothed horizontally
 *   with a Gaussian of width clamp(rossby mult * rossby_radius, >= min grid mult * sqrt(area),
 *   <= max value), converted to a fractional number of layers inside the mixed layer, and
 *   vt(k) = clamp(mixed layer layers - k, min value, max value), 0 in layers thinner than 1 cm.
 *   The smoothing is a diffusion over the model mesh rather than calc_scales.py's i/j Gaussian
 *   filter, so it applies on any geometry (and across the tripolar fold and the dateline).
 *
 * background error stddev: the parametric stddev of soca's SocaDiagB (gdas_soca_diagb.x), the
 *   local variance of the background over a mesh stencil grown by iterative averaging, tapered
 *   with depth and added to a static part, optionally written on an output geometry. As in
 *   SocaDiagB, the T/S moments can optionally come from a monthly climatology interpolated in
 *   time (`climatology:`), and a deep T/S floor can be added in quadrature (`deep floor:`).
 */
template <typename MODEL>
class MarineBParams : public oops::Application {
  typedef oops::Geometry<MODEL>  Geometry_;
  typedef oops::Increment<MODEL> Increment_;
  typedef oops::State<MODEL>     State_;

 public:
  explicit MarineBParams(const eckit::mpi::Comm & comm = oops::mpi::world())
    : Application(comm) {}
  static const std::string classname() {return "gdasapp::MarineBParams";}

  int execute(const eckit::Configuration & fullConfig) const override {
    const Geometry_ geom(eckit::LocalConfiguration(fullConfig, "geometry"), this->getComm());
    const util::DateTime date(fullConfig.getString("date"));

    if (fullConfig.has("horizontal scales")) {
      horizontalScales(geom, date, eckit::LocalConfiguration(fullConfig, "horizontal scales"));
    }
    if (fullConfig.has("vertical scales")) {
      verticalScales(geom, date, eckit::LocalConfiguration(fullConfig, "vertical scales"));
    }
    if (fullConfig.has("background error stddev")) {
      backgroundErrorStddev(geom, date,
                            eckit::LocalConfiguration(fullConfig, "background error stddev"));
    }
    return 0;
  }

 private:
  std::string appname() const override {return "gdasapp::MarineBParams";}

  // Single-level geometry field, or one interpolated from a file onto the geometry
  static atlas::Field rossbyRadius(const Geometry_ & geom, const eckit::Configuration & conf) {
    if (conf.has("geometry field")) {
      return geom.fields().field(conf.getString("geometry field"));
    }
    const std::string var = conf.getString("variable", "rossby_radius");
    return readNcAndInterp(conf.getString("file"), {var}, geom.functionSpace()).field(var);
  }

  void horizontalScales(const Geometry_ & geom, const util::DateTime & date,
                        const eckit::Configuration & conf) const {
    const oops::Variables vars(conf.getStringVector("variables"));
    Increment_ rh(geom, vars, date);

    const atlas::Field rossby =
      rossbyRadius(geom, eckit::LocalConfiguration(conf, "rossby radius"));
    const atlas::Field area = geom.fields().field(conf.getString("area field", "area"));
    const auto rossbyView = atlas::array::make_view<double, 2>(rossby);
    const auto areaView = atlas::array::make_view<double, 2>(area);

    const eckit::LocalConfiguration scales(conf, "scales");
    for (const std::string & name : rh.fieldSet().field_names()) {
      const eckit::LocalConfiguration varConf(scales, name);
      const double base = varConf.getDouble("base value", 0.0);
      const double rossbyMult = varConf.getDouble("rossby mult", 0.0);
      const double minGridMult = varConf.getDouble("min grid mult", 1.0);
      const double minValue = varConf.getDouble("min value", 0.0);
      const double maxValue = varConf.getDouble("max value", std::numeric_limits<double>::max());

      atlas::Field field = rh.fieldSet()[name];
      auto view = atlas::array::make_view<double, 2>(field);
      for (atlas::idx_t jnode = 0; jnode < field.shape(0); ++jnode) {
        double val = base + rossbyMult * rossbyView(jnode, 0);
        if (minGridMult > 0.0) val = std::max(val, std::sqrt(areaView(jnode, 0)) * minGridMult);
        val = std::min(maxValue, val);
        val = std::max(minValue, val);
        val = 3.57 * val;
        for (atlas::idx_t jlev = 0; jlev < field.shape(1); ++jlev) {
          view(jnode, jlev) = val;
        }
      }
    }

    if (conf.has("islands")) {
      taperIslands(geom, eckit::LocalConfiguration(conf, "islands"), rh);
    }

    rh.synchronizeFields();
    rh.write(eckit::LocalConfiguration(conf, "output"));
    oops::Log::test() << "Output horizontal scales: " << rh << std::endl;
  }

  void verticalScales(const Geometry_ & geom, const util::DateTime & date,
                      const eckit::Configuration & conf) const {
    const State_ xb(geom, eckit::LocalConfiguration(conf, "background"));
    const atlas::Field hField =
      xb.fieldSet()[conf.getString("layer thickness variable", "sea_water_cell_thickness")];
    atlas::Field mldField =
      xb.fieldSet()[conf.getString("mixed layer depth variable", "mom6_mld")].clone();
    const auto h = atlas::array::make_view<double, 2>(hField);
    auto mld = atlas::array::make_view<double, 2>(mldField);
    const atlas::idx_t nnodes = hField.shape(0);
    const atlas::idx_t nz = hField.shape(1);

    const auto mask = atlas::array::make_view<double, 2>(
      geom.fields().field(conf.getString("mask field")));
    const auto area = atlas::array::make_view<double, 2>(
      geom.fields().field(conf.getString("area field", "area")));
    const auto rossby = atlas::array::make_view<double, 2>(
      rossbyRadius(geom, eckit::LocalConfiguration(conf, "rossby radius")));

    // horizontal smoothing width, in grid cells
    const eckit::LocalConfiguration smoothing(conf, "smoothing");
    const double rossbyMult = smoothing.getDouble("rossby mult", 1.0);
    const double minGridMult = smoothing.getDouble("min grid mult", 1.0);
    const double maxValue = smoothing.getDouble("max value", std::numeric_limits<double>::max());
    std::vector<double> sigma(nnodes, 0.0);
    std::vector<bool> wet(nnodes);
    for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
      wet[jnode] = mask(jnode, 0) > 0.0;
      if (!wet[jnode]) continue;
      const double dx = std::sqrt(area(jnode, 0));
      // np.clip semantics: the upper bound wins when the bounds cross
      const double hz = std::min(std::max(rossbyMult * rossby(jnode, 0), minGridMult * dx),
                                 maxValue);
      sigma[jnode] = hz / dx;
    }
    MeshSmoother(geom.functionSpace()).smooth(mldField, sigma, wet);

    const double minValue = conf.getDouble("min value");
    const double maxLayers = conf.getDouble("max value");
    const double thin = 0.01;  // layers thinner than this (m) are ignored, as in calc_scales.py
    const std::string outVar = conf.getString("output variable");
    Increment_ vt(geom, oops::Variables({outVar}), date);
    atlas::Field vtField = vt.fieldSet()[outVar];
    ASSERT(vtField.shape(1) == nz);
    auto vtView = atlas::array::make_view<double, 2>(vtField);
    vtView.assign(0.0);
    std::vector<double> layerDepth(nz);
    for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
      if (!wet[jnode]) continue;
      double top = 0.0;
      int maxLevels = 0;
      int mlLevels = 0;
      for (atlas::idx_t jlev = 0; jlev < nz; ++jlev) {
        layerDepth[jlev] = top + 0.5 * h(jnode, jlev);
        top += h(jnode, jlev);
        if (h(jnode, jlev) > thin) {
          ++maxLevels;
          if (layerDepth[jlev] < mld(jnode, 0)) ++mlLevels;
        }
      }
      // last layer in the mixed layer, plus the fraction of the next one above the mld
      const int last = std::min(std::max(mlLevels - 1, 0), static_cast<int>(nz) - 2);
      const double d1 = layerDepth[last];
      const double d2 = layerDepth[last + 1];
      double mlLayers = last + (mld(jnode, 0) - d1) / (d2 - d1);
      mlLayers = std::min(std::max(mlLayers, 1.0), static_cast<double>(maxLevels));
      for (atlas::idx_t jlev = 0; jlev < nz; ++jlev) {
        if (h(jnode, jlev) <= thin) continue;
        vtView(jnode, jlev) = std::min(std::max(mlLayers - jlev, minValue), maxLayers);
      }
    }

    vt.synchronizeFields();
    vt.write(eckit::LocalConfiguration(conf, "output"));
    oops::Log::test() << "Output vertical scales: " << vt << std::endl;
  }

  // Parametric background error stddev, a port of soca's SocaDiagB (utils/soca/diagb): the
  // variance of the background over a 1-ring mesh stencil, grown by repeated local averaging of
  // the first two moments, tapered in depth (GC99) and added to a static part. The stencil, the
  // averaging and the sea-ice treatment follow gdas_soca_diagb.h, with the helpers of
  // gdas_marine_stddev_utils.h, so that soca gives identical results.
  void backgroundErrorStddev(const Geometry_ & geom, const util::DateTime & date,
                             const eckit::Configuration & conf) const {
    const oops::Variables vars(conf.getStringVector("variables"));
    const std::string hVar = conf.getString("layer thickness variable",
                                            "sea_water_cell_thickness");
    const int niter = conf.getInt("stencil growth iterations", 2);
    const double vertBinSize = conf.getDouble("vertical bin size", 1.0);
    const double depthMin = conf.getDouble("min depth", 500.0);
    const double efoldRatio = conf.getDouble("min efold depth ratio", 3.0);
    const double rescaleDyna = conf.getDouble("rescale dynamic", 1.0);
    const double rescaleStatic = conf.getDouble("rescale static", 1.0);
    const double efoldDyna = conf.getDouble("vertical e-folding scale dynamic", 300.0);
    const double efoldStatic = conf.getDouble("vertical e-folding scale static", 300.0);
    const double sshMax = conf.getDouble("max ssh", 0.0);
    // Sea-ice caps and concentration floor (as SocaDiagB): the stddev of aice and hi is capped
    // at `max aice` and `max hi`; hi and hs (hi/aice and hs/aice, undefined as aice -> 0) get no
    // stddev and stay out of the stencils where the background aice is below `min aice`.
    const double aiceMax = conf.getDouble("max aice", std::numeric_limits<double>::max());
    const double hiMax = conf.getDouble("max hi", std::numeric_limits<double>::max());
    const double minAice = conf.getDouble("min aice", 0.0);
    // Clip of the sigma_hi^2/sigma_hs^2 ratio implied by a maximum freeboard-increment ratio
    // rmax (gdas_soca_diagb_utils.h ConfigD)
    const double rmax = conf.getDouble("rmax", 3.0);
    const double rhoIce = conf.getDouble("rho ice", 917.0);
    const double rhoSnow = conf.getDouble("rho snow", 330.0);
    const double rhoWater = conf.getDouble("rho water", 1025.0);
    // Deep floor for T/S (as SocaDiagB): sigma = sqrt(sigma^2 + (w(z) * floor)^2), w ramping
    // smoothly from 0 at depth - transition to 1 at depth. Zero floors (the default) keep the
    // previous behaviour.
    const std::map<std::string, double> deepFloor = {
      {"sea_water_potential_temperature", conf.getDouble("deep floor.sigT", 0.0)},
      {"sea_water_salinity", conf.getDouble("deep floor.sigS", 0.0)}};
    const double deepFloorDepth = conf.getDouble("deep floor.depth", 1000.0);
    const double deepFloorTransition = conf.getDouble("deep floor.transition", 500.0);
    // Static stddev; for hi and hs, frac * |background| floored by sigHi/sigHs when the
    // fraction is non-zero (SocaDiagB)
    const eckit::LocalConfiguration staticSigConf(conf, "static sig B");
    const std::map<std::string, double> staticSig = {
      {"sea_water_potential_temperature", staticSigConf.getDouble("sigT", 0.5)},
      {"sea_water_salinity", staticSigConf.getDouble("sigS", 0.1)},
      {"sea_ice_area_fraction", staticSigConf.getDouble("sigSic", 0.01)},
      {"sea_ice_thickness", staticSigConf.getDouble("sigHi", 0.1)},
      {"sea_ice_snow_thickness", staticSigConf.getDouble("sigHs", 0.01)}};
    const std::map<std::string, double> staticFrac = {
      {"sea_ice_thickness", staticSigConf.getDouble("fracHi", 0.0)},
      {"sea_ice_snow_thickness", staticSigConf.getDouble("fracHs", 0.0)}};

    const State_ xb(geom, eckit::LocalConfiguration(conf, "background"));

    // Mesh with edges and a 1-node halo, as in gdas_soca_diagb_utils.h::buildMeshConnectivity
    atlas::Mesh mesh = atlas::functionspace::NodeColumns(geom.functionSpace()).mesh();
    atlas::mesh::actions::build_edges(mesh);
    atlas::mesh::actions::build_node_to_edge_connectivity(mesh);
    atlas::mesh::actions::build_halo(mesh, 1);
    const atlas::functionspace::NodeColumns nodeColumns(mesh, atlas::option::halo(1));
    const auto & node2edge = mesh.nodes().edge_connectivity();
    const auto & edge2node = mesh.edges().node_connectivity();
    const auto ghost = atlas::array::make_view<int, 1>(nodeColumns.ghost());

    atlas::FieldSet bkg;
    for (const auto & var : vars) bkg.add(xb.fieldSet()[var.name()].clone());

    // Optional T/S climatology for the dynamic component (SocaDiagB step 3b): the moments of T
    // and S are computed from the monthly climatology interpolated to the cycle, which cannot
    // feed back on itself through cycling the way the background does. Layer thicknesses, SSH
    // and ice still come from the background.
    if (conf.has("climatology")) {
      climatologyTS(geom, date, eckit::LocalConfiguration(conf, "climatology"), bkg);
    }
    nodeColumns.haloExchange(bkg[hVar]);
    const auto h = atlas::array::make_view<const double, 2>(bkg[hVar]);
    const atlas::idx_t nnodes = h.shape(0);
    const atlas::idx_t nz = h.shape(1);
    ASSERT(nnodes == nodeColumns.size());

    // Layer-centre depth and bathymetry
    atlas::array::ArrayT<double> depthArray(nnodes, nz), bathyArray(nnodes, 1);
    auto depthView = atlas::array::make_view<double, 2>(depthArray);
    auto bathyView = atlas::array::make_view<double, 2>(bathyArray);
    gdasapp::utils::computeDepthAndBathymetry(atlas::array::make_view<double, 2>(bkg[hVar]),
                                              depthView, bathyView);
    const auto depth = atlas::array::make_view<const double, 2>(depthArray);
    const auto bathy = atlas::array::make_view<const double, 2>(bathyArray);

    // 1-ring neighbours (the node itself first)
    std::vector<std::vector<int>> neighbours(nnodes);
    for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
      neighbours[jnode] = gdasapp::marine::get_neighbors_of_node(mesh, node2edge, edge2node, jnode);
    }

    // Sea-ice concentration floor (SocaDiagB step 7a): mask of the nodes where hi and hs are
    // defined. aice itself is left unmasked, so the analysis can still move the ice edge.
    const std::string aiceVar = "sea_ice_area_fraction";
    const bool hasAice = vars.has(aiceVar);
    const bool useAiceFloor = hasAice && minAice > 0.0;
    const std::vector<int> noMask;
    std::vector<int> aiceMask;
    if (hasAice) nodeColumns.haloExchange(bkg[aiceVar]);
    if (useAiceFloor) {
      const auto aiceBkg = atlas::array::make_view<const double, 2>(bkg[aiceVar]);
      aiceMask.assign(nnodes, 0);
      for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
        aiceMask[jnode] = aiceBkg(jnode, 0) >= minAice ? 1 : 0;
      }
    }

    Increment_ stddev(geom, vars, date);
    atlas::FieldSet stddevFs;
    stddev.toFieldSet(stddevFs);
    for (const auto & var : vars) {
      const std::string name = var.name();
      const bool isIceVar = name == aiceVar || name == "sea_ice_thickness"
                            || name == "sea_ice_snow_thickness";
      const bool isRatioIceVar = name == "sea_ice_thickness" || name == "sea_ice_snow_thickness";
      const std::vector<int> & varMask = (useAiceFloor && isRatioIceVar) ? aiceMask : noMask;
      const atlas::Field xbField = bkg[name];
      const auto xbView = atlas::array::make_view<const double, 2>(xbField);
      atlas::Field sumField = xbField.clone();
      atlas::Field sum2Field = xbField.clone();
      auto sum = atlas::array::make_view<double, 2>(sumField);
      auto sum2 = atlas::array::make_view<double, 2>(sum2Field);
      for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
        for (atlas::idx_t jlev = 0; jlev < xbField.shape(1); ++jlev) {
          sum2(jnode, jlev) = xbView(jnode, jlev) * xbView(jnode, jlev);
        }
      }

      if (name != hVar) {
        for (int iter = 0; iter < niter; ++iter) {
          nodeColumns.haloExchange(sumField);
          nodeColumns.haloExchange(sum2Field);
          const atlas::Field sumCopyField = sumField.clone();
          const atlas::Field sum2CopyField = sum2Field.clone();
          const auto sumCopy = atlas::array::make_view<const double, 2>(sumCopyField);
          const auto sum2Copy = atlas::array::make_view<const double, 2>(sum2CopyField);
          for (atlas::idx_t jlev = 0; jlev < xbField.shape(1); ++jlev) {
            for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
              if (ghost(jnode) > 0) continue;
              gdasapp::marine::localMean(jnode, jlev, neighbours[jnode], h, sumCopy, sum, depth,
                                         vertBinSize, depthMin, varMask);
              gdasapp::marine::localMean(jnode, jlev, neighbours[jnode], h, sum2Copy, sum2, depth,
                                         vertBinSize, depthMin, varMask);
            }
          }
        }
        nodeColumns.haloExchange(sumField);
        nodeColumns.haloExchange(sum2Field);
      }

      // variance from the moments, kept positive; then stddev, vertical taper, static part,
      // deep floor, caps and the sea-ice concentration floor
      auto out = atlas::array::make_view<double, 2>(stddevFs[name]);
      const auto sigIt = staticSig.find(name);
      const double sig = sigIt != staticSig.end() ? sigIt->second : 0.0;
      const auto fracIt = staticFrac.find(name);
      const double frac = fracIt != staticFrac.end() ? fracIt->second : 0.0;
      // the static part of the ice variables only applies where there is ice
      const bool maskStaticByAice = isIceVar && hasAice;
      const auto aiceBkg = atlas::array::make_view<const double, 2>(
                             maskStaticByAice ? bkg[aiceVar] : xbField);
      const auto floorIt = deepFloor.find(name);
      const double floor = floorIt != deepFloor.end() ? floorIt->second : 0.0;
      for (atlas::idx_t jnode = 0; jnode < nnodes; ++jnode) {
        for (atlas::idx_t jlev = 0; jlev < out.shape(1); ++jlev) {
          double dyna = std::sqrt(std::max(sum2(jnode, jlev) - sum(jnode, jlev) * sum(jnode, jlev),
                                           1e-10));
          if (name != hVar && bathy(jnode, 0) > 0.0) {
            const double z = depth(jnode, jlev);
            const double dynEfold = gdasapp::marine::computeLocalGCScale(bathy(jnode, 0),
                                                                         efoldDyna, efoldRatio);
            const double statEfold = gdasapp::marine::computeLocalGCScale(bathy(jnode, 0),
                                                                          efoldStatic, efoldRatio);
            dyna *= rescaleDyna * oops::gc99(z / dynEfold);
            double stat = frac > 0.0 ? std::max(frac * std::abs(xbView(jnode, jlev)), sig) : sig;
            stat *= rescaleStatic * oops::gc99(z / statEfold);
            if (maskStaticByAice && aiceBkg(jnode, jlev) <= 0.0) stat = 0.0;
            dyna += stat;
            if (floor > 0.0 && h(jnode, jlev) > 0.1) {
              const double f = floor * gdasapp::marine::deepFloorWeight(z, deepFloorDepth,
                                                                        deepFloorTransition);
              dyna = std::sqrt(dyna * dyna + f * f);
            }
            if (name == "sea_surface_height_above_geoid") dyna = std::min(dyna, sshMax);
            if (name == aiceVar) dyna = std::min(dyna, aiceMax);
            if (name == "sea_ice_thickness") dyna = std::min(dyna, hiMax);
            if (useAiceFloor && isRatioIceVar && aiceMask[jnode] == 0) dyna = 0.0;
          }
          out(jnode, jlev) = dyna;
        }
      }
    }

    // Clip of the hi/hs stddev ratio, on the full stddev (SocaDiagB step 9b)
    if (vars.has("sea_ice_thickness") && vars.has("sea_ice_snow_thickness")) {
      const double qmax = gdasapp::marine::computeHiHsQmax(rmax, rhoIce, rhoSnow, rhoWater);
      auto sigmaHi = atlas::array::make_view<double, 2>(stddevFs["sea_ice_thickness"]);
      auto sigmaHs = atlas::array::make_view<double, 2>(stddevFs["sea_ice_snow_thickness"]);
      gdasapp::marine::clipHiHsVarianceRatio(sigmaHi, sigmaHs, qmax);
    }
    stddev.fromFieldSet(stddevFs);
    stddev.synchronizeFields();

    if (conf.has("output geometry")) {
      const Geometry_ geomOut(eckit::LocalConfiguration(conf, "output geometry"), this->getComm());
      Increment_ stddevOut(geomOut, stddev);
      stddevOut.write(eckit::LocalConfiguration(conf, "output"));
      oops::Log::test() << "Output background error stddev: " << stddevOut << std::endl;
    } else {
      stddev.write(eckit::LocalConfiguration(conf, "output"));
      oops::Log::test() << "Output background error stddev: " << stddev << std::endl;
    }
  }

  // Replaces the T and S of bkg with the monthly climatology interpolated linearly in time to
  // `date` (or to the climatology `date`), as SocaDiagB. The monthly files are read through the
  // model io from the climatology block, with %MM% replaced by the two-digit month.
  static void climatologyTS(const Geometry_ & geom, const util::DateTime & date,
                            const eckit::LocalConfiguration & climConf, atlas::FieldSet & bkg) {
    const util::DateTime climDate = climConf.has("date")
                                    ? util::DateTime(climConf.getString("date")) : date;
    const auto w = gdasapp::marine::climatologyWeights(climDate,
                                                       climConf.getInt("mid month day", 15));
    oops::Variables tsVars;
    for (const std::string var : {"sea_water_potential_temperature", "sea_water_salinity"}) {
      if (bkg.has(var)) tsVars.push_back(var);
    }
    if (tsVars.size() == 0) {
      oops::Log::warning() << "MarineBParams: climatology requested without T or S, ignored"
                           << std::endl;
      return;
    }
    const auto monthConf = [&climConf](const int month) {
      eckit::LocalConfiguration monthConfig(climConf);
      const std::string mm = (month < 10 ? "0" : "") + std::to_string(month);
      util::seekAndReplace(monthConfig, "%MM%", mm);
      return monthConfig;
    };
    Increment_ clim(geom, tsVars, date);
    clim.read(monthConf(w.month1));
    clim *= w.w1;
    Increment_ clim2(geom, tsVars, date);
    clim2.read(monthConf(w.month2));
    clim.axpy(w.w2, clim2, false);
    atlas::FieldSet climFs;
    clim.toFieldSet(climFs);
    gdasapp::marine::replaceMissingWithZero(climFs, tsVars);
    for (const auto & var : tsVars) {
      auto dst = atlas::array::make_view<double, 2>(bkg[var.name()]);
      const auto src = atlas::array::make_view<const double, 2>(climFs[var.name()]);
      ASSERT(dst.shape(0) == src.shape(0) && dst.shape(1) == src.shape(1));
      for (atlas::idx_t jnode = 0; jnode < dst.shape(0); ++jnode) {
        for (atlas::idx_t jlev = 0; jlev < dst.shape(1); ++jlev) {
          dst(jnode, jlev) = src(jnode, jlev);
        }
      }
    }
    oops::Log::info() << "MarineBParams: T/S from climatology at " << climDate
                      << ": " << w.w1 << " x month " << w.month1 << " + " << w.w2
                      << " x month " << w.month2 << std::endl;
  }

  // Reduce the scales to zero around islands too small for the model grid to resolve
  static void taperIslands(const Geometry_ & geom, const eckit::Configuration & conf,
                           Increment_ & rh) {
    const std::vector<double> lons = conf.getDoubleVector("lon");
    const std::vector<double> lats = conf.getDoubleVector("lat");
    ASSERT(lons.size() == lats.size());
    // float, as in soca::SetCorScales, so tapered values are reproduced exactly
    const float scale = conf.getFloat("scale");
    const auto lonlat = atlas::array::make_view<double, 2>(geom.functionSpace().lonlat());
    for (size_t jisl = 0; jisl < lons.size(); ++jisl) {
      const atlas::PointLonLat point(lons[jisl], lats[jisl]);
      oops::Log::info() << "Island location: " << point << std::endl;
      for (const std::string & name : rh.fieldSet().field_names()) {
        atlas::Field field = rh.fieldSet()[name];
        auto view = atlas::array::make_view<double, 2>(field);
        for (atlas::idx_t jnode = 0; jnode < field.shape(0); ++jnode) {
          const atlas::PointLonLat p1(lonlat(jnode, 0), lonlat(jnode, 1));
          const double d = atlas::util::Earth::distance(point, p1) / 1000.0;
          for (atlas::idx_t jlev = 0; jlev < field.shape(1); ++jlev) {
            view(jnode, jlev) *= (1.0 - oops::gc99(d / scale));
          }
        }
      }
    }
  }
};

}  // namespace gdasapp
