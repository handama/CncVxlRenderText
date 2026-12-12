#include "yr_voxel.h"

#if defined(_MSC_VER) && defined(_M_IX86)

#include "vplfile.h"
#include "yr_voxel_tables.h"

#include <bit>

namespace thomas::yr_voxel
{
namespace
{
	constexpr int buffer_size = 256;
	constexpr double radians_per_degree = 0.017453292519943295;
	constexpr double full_turn = 2.0 * D3DX_PI;

	class ScopedFpuControl
	{
		unsigned short original;

	public:
		ScopedFpuControl()
		{
			unsigned short previous;
			const unsigned short game = 0x0E7F;
			__asm fnstcw previous
			__asm fldcw game
			original = previous;
		}

		~ScopedFpuControl()
		{
			const unsigned short previous = original;
			__asm fldcw previous
		}
	};

	struct Matrix
	{
		float m[12];
	};

	using Vec = std::array<float, 3>;
	using LightRows = std::array<const byte*, 256>;

	Matrix identity()
	{
		return { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 } };
	}

	float trig(double angle, bool cosine)
	{
		const int n = int(angle * double(std::bit_cast<float>(sin_scale)));
		int i = (n - (n < 0 ? -1 : 0)) >> 1;
		i %= 8192;
		if (i < 0)
			i += 8192;
		if (cosine)
			i += 2048;
		if ((n & 1) && i < (cosine ? 10239 : 8191))
			++i;
		return std::bit_cast<float>(sine_bits[i]);
	}

	void rotate(Matrix& matrix, int axis, float angle)
	{
		const float s = trig(angle, false);
		const double c = trig(angle, true);
		const int a = axis == 0 ? 1 : 0;
		const int b = axis == 2 ? 1 : 2;
		for (int row = 0; row < 3; ++row)
		{
			float* m = matrix.m + row * 4;
			const double x = m[a], y = m[b];
			if (axis == 1)
			{
				m[a] = float(x * c - y * double(s));
				m[b] = float(y * c + x * double(s));
			}
			else
			{
				m[a] = float(x * c + y * double(s));
				m[b] = float(y * c - x * double(s));
			}
		}
	}

	Matrix multiply(const Matrix& a, const Matrix& b)
	{
		Matrix result;
		for (int row = 0; row < 3; ++row)
			for (int col = 0; col < 4; ++col)
			{
				double v = double(b.m[8 + col]) * a.m[row * 4 + 2]
					+ double(b.m[4 + col]) * a.m[row * 4 + 1] + double(b.m[col]) * a.m[row * 4];
				if (col == 3)
					v += a.m[row * 4 + 3];
				result.m[row * 4 + col] = float(v);
			}
		return result;
	}

	Vec transform(const Matrix& m, const Vec& p)
	{
		return {
			float(double(m.m[2]) * p[2] + double(m.m[1]) * p[1] + double(m.m[0]) * p[0] + m.m[3]),
			float(double(m.m[4]) * p[0] + double(m.m[6]) * p[2] + double(m.m[5]) * p[1] + m.m[7]),
			float(double(m.m[8]) * p[0] + double(m.m[10]) * p[2] + double(m.m[9]) * p[1] + m.m[11])
		};
	}

	Matrix default_projection()
	{
		Matrix projection = identity();
		rotate(projection, 0, float(-60.0 * radians_per_degree));
		rotate(projection, 2, float(-45.0 * radians_per_degree));
		return projection;
	}

	Matrix world_matrix(const Matrix& projection, const Pose& pose)
	{
		Matrix object = identity();
		const bool native_pose = pose.slope_index >= 0;
		if (native_pose)
		{
			const auto ramp = phobos_ramp_rotation(pose.slope_index);
			if (ramp.pitch != 0.0f)
			{
				rotate(object, 2, ramp.heading);
				rotate(object, 0, ramp.pitch);
				rotate(object, 2, -ramp.heading);
			}
		}
		else if (pose.tilt_angle != 0.0f)
		{
			const float tilt = float(std::fmod(double(pose.tilt_angle), full_turn));
			const float direction = float(std::fmod(double(pose.tilt_direction), full_turn));
			rotate(object, 2, -direction);
			rotate(object, 1, tilt);
			rotate(object, 2, direction);
		}

		// FA2SP passes a wrapped clockwise facing with game facing 8 mapped to 0.
		double facing = double(pose.facing);
		if (pose.facing >= pose.facing_count - pose.facing_count / 4)
			facing -= double(pose.facing_count);
		rotate(object, 2, float(facing * (-full_turn / double(pose.facing_count))));
		if (!native_pose && pose.fire_angle != 0)
			rotate(object, 1, float((pose.fire_angle % 256) * (-full_turn / 256.0)));

		// The public offsets are local Forward/Left/Height in leptons.
		constexpr double pixels_per_lepton = 30.0 * D3DX_SQRT2 / 256.0;
		const Vec translation = transform(object, {
			float(pose.forward * pixels_per_lepton), float(pose.left * pixels_per_lepton),
			float(pose.height * pixels_per_lepton)
		});
		object.m[3] = translation[0];
		object.m[7] = translation[1];
		object.m[11] = translation[2];
		auto world = multiply(projection, object);
		if (native_pose)
		{
			const int fire_angle = phobos_fire_angle(pose.fire_angle);
			if (fire_angle != 0)
				rotate(world, 1, float(fire_angle * (-full_turn / 256.0)));
		}
		return world;
	}

