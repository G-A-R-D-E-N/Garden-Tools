#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

namespace fo4::nif {

HknpPackfile encode_hknp_ragdoll(const HknpSystem& sys);

}
