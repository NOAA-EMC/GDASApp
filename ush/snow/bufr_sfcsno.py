#!/usr/bin/env python3
import os
import numpy as np
import numpy.ma as ma
import json

import bufr
from bufr.obs_builder import ObsBuilder, add_main_functions, map_path

SFCSNO_MAPPING = map_path('bufr_sfcsno_mapping.yaml')

SFCSNO = 'sfcsno'


class BufrTotalSnowDepthObsBuilder(ObsBuilder):
    def __init__(self):

        map_dict = {SFCSNO: SFCSNO_MAPPING}

        super().__init__(map_dict, log_name=os.path.basename(__file__))

    def create_obs_file(self, input_sfcsno=None, output=None,
                        type='netcdf', append=False):
        from bufr.encoders import netcdf
        FILE_ENCODER_DICT = {'netcdf': netcdf.Encoder}

        comm = bufr.mpi.Comm("world")
        self.log.comm = comm

        input_dict = {}
        if input_sfcsno and os.path.exists(input_sfcsno):
            input_dict[SFCSNO] = input_sfcsno
        else:
            self.log.warning("SFCSNO file missing or not provided. Nothing to process.")
            return None

        container = self.make_obs(comm, input_dict)
        container.gather(comm)

        # Encode the data
        if comm.rank() == 0:
            self.finalize_container(container)
            FILE_ENCODER_DICT[type](self.description).encode(container, output, append)

        self.log.info(f'Return the encoded data')

    def create_obs_group(self, input_sfcsno=None, env=None):

        from pyioda.ioda.Engines.Bufr import Encoder as iodaEncoder

        comm = bufr.mpi.Comm(env["comm_name"])
        self.log.comm = comm

        input_dict = {}
        if input_sfcsno and os.path.exists(input_sfcsno):
            input_dict[SFCSNO] = input_sfcsno
        else:
            self.log.warning("No valid input files found for SFCSN. Nothing to process.")
            return None

        container = self.make_obs(comm, input_dict)
        container.all_gather(comm)

        self.finalize_container(container)

        # Encode the data
        self.log.info(f'Encoding observations to IODA format')
        data = next(iter(iodaEncoder(self.description).encode(container).values()))

        return data

    def make_obs(self, comm, input_dict):

        self.log.info(f'Active mappings: {", ".join([self.map_dict[k] for k in input_dict.keys()])}')

        # Always start with the first available dataset
        first_key = next(iter(input_dict))
        container = bufr.Parser(input_dict[first_key], self.map_dict[first_key]).parse(comm)

        # If both are present, append the second
        for k in input_dict:
            if k != first_key:
                container.append(bufr.Parser(input_dict[k], self.map_dict[k]).parse(comm))

        self.log.debug(f'container list (combined): {container.list()}')

        return container

    def finalize_container(self, container):
        super().finalize_container(container)

        self.log.info(f"Container fields: {container.list()}")

        # Retrieve snow depth observations (mm)
        vals = container.get('totalSnowDepth')

        # Obtain the original observation dimension paths
        paths = container.get_paths('totalSnowDepth')

        self.log.info(f"totalSnowDepth dimension paths: {paths}")

        # Match the NetCDF encoder's float32 _FillValue
        FLOAT_FILL = np.float32(np.finfo(np.float32).max)

        # Initialize QC flags and observation errors
        qflg = np.zeros(vals.shape, dtype=np.int32)
        errs = np.full(vals.shape, 40.0, dtype=np.float32)

        # Identify missing or invalid observations
        values = np.asarray(ma.filled(vals.astype(np.float64), np.nan), dtype=np.float64)
        missing = (ma.getmaskarray(vals) | ~np.isfinite(values) | (np.abs(values) >= 9.0e35))

        # Mark missing observations
        qflg[missing] = 3
        errs[missing] = FLOAT_FILL

        self.log.info(
            f"SFCSNO observations: total={vals.size}, "
            f"valid={np.count_nonzero(~missing)}, "
            f"missing={np.count_nonzero(missing)}"
        )

        # Use unique internal field names
        container.add('totalSnowDepthPreQC', qflg, paths)
        container.add('totalSnowDepthObsError', errs, paths)

        self.log.info(f"Updated container fields: {container.list()}")


add_main_functions(BufrTotalSnowDepthObsBuilder)