	Matrix hva_transform(const hvafile& hva, size_t section, float translation_scale)
	{
		Matrix matrix;
		memcpy(matrix.m, hva.matrix(0, section)._data, sizeof(matrix.m));
		for (int i : { 3, 7, 11 })
			matrix.m[i] = float(double(matrix.m[i]) * translation_scale);
		return matrix;
	}

	Vec default_light()
	{
		Matrix matrix = identity();
		rotate(matrix, 1, std::bit_cast<float>(0x3f490e56u));
		return transform(matrix, { -0.70710599f, -0.70710599f, 0 });
	}

	float game_sqrt(double value)
	{
		if (value == 0)
			return 0;
		const uint32_t bits = std::bit_cast<uint32_t>(float(std::abs(value)));
		uint32_t mantissa = bits & 0x7fffff;
		const int exponent = int(bits >> 23) - 127;
		if (exponent & 1)
			mantissa |= 0x800000;
		return std::bit_cast<float>(uint32_t(((exponent >> 1) + 127) << 23) + sqrt_mantissa[mantissa >> 10]);
	}

	LightRows light_rows(const Matrix& world, const Matrix& projection, uint8_t normal_mode,
		const Lighting& options, const vplfile& vpl)
	{
		const Vec light = options.source ? project_light(*options.source, projection.m) : default_light();

		// 0x753D00 transforms the input with the draw matrix's transpose, including scale.
		const Vec t = {
			float(double(world.m[4]) * light[1] + double(world.m[8]) * light[2] + double(world.m[0]) * light[0]),
			float(double(world.m[5]) * light[1] + double(world.m[1]) * light[0] + double(world.m[9]) * light[2]),
			float(double(world.m[6]) * light[1] + double(world.m[2]) * light[0] + double(world.m[10]) * light[2])
		};
		// The reference matrix is identity. Phobos zeros the original secondary vector.
		const double up = options.fixed ? 0.0 : 1.0;
		Vec h = { t[0], t[1], float(double(t[2]) + up) };
		const double sum = (double(t[2]) + up) * h[2] + double(h[0]) * h[0] + double(h[1]) * h[1];
		const double len = game_sqrt(sum);
		if (len != 0)
			h = { float(h[0] / len), float(h[1] / len), float(h[2] / len) };

		const uint32_t* tables[] = { nullptr, normals_1, normals_2, normals_3, normals_4 };
		constexpr int counts[] = { 0, 16, 36, 64, 245 };
		LightRows rows;
		rows.fill(vpl[0]);
		for (int i = 0; i < counts[normal_mode]; ++i)
		{
			const uint32_t* n = tables[normal_mode] + i * 3;
			const double x = std::bit_cast<float>(n[0]), y = std::bit_cast<float>(n[1]), z = std::bit_cast<float>(n[2]);
			const double diffuse = z * t[2] + y * t[1] + x * t[0];
			const double b = double(h[0]) * x + double(h[1]) * y + double(h[2]) * z;
			const float specular = float(b / (3.0 - b * 3.0 + b));
			const auto index = uint8_t(int((std::max(0.0, diffuse) + std::max(0.0f, specular)) * 16.0));
			rows[i] = index < 32 ? vpl[index] : nullptr;
		}
		rows[253] = rows[254] = rows[255] = vpl[16];
		return rows;
	}

	struct ProjectedLimb
	{
		const vxl_limb_tailer* limb;
		std::array<Vec, 8> corners;
		Vec minimum = { 10000, 10000, 10000 };
		Vec maximum = { -10000, -10000, -10000 };
		int near_corner = 0;
	};

	struct InvalidSpan {};

	template<typename T>
	T read_span(std::span<const byte> bytes, size_t position)
	{
		if (position > bytes.size() || bytes.size() - position < sizeof(T))
			throw InvalidSpan {};
		T value;
		memcpy(&value, bytes.data() + position, sizeof(value));
		return value;
	}

