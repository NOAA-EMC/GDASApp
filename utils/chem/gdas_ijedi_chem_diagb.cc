#include "chem_diagb.h"
#include "ijedi/Traits.h"
#include "mist/base/Run.h"

int main(int argc,  char ** argv) {
  // mist::Run also registers the i-jedi field metadata with mist
  mist::Run<ijedi::Traits> run(argc, argv);
  gdasapp::ChemDiagB<ijedi::Traits> chemdiagb;
  return run.execute(chemdiagb);
}
