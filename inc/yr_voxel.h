#pragma once

#include <array>
#include <optional>
#include <span>

#include "vxlfile.h"

namespace thomas::yr_voxel
{
	struct Lighting
	{
		bool fixed = false;
		std::optional<std::array<float, 3>> source;

		bool operator==(const Lighting&) const = default;
	};

	struct Pose
	{
		size_t facing;
		size_t facing_count;
		int forward, left, height;
		int fire_angle;
		float tilt_angle, tilt_direction;
		bool depth;
	};

	bool render(std::span<const byte> body, std::span<const vxl_limb_tailer> limbs,
		const hvafile& hva, const vplfile& vpl, const Pose& pose, const Lighting& lighting,
		vxlfile::cache_storage& frame);
	bool render_shadow(std::span<const byte> body, std::span<const vxl_limb_tailer> limbs,
		const hvafile& hva, const Pose& pose, int shadow_index, vxlfile::cache_storage& frame);

	std::array<float, 3> project_light(const std::array<float, 3>& source, const float* projection);
}