	// Depth mode also determines the packed-coordinate carry and pixel footprint.
	template<bool depth>
	void raster(const ProjectedLimb& projected, const Vec& center, const LightRows& light,
		std::span<const byte> body, std::vector<byte>& indices, std::vector<byte>& depths)
	{
		const auto& limb = *projected.limb;
		const uint32_t* steps = traversal + 9 * projected.near_corner;
		const auto traversal_value = [&](int i) { return int32_t(steps[i]); };
		const bool reverse = steps[0] != 0;
		const bool has_normals = uint8_t(limb.normal_type) != 0;
		const Vec& start = projected.corners[steps[1]];
		const int dimensions[] = { limb.xsize, limb.ysize, limb.zsize };
		uint16_t origin[3], increment[3][3];
		for (int component = 0; component < 3; ++component)
		{
			origin[component] = uint16_t(int((double(start[component]) + 128.0 - center[component]) * 256.0));
			for (int axis = 0; axis < 3; ++axis)
				increment[axis][component] = uint16_t(int((double(projected.corners[steps[2 + axis]][component])
					- start[component]) / dimensions[axis] * 256.0));
		}

		int column = (limb.xsize - 1) * traversal_value(5) + limb.xsize * (limb.ysize - 1) * traversal_value(6);
		const auto pack = [](uint16_t x, uint16_t y) { return uint32_t(y) << 16 | x; };
		uint32_t row_position = pack(origin[0], origin[1]);
		const uint32_t sx = pack(increment[0][0], increment[0][1]);
		const uint32_t sy = pack(increment[1][0], increment[1][1]);
		const uint32_t sz = pack(increment[2][0], increment[2][1]);
		uint16_t row_depth = origin[2];
		const auto add_position = [&](uint32_t a, uint32_t b) {
			// The game's ordinary path carries into Y; depth accumulates each word independently.
			return depth ? pack(uint16_t(a + b), uint16_t((a >> 16) + (b >> 16))) : a + b;
		};

		const auto put = [&](uint32_t pos, uint16_t z, byte color, byte normal) {
			const unsigned offset = ((pos >> 16) & 0xff00) | ((pos >> 8) & 255);
			if (depth)
			{
				const byte value = byte(z >> 8);
				if (value <= depths[offset])
					return;
				depths[offset] = depths[offset + 1] = value;
			}
			if (has_normals && !light[normal])
				throw InvalidSpan {};
			const byte value = has_normals ? light[normal][color] : color;
			indices[offset] = value;
			if (depth)
				indices[offset + 1] = value;
		};

		const size_t offsets = reverse ? limb.span_end_offset : limb.span_start_offset;
		for (int y = 0; y < limb.ysize; ++y)
		{
			int col = column;
			uint32_t position = row_position;
			uint16_t z = row_depth;
			for (int x = 0; x < limb.xsize; ++x)
			{
				const uint32_t offset = read_span<uint32_t>(body, offsets + sizeof(uint32_t) * col);
				if (int32_t(offset) >= 0)
				{
					size_t p = limb.span_data_offset + offset;
					int remaining = limb.zsize;
					uint32_t voxel = position;
					uint16_t voxel_depth = z;
					const auto skip = [&](int count) {
						voxel = add_position(voxel, pack(uint16_t(increment[2][0] * count), uint16_t(increment[2][1] * count)));
						voxel_depth = uint16_t(voxel_depth + increment[2][2] * count);
						remaining -= count;
					};
					const auto run = [&](int count) {
						remaining -= count;
						for (int i = 0; i < count; ++i)
						{
							byte color, normal = 0;
							if (reverse)
							{
								if (has_normals)
									normal = read_span<byte>(body, p--);
								color = read_span<byte>(body, p--);
							}
							else
							{
								color = read_span<byte>(body, p++);
								if (has_normals)
									normal = read_span<byte>(body, p++);
							}
							put(voxel, voxel_depth, color, normal);
							voxel = add_position(voxel, sz);
							voxel_depth = uint16_t(voxel_depth + increment[2][2]);
						}
					};
					for (int span = 0; remaining > 0; ++span)
					{
						if (span == 512)
							throw InvalidSpan {};
						if (reverse)
						{
							run(read_span<byte>(body, p--));
							skip(read_span<byte>(body, --p));
							--p;
						}
						else
						{
							skip(read_span<byte>(body, p++));
							run(read_span<byte>(body, p++));
							++p;
						}
					}
				}
				col += traversal_value(7);
				position = add_position(position, sx);
				z = uint16_t(z + increment[0][2]);
			}
			column += limb.xsize * traversal_value(8);
			row_position = add_position(row_position, sy);
			row_depth = uint16_t(row_depth + increment[1][2]);
		}
	}

