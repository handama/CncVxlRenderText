#include "yr_voxel.h"

#if defined(_MSC_VER) && defined(_M_IX86)

// Phobos evaluates its rules vector with SSE2 before the game's x87 lighting routine.
std::array<float, 3> thomas::yr_voxel::project_light(const std::array<float, 3>& source, const float* projection)
{
	const double magnitude = std::sqrt(double(source[0]) * source[0]
		+ double(source[1]) * source[1] + double(source[2]) * source[2]);
	const float x = magnitude > 0 ? float(source[0] / magnitude) : 0.0f;
	const float y = magnitude > 0 ? float(source[1] / magnitude) : 0.0f;
	const float z = magnitude > 0 ? float(source[2] / magnitude) : 0.0f;
	return {
		projection[0] * x + projection[1] * y + projection[2] * z + projection[3],
		projection[4] * x + projection[5] * y + projection[6] * z + projection[7],
		projection[8] * x + projection[9] * y + projection[10] * z + projection[11]
	};
}

#endif
