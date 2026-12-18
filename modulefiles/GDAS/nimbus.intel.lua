help([[
Load environment for running the GDAS application with Intel compilers and MPI.
]])

local pkgName    = myModuleName()
local pkgVersion = myModuleVersion() or "1.0"
local pkgNameVer = myModuleFullName()

local stack_intel_mpi_ver=os.getenv("stack_intel_mpi_ver") or "2021.18"
local mkl_ver=os.getenv("mkl_ver") or "2023.2.0"
local pmix_ver=os.getenv("pmix_ver") or "5.0.11"
local cmake_ver=os.getenv("cmake_ver") or "3.31.11"
local python_ver=os.getenv("python_ver") or "3.11.15"
local sqlite_ver=os.getenv("sqlite_ver") or "3.53.1"
local util_linux_uuid_ver=os.getenv("util_linux_uuid_ver") or "2.41"
local zlib_ver=os.getenv("zlib_ver") or "1.3.2"
local nghttp2_ver=os.getenv("nghttp2_ver") or "1.67.1"
local git_ver=os.getenv("git_ver") or "2.53.0"
local git_lfs_ver=os.getenv("git_lfs_ver") or "3.7.1"
local zstd_ver=os.getenv("zstd_ver") or "1.5.7"
local gettext_ver=os.getenv("gettext_ver") or "1.0"
local curl_ver=os.getenv("curl_ver") or "8.20.0"
local hdf5_ver=os.getenv("hdf5_ver") or "1.14.5"
local parallel_netcdf_ver=os.getenv("parallel_netcdf_ver") or "1.12.3"
local netcdf_c_ver=os.getenv("netcdf_c_ver") or "4.9.2"
local nccmp_ver=os.getenv("nccmp_ver") or "1.9.0.1"
local netcdf_fortran_ver=os.getenv("netcdf_fortran_ver") or "4.6.1"
local nco_ver=os.getenv("nco_ver") or "5.3.9"
local parallelio_ver=os.getenv("parallelio_ver") or "2.6.2"
local wget_ver=os.getenv("wget_ver") or "1.25.0"
local boost_ver=os.getenv("boost_ver") or "1.90.0"
local ecbuild_ver=os.getenv("ecbuild_ver") or "3.12.0"
local eccodes_ver=os.getenv("eccodes_ver") or "2.33.0"
local eigen_ver=os.getenv("eigen_ver") or "3.4.0"
local openblas_ver=os.getenv("openblas_ver") or "0.3.33"
local eckit_ver=os.getenv("eckit_ver") or "1.32.3"
local fckit_ver=os.getenv("fckit_ver") or "0.14.1"
local fms_ver=os.getenv("fms_ver") or "2024.03-gfs-constants"
local python_venv_ver=os.getenv("python_venv_ver") or "1.0"
local py_pyyaml_ver=os.getenv("py_pyyaml_ver") or "6.0.3"
local glibc_ver=os.getenv("glibc_ver") or "2.34"
local esmf_ver=os.getenv("esmf_ver") or "8.8.0"
local ecmwf_atlas_ver=os.getenv("ecmwf_atlas_ver") or "0.44.1-extraopts"
local sp_ver=os.getenv("sp_ver") or "2.5.0"
local ip_ver=os.getenv("ip_ver") or "5.4.0"
local gsl_lite_ver=os.getenv("gsl_lite_ver") or "0.41.0"
local libjpeg_ver=os.getenv("libjpeg_ver") or "3.1.3"
local krb5_ver=os.getenv("krb5_ver") or "1.22.2"
local libtirpc_ver=os.getenv("libtirpc_ver") or "1.3.7"
local hdf_ver=os.getenv("hdf_ver") or "4.2.15"
local jedi_cmake_ver=os.getenv("jedi_cmake_ver") or "1.4.0"
local libpng_ver=os.getenv("libpng_ver") or "1.6.55"
local udunits_ver=os.getenv("udunits_ver") or "2.2.28"
local ncview_ver=os.getenv("ncview_ver") or "2.1.9"
local netcdf_cxx4_ver=os.getenv("netcdf_cxx4_ver") or "4.3.1"
local json_ver=os.getenv("json_ver") or "3.12.0"
local py_setuptools_ver=os.getenv("py_setuptools_ver") or "73.0.1"
local py_numpy_ver=os.getenv("py_numpy_ver") or "1.26.4"
local bufr_ver=os.getenv("bufr_ver") or "12.3.0"
local py_markupsafe_ver=os.getenv("py_markupsafe_ver") or "3.0.2"
local py_jinja2_ver=os.getenv("py_jinja2_ver") or "3.1.6"
local py_cftime_ver=os.getenv("py_cftime_ver") or "1.6.4"
local py_certifi_ver=os.getenv("py_certifi_ver") or "2026.2.25"
local py_netcdf4_ver=os.getenv("py_netcdf4_ver") or "1.7.2"
local py_pybind11_ver=os.getenv("py_pybind11_ver") or "3.0.2"
local py_pycodestyle_ver=os.getenv("py_pycodestyle_ver") or "2.14.0"
local py_scipy_ver=os.getenv("py_scipy_ver") or "1.17.1"
local py_six_ver=os.getenv("py_six_ver") or "1.17.0"
local py_python_dateutil_ver=os.getenv("py_python_dateutil_ver") or "2.9.0.post0"
local py_pandas_ver=os.getenv("py_pandas_ver") or "3.0.3"
local py_packaging_ver=os.getenv("py_packaging_ver") or "26.2"
local py_xarray_ver=os.getenv("py_xarray_ver") or "2022.3.0"
local py_f90nml_ver=os.getenv("py_f90nml_ver") or "1.4.3"
local py_pip_ver=os.getenv("py_pip_ver") or "26.1"
local py_click_ver=os.getenv("py_click_ver") or "8.1.8"