	vxlfile::cache_storage pack_frame(const std::vector<byte>& indices, const Vec& center, int width, int height)
	{
		const int dx = int(center[0]), dy = int(center[1]);
		const int x = 128 - width / 2 - 4, y = 128 - height / 2 - 4;
		const int start_x = std::max(x, -dx), start_y = std::max(y, -dy);
		const int end_x = std::min(x + width + 8, buffer_size - dx);
		const int end_y = std::min(y + height + 8, buffer_size - dy);
		if (start_x >= end_x || start_y >= end_y)
			return {};
		rect bounds { end_x, end_y, start_x, start_y };
		// Only the first and last non-transparent pixels can expand a row's bounds.
		for (int row = start_y; row < end_y; ++row)
		{
			const byte* pixels = indices.data() + row * buffer_size;
			int left = start_x;
			while (left < end_x && !pixels[left])
				++left;
			if (left == end_x)
				continue;
			int right = end_x;
			while (!pixels[right - 1])
				--right;
			bounds.left = std::min(bounds.left, left);
			bounds.right = std::max(bounds.right, right);
			bounds.top = std::min(bounds.top, row);
			bounds.bottom = row + 1;
		}

		if (bounds.left >= bounds.right || bounds.top >= bounds.bottom)
			return {};
		const int span = bounds.right - bounds.left;
		auto cropped = std::make_shared_for_overwrite<byte[]>(span * (bounds.bottom - bounds.top));
		for (int row = bounds.top; row < bounds.bottom; ++row)
			memcpy(cropped.get() + (row - bounds.top) * span, indices.data() + row * buffer_size + bounds.left, span);

		return { std::move(cropped), { bounds.left + dx, bounds.top + dy, bounds.right + dx, bounds.bottom + dy } };
	}
}

bool render(std::span<const byte> body, std::span<const vxl_limb_tailer> limbs,
	const hvafile& hva, const vplfile& vpl, const Pose& pose, const Lighting& options, vxlfile::cache_storage& frame)
{
	if (limbs.empty() || limbs.size() > 64 || vpl.section_count() != 32
		|| hva.section_count() < limbs.size() || !std::isfinite(pose.tilt_angle) || !std::isfinite(pose.tilt_direction))
		return false;

	const ScopedFpuControl fpu;
	const Matrix projection = default_projection();
	const Matrix world = world_matrix(projection, pose);
	const auto light = light_rows(world, projection, uint8_t(limbs.front().normal_type), options, vpl);
	Vec minimum = { 10000, 10000, 10000 }, maximum = { -10000, -10000, -10000 };
	std::vector<ProjectedLimb> queue;
	queue.reserve(limbs.size());
	for (size_t i = 0; i < limbs.size(); ++i)
	{
		const auto& limb = limbs[i];
		const Matrix m = multiply(identity(), multiply(world, hva_transform(hva, i, limbs.front().scale)));
		const auto& a = limb.min_bounds._data;
		const auto& b = limb.max_bounds._data;
		const std::array<Vec, 8> corners = { Vec { b[0], b[1], a[2] }, Vec { b[0], a[1], a[2] },
			Vec { a[0], a[1], a[2] }, Vec { a[0], b[1], a[2] }, Vec { b[0], b[1], b[2] },
			Vec { b[0], a[1], b[2] }, Vec { a[0], a[1], b[2] }, Vec { a[0], b[1], b[2] } };
		ProjectedLimb& q = queue.emplace_back();
		q.limb = &limb;
		for (int j = 0; j < 8; ++j)
		{
			Vec point = transform(m, corners[j]);
			point[1] = -point[1];
			q.corners[j] = point;
			for (int component = 0; component < 3; ++component)
			{
				if (!std::isfinite(point[component]) || std::abs(point[component]) > 10000.0f)
					return false;
				if (point[component] < q.minimum[component])
				{
					q.minimum[component] = point[component];
					if (component == 2)
						q.near_corner = j;
				}
				q.maximum[component] = std::max(q.maximum[component], point[component]);
			}
		}
		for (int component = 0; component < 3; ++component)
		{
			minimum[component] = std::min(minimum[component], q.minimum[component]);
			maximum[component] = std::max(maximum[component], q.maximum[component]);
		}
	}

	const double width = double(maximum[0]) - minimum[0];
	const double height = double(maximum[1]) - minimum[1];
	if (width > 240 || height > 240)
		return false;
	const Vec center = { float((double(minimum[0]) + maximum[0]) * 0.5),
		float((double(minimum[1]) + maximum[1]) * 0.5), float((double(minimum[2]) + maximum[2]) * 0.5) };

	// Preserve the game's pairwise exchange order for equal-depth limbs.
	for (size_t i = 0; i + 1 < queue.size(); ++i)
		for (size_t j = i + 1; j < queue.size(); ++j)
			if (queue[i].maximum[2] > queue[j].maximum[2])
				std::swap(queue[i], queue[j]);

	std::vector<byte> indices(buffer_size * buffer_size + 1), depths;
	if (pose.depth)
		depths.resize(indices.size());
	try
	{
		if (pose.depth)
			for (auto i = queue.rbegin(); i != queue.rend(); ++i)
				raster<true>(*i, center, light, body, indices, depths);
		else
			for (const auto& limb : queue)
				raster<false>(limb, center, light, body, indices, depths);
	}
	catch (const InvalidSpan&)
	{
		return false;
	}
	frame = pack_frame(indices, center, int(width), int(height));
	return true;
}

