#include "core/vr_state.h"

namespace beyond {

VrState& VrState::get() {
    static VrState state;
    return state;
}

}  // namespace beyond