prepend_path("MODULEPATH", "/opt/intel/oneapi/mpi/2021.18/etc/modulefiles/mpi")
prepend_path("MODULEPATH", "/lfs-c1b/work/alexander_richert/stack/spack-stack/envs/nco-core-gcc-11.5.0/modules_flat/Core")
prepend_path("MODULEPATH", "/lfs-c1b/work/alexander_richert/stack/spack-stack/envs/nco-sci-oneapi-2026.1.0/modules_flat/Core")

load(pathJoin("mpi", stack_intel_mpi_ver))
load(pathJoin("mkl", mkl_ver))

load(pathJoin("pmix", pmix_ver))

load(pathJoin("cmake", cmake_ver))
load(pathJoin("glibc", glibc_ver))
load(pathJoin("zlib", zlib_ver))
load("antlr/2.7.7")
load("gsl/2.8")
load(pathJoin("udunits", udunits_ver))
load(pathJoin("libjpeg", libjpeg_ver))
load("jasper/4.2.8")
load(pathJoin("libpng", libpng_ver))
load(pathJoin("openblas", openblas_ver))
load(pathJoin("eigen", eigen_ver))
load(pathJoin("eckit", eckit_ver))
load(pathJoin("gettext", gettext_ver))
load(pathJoin("krb5", krb5_ver))
load(pathJoin("libtirpc", libtirpc_ver))
load(pathJoin("hdf", hdf_ver))
load("libyaml/0.2.5")
load(pathJoin("nghttp2", nghttp2_ver))
load(pathJoin("sqlite", sqlite_ver))
load(pathJoin("util-linux-uuid", util_linux_uuid_ver))
load(pathJoin("python", python_ver))

load(pathJoin("git", git_ver))
load(pathJoin("git-lfs", git_lfs_ver))

