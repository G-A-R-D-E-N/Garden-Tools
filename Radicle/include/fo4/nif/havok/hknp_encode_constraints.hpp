#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"

#include <cstddef>
#include <vector>

namespace fo4::nif {

struct HknpPositionMotor {
  float tau{0.8f};
  float damping{1.0f};
  float proportional_recovery_velocity{5.0f};
  float constant_recovery_velocity{0.2f};
};

std::vector<std::byte> encode_ragdoll_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_limited_hinge_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_ball_and_socket_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_prismatic_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_breakable_constraint(const HknpConstraint& constraint);
std::vector<std::byte> encode_position_motor(const HknpPositionMotor& motor);

}
