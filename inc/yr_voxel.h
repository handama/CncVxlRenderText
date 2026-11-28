#pragma once

#include <array>
#include <cstdint>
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
		int slope_index;
	};

	constexpr int slope_count = 21;

	struct RampRotation
	{
		float pitch;
		float heading;
	};

	constexpr RampRotation phobos_ramp_rotation(int slope_index)
	{
		// Phobos uses the game's common pitch for ramps 1 through 12 and keeps the steep pitch for 13 through 16.
		constexpr float common_pitch = 0.37238854f;
		constexpr float steep_pitch = 0.51163477f;
		constexpr std::array cardinal = {4.71225023f, 3.1415f, 1.57075f, 0.0f};
		constexpr std::array diagonal = {3.92687511f, 2.35612512f, 0.785375f, 5.49762487f};
		if (slope_index >= 1 && slope_index <= 4)
			return {common_pitch, cardinal[slope_index - 1]};
		if (slope_index >= 5 && slope_index <= 16)
			return {slope_index <= 12 ? common_pitch : steep_pitch, diagonal[(slope_index - 5) % 4]};
		return {};
	}

	constexpr int phobos_fire_angle(int fire_angle)
	{
		// Unlimbo sets BarrelFacing to 0x4000 - FireAngle * 256. YR draws its nearest 32-way facing.
		const auto raw = std::uint16_t(0x4000u - (static_cast<unsigned>(fire_angle) << 8));
		const auto facing = ((raw + 0x400u) >> 11) & 31u;
		return (8 - static_cast<int>(facing)) * 8;
	}

	bool render(std::span<const byte> body, std::span<const vxl_limb_tailer> limbs,
		const hvafile& hva, const vplfile& vpl, const Pose& pose, const Lighting& lighting,
		vxlfile::cache_storage& frame);
	bool render_shadow(std::span<const byte> body, std::span<const vxl_limb_tailer> limbs,
		const hvafile& hva, const Pose& pose, int shadow_index, vxlfile::cache_storage& frame);

	std::array<float, 3> project_light(const std::array<float, 3>& source, const float* projection);
}