load(pathJoin("zstd", zstd_ver))
load(pathJoin("curl", curl_ver))
load(pathJoin("hdf5", hdf5_ver))
load(pathJoin("parallel-netcdf", parallel_netcdf_ver))
load(pathJoin("netcdf-c", netcdf_c_ver))
load(pathJoin("nccmp", nccmp_ver))
load(pathJoin("netcdf-fortran", netcdf_fortran_ver))
load("antlr/2.7.7")
load("gsl/2.8")
load(pathJoin("udunits", udunits_ver))
load(pathJoin("nco", nco_ver))
load(pathJoin("parallelio", parallelio_ver))
load(pathJoin("wget", wget_ver))
load(pathJoin("boost", boost_ver))
load(pathJoin("ecbuild", ecbuild_ver))
load(pathJoin("eccodes", eccodes_ver))
load(pathJoin("eigen", eigen_ver))
load(pathJoin("openblas", openblas_ver))
load(pathJoin("eckit", eckit_ver))
load(pathJoin("fckit", fckit_ver))
load(pathJoin("fms", fms_ver))
load(pathJoin("python-venv", python_venv_ver))
load(pathJoin("py-pyyaml", py_pyyaml_ver))
load(pathJoin("glibc", glibc_ver))
load(pathJoin("esmf", esmf_ver))
load("fftw/3.3.10")
load("fiat/1.6.1")
load("ectrans/1.7.0")
load("qhull/2020.2")
load(pathJoin("ecmwf-atlas", ecmwf_atlas_ver))
load(pathJoin("sp", sp_ver))
load(pathJoin("ip", ip_ver))
load(pathJoin("gsl-lite", gsl_lite_ver))
load(pathJoin("libjpeg", libjpeg_ver))
load(pathJoin("krb5", krb5_ver))
load(pathJoin("libtirpc", libtirpc_ver))
load(pathJoin("hdf", hdf_ver))
load(pathJoin("jedi-cmake", jedi_cmake_ver))
load(pathJoin("libpng", libpng_ver))
load(pathJoin("udunits", udunits_ver))
load(pathJoin("ncview", ncview_ver))
load(pathJoin("netcdf-cxx4", netcdf_cxx4_ver))
load(pathJoin("json", json_ver))
--load("crtm/3.1.2")
--load("crtm-fix/3.1.2.0")
-- Do not load prod_util when running ecflow
--local is_ecf = os.getenv("ECF_JOB") ~= nil
--if not is_ecf then
--    load("prod_util/2.0.14")
--end

load(pathJoin("py-setuptools", py_setuptools_ver))
load(pathJoin("py-numpy", py_numpy_ver))
load(pathJoin("bufr", bufr_ver))

load(pathJoin("py-markupsafe", py_markupsafe_ver))
load(pathJoin("py-jinja2", py_jinja2_ver))
load(pathJoin("py-cftime", py_cftime_ver))
load(pathJoin("py-certifi", py_certifi_ver))
load(pathJoin("py-netcdf4", py_netcdf4_ver))
load(pathJoin("py-pybind11", py_pybind11_ver))
load(pathJoin("py-pycodestyle", py_pycodestyle_ver))
load(pathJoin("py-scipy", py_scipy_ver))

load(pathJoin("py-six", py_six_ver))
load(pathJoin("py-python-dateutil", py_python_dateutil_ver))
load(pathJoin("py-pandas", py_pandas_ver))
load(pathJoin("py-packaging", py_packaging_ver))
load(pathJoin("py-xarray", py_xarray_ver))
load(pathJoin("py-f90nml", py_f90nml_ver))
load(pathJoin("py-pip", py_pip_ver))
load(pathJoin("py-click", py_click_ver))

setenv("CC","mpiicx")
setenv("CXX","mpiicpx")
setenv("FC","mpiifx")
setenv("I_MPI_CC", "icx")
setenv("I_MPI_CXX", "icpx")
setenv("I_MPI_F90", "ifx")

local mpiexec = '/usr/bin/srun'
local mpinproc = '-n'
setenv('MPIEXEC_EXEC', mpiexec)
setenv('MPIEXEC_NPROC', mpinproc)

setenv("CRTM_FIX","/lfs-c1a/home/russ_treadon_hpc_noaa_gov/GDASApp/fix/crtm/2.4.0")
setenv("GDASAPP_TESTDATA","/lfs-c1a/home/russ_treadon_hpc_noaa_gov/GDASApp/testdata")
setenv("GDASAPP_UNIT_TEST_DATA_PATH", "/lfs-c1a/home/russ_treadon_hpc_noaa_gov/GDASApp/unittestdata")

whatis("Name: ".. pkgName)
whatis("Version: ".. pkgVersion)
whatis("Category: GDASApp")
whatis("Description: Load all libraries needed for GDASApp")