bool render_shadow(std::span<const byte> body, std::span<const vxl_limb_tailer> limbs,
	const hvafile& hva, const Pose& pose, int shadow_index, vxlfile::cache_storage& frame)
{
	if (shadow_index < 0 || size_t(shadow_index) >= limbs.size() || size_t(shadow_index) >= hva.section_count())
	{
		frame = {};
		return true;
	}

	const ScopedFpuControl fpu;
	const Matrix world = world_matrix(default_projection(), pose);
	const Matrix matrix = multiply(world, hva_transform(hva, shadow_index, limbs.front().scale));
	const auto& limb = limbs[shadow_index];
	const auto& a = limb.min_bounds._data;
	const auto& b = limb.max_bounds._data;

	// 0x753F90 projects the bottom four corners of the shadow section and adds the engine's screen offset.
	std::array<Vec, 4> corners {{
		{ b[0], b[1], a[2] }, { b[0], a[1], a[2] },
		{ a[0], a[1], a[2] }, { a[0], b[1], a[2] }
	}};
	const float offset = float(double(default_light()[0]) * -6.0);
	Vec minimum { 10000, 10000, 0 }, maximum { -10000, -10000, 0 };
	for (auto& point : corners)
	{
		point = transform(matrix, point);
		point[0] = float(double(point[0]) + offset);
		point[1] = -point[1];
		for (int axis = 0; axis < 2; ++axis)
		{
			if (!std::isfinite(point[axis]) || std::abs(point[axis]) > 10000.0f)
				return false;
			minimum[axis] = std::min(minimum[axis], point[axis]);
			maximum[axis] = std::max(maximum[axis], point[axis]);
		}
	}
	const double width = double(maximum[0]) - minimum[0];
	const double height = double(maximum[1]) - minimum[1];
	if (width > 240 || height > 240)
		return false;
	const Vec center { float((double(minimum[0]) + maximum[0]) * 0.5),
		float((double(minimum[1]) + maximum[1]) * 0.5), 0 };

	uint16_t row[2], step_x[2], step_y[2];
	for (int axis = 0; axis < 2; ++axis)
	{
		const double start = corners[2][axis];
		row[axis] = uint16_t(int((start + 128.0 - center[axis]) * 256.0));
		step_x[axis] = uint16_t(int((double(corners[1][axis]) - start) / limb.xsize * 256.0));
		step_y[axis] = uint16_t(int((double(corners[3][axis]) - start) / limb.ysize * 256.0));
	}

	// The game draws each occupied X/Y column as two adjacent pixels in the shadow scratch buffer.
	std::vector<byte> mask(buffer_size * buffer_size + 1);
	const byte* column = body.data() + limb.span_start_offset;
	for (int y = 0; y < limb.ysize; ++y)
	{
		uint16_t px = row[0], py = row[1];
		for (int x = 0; x < limb.xsize; ++x)
		{
			uint32_t span;
			memcpy(&span, column, sizeof(span));
			column += sizeof(span);
			if (span != 0xffffffffu)
			{
				const size_t pixel = (py & 0xff00) | (px >> 8);
				mask[pixel] = mask[pixel + 1] = 1;
			}
			px = uint16_t(px + step_x[0]);
			py = uint16_t(py + step_x[1]);
		}
		row[0] = uint16_t(row[0] + step_y[0]);
		row[1] = uint16_t(row[1] + step_y[1]);
	}

	frame = pack_frame(mask, center, int(width), int(height));
	return true;
}
}

#endif
