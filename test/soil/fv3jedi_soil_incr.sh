#!/bin/bash
set -e
################################################
YY=2022
MM=05
DD=15
HH=12
FILEDATE=$YY$MM$DD.${HH}0000
RES=96

project_binary_dir=$1
project_source_dir=$2

GYMD=$(date +%Y%m%d -d "$YY$MM$DD $HH - 6 hours")
GHR=$(date +%H -d "$YY$MM$DD $HH - 6 hours")

# Set HOMEglobal here if running GDASApp outside of GW
#HOMEglobal=
HOMEglobal=${HOMEglobal:-$project_source_dir/../../}
EXECDIR=$project_source_dir/build/bin   #${CMAKE_BINARY_DIR}/bin
WORKDIR=$project_binary_dir/test/testrun
RSTDIR=$GDASAPP_TESTDATA/soil/bkg
INCDIR=$GDASAPP_TESTDATA/soil/inc

# Detect machine
#source "${HOMEglobal}/ush/detect_machine.sh"
source "${project_source_dir}/ush/detect_machine.sh"

# Set up the PYTHONPATH to include wxflow from HOMEglobal
if [[ -d "${HOMEglobal}/sorc/wxflow/src" ]]; then
    PYTHONPATH="${PYTHONPATH:+${PYTHONPATH}:}${HOMEglobal}/sorc/wxflow/src"
fi

# Set python path for workflow utilities and tasks
wxflowPATH="${HOMEglobal}/ush/python"
PYTHONPATH="${PYTHONPATH:+${PYTHONPATH}:}${wxflowPATH}"
export PYTHONPATH

# Export library path
export LD_LIBRARY_PATH="$LD_LIBRARY_PATH:${HOMEglobal}/lib"

# stage restarts
# stage increments
#if [[ -e $WORKDIR ]]; then
#  rm -rf $WORKDIR
#fi
#if [[ ! -e $WORKDIR ]]; then
#    mkdir -p $WORKDIR
#    ln -s RSTDIR $WORKDIR/bkg
#    ln -s INCDIR $WORKDIR/inc
#    mkdir $WORKDIR/anl
#fi
cd $WORKDIR

# ToDO: add template parsing to produce fv3jedi_soil_incr.yaml
# for now using exising .yaml 

echo 'do_snowDA: calling fv3jedi add soil ncrement'

# Create script to run executable
runsh="./apply_incr.sh"
cat <<EOF > $runsh
#!/bin/bash
set -ex
# Set APRUN for machine
APRUN="srun -n 6"
if [[ ${MACHINE_ID} == 'wcoss2' ]]; then
   APRUN="mpiexec -n 6"
fi

# Run executable
\${APRUN} ${EXECDIR}/fv3jedi_soil_incr.x fv3jedi_soil_incr.yaml > soilinc.erlog 2>&1
EOF
chmod 755 $runsh

# Create yaml with job configuration
memory="8Gb"
if [[ ${MACHINE_ID} == "gaeac6" ]]; then
    memory=0
fi
submitsh="./submit.sh"
config_yaml="./config.yaml"
cat <<EOF > ${config_yaml}
machine: ${MACHINE_ID}
homegfs: ${HOMEglobal}
job_name: apply_jedi_incr
walltime: "00:30:00"
nodes: 1
ntasks_per_node: 6
threads_per_task: 1
memory: ${memory}
command: ${runsh}
filename: ${submitsh}
EOF


# Create submission script
${project_source_dir}/test/workflow/generate_job_script.py ${config_yaml}
SCHEDULER=$(echo `grep SCHEDULER ${$project_source_dir}/test/workflow/hosts/${MACHINE_ID}.yaml | cut -d":" -f2` | tr -d ' ')

# Submit script
if [[ $SCHEDULER = 'slurm' ]]; then
    sbatch --export=ALL --wait ${submitsh}
elif [[ $SCHEDULER = 'pbspro' ]]; then
    qsub -V -W block=true ${submitsh}
else
    echo "UNKOWN SCHEDULER $SCHEDULER"
fi
rc=$?

exit $rc

