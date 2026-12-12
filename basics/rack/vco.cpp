// Fundamental's VCO (built from its source without the panel code: core/rack-compat/strip.py), as the BASICS module.
#include "up/gen_VCO.cpp"

#include "cm/hosted.h"
#include "cm/registry.h"

namespace cm {
std::unique_ptr<Module> makeBasicsVco()
{
	// the module's own parameter / input / output numbers (its enums), our names (tools/cards.py)
	return (new Hosted(make_VCO(), "VCO",
	    Hosted::Names{{2, "FREQ"}, {5, "PW"}, {4, "FM"}, {6, "PW CV"}, {7, "FM MODE"}, {1, "SYNC MODE"}},
	    Hosted::Names{{1, "FM IN"}, {0, "V/OCT"}, {2, "SYNC IN"}, {3, "PW IN"}},
	    Hosted::Names{{0, "SIN"}, {1, "TRI"}, {2, "SAW"}, {3, "SQR"}}))->tuned({"FREQ"});
}
} // namespace cm
