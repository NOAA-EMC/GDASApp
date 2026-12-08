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


add_main_functions(BufrTotalSnowDepthObsBuilder)
