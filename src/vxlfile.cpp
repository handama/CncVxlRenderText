#include "vxlfile.h"
#include "normal_table.h"
#include "vplfile.h"
#include "yr_voxel.h"

#include <limits>

CLASSES_START

size_t vxlfile::direction_count = 32u;

d3dvector vxlfile::reversed_light = { 0.0f,1.0f,0.0f };

#if defined(_MSC_VER) && defined(_M_IX86)
namespace
{
	yr_voxel::Lighting voxel_lighting;
	bool legacy_lighting = false;
}
#endif

void vxlfile::use_legacy_lighting()
{
#if defined(_MSC_VER) && defined(_M_IX86)
	legacy_lighting = true;
#endif
}

bool vxlfile::set_phobos_lighting(bool fixed, const float* source)
{
#if defined(_MSC_VER) && defined(_M_IX86)
	yr_voxel::Lighting settings { fixed };
	if (source && std::isfinite(source[0]) && std::isfinite(source[1]) && std::isfinite(source[2]))
		settings.source = std::array { source[0], source[1], source[2] };
	const bool changed = legacy_lighting || settings != voxel_lighting;
	legacy_lighting = false;
	voxel_lighting = settings;
	return changed;
#else
	return false;
#endif
}

hvafile::hvafile() :_signature(),
	_framecount(0),
	_sectioncount(0),
	_frame_matrices()
{}

hvafile::hvafile(const std::string& filename) :hvafile()
{
	load(filename);
}

hvafile::hvafile(const byte* buffer) : hvafile()
{
	load(buffer);
}

void hvafile::clear()
{
	_frame_matrices.clear();
	_framecount = _sectioncount = 0;
}

bool hvafile::load(const std::string& filename)
{
	std::ifstream file(filename, std::ios::in | std::ios::binary);
	if (!file)
		return false;

	std::vector<byte> file_buffer;
	size_t filesize = static_cast<size_t>(file.seekg(0, std::ios::end).tellg());

	file.seekg(0, std::ios::beg);
	file_buffer.resize(filesize);
	file.read(reinterpret_cast<char*>(file_buffer.data()), filesize);

	return load(file_buffer.data());
}

bool hvafile::load(const byte* buffer)
{
	if (!buffer)
		return false;

	clear();

	const byte* bytes = buffer;
	
	memcpy(_signature, bytes, sizeof(_signature));
	bytes += sizeof(_signature);
	memcpy(&_framecount, bytes, sizeof(_framecount));
	bytes += sizeof(_framecount);
	memcpy(&_sectioncount, bytes, sizeof(_sectioncount));
	bytes += sizeof(_sectioncount);

	const auto count = uint64_t(frame_count()) * section_count();
	if (count == 0 || count > std::numeric_limits<size_t>::max() / sizeof(game_matrix))
		return false;
	_frame_matrices.resize(static_cast<size_t>(count));
	memcpy(_frame_matrices.data(), bytes + section_count() * sizeof(_signature), _frame_matrices.size() * sizeof(game_matrix));

	return true;
}

bool hvafile::is_loaded()
{
	return !_frame_matrices.empty();
}

size_t hvafile::frame_count()
{
	return _framecount;
}

size_t hvafile::section_count() const
{
	return _sectioncount;
}

game_matrix& hvafile::matrix(size_t frame, size_t section)
{
	return _frame_matrices[frame * section_count() + section];
}

const game_matrix& hvafile::matrix(size_t frame, size_t section) const
{
	return _frame_matrices[frame * section_count() + section];
}

void vxlfile::clear()
{
	_body_data.clear();
	_headers.clear();
	_tailers.clear();
	_associated_hva.reset();

	_prepared_vertex.clear();
#if defined(_MSC_VER) && defined(_M_IX86)
	_raw_body.clear();
#endif
	clear_frames();
}

void vxlfile::clear_frames()
{
	_cache.clear();
	_shadow_cache.clear();
}

bool vxlfile::is_loaded()
{
	return !_body_data.empty() && _associated_hva && _associated_hva->is_loaded()
		&& _associated_hva->section_count() >= _body_data.size();
}

bool vxlfile::load(const std::string& filename)
{
	std::ifstream file(filename, std::ios::in | std::ios::binary);
	if (!file)
		return false;

	std::vector<byte> filebuffer;
	size_t filesize = static_cast<size_t>(file.seekg(0, std::ios::end).tellg());
	file.seekg(0, std::ios::beg);

	filebuffer.resize(filesize);
	file.read(reinterpret_cast<char*>(filebuffer.data()), filesize);
	
	return load(filebuffer.data());

}

bool vxlfile::load(const byte* buffer)
{
	if (!buffer)
		return false;

	clear();
	const auto fail = [this]() { clear(); return false; };
	constexpr size_t header_size = offsetof(vxl_file_header, remap_start_index);
	constexpr size_t palette_size = sizeof(vxl_file_header) - header_size;
	static_assert(header_size == 32 && palette_size == 770);
	static_assert(sizeof(vxl_limb_header) == 28 && sizeof(vxl_limb_tailer) == 92);

	_fileheader = {};
	memcpy(&_fileheader, buffer, header_size);
	if (_fileheader._reserved != 0)
		memcpy(reinterpret_cast<byte*>(&_fileheader) + header_size, buffer + header_size, palette_size);
	for (color& color : _fileheader.internal_palette)
	{
		color.r <<= 2;
		color.g <<= 2;
		color.b <<= 2;
	}

	const size_t limb_count = _fileheader.limb_count;
	const uint64_t limb_offset = header_size + uint64_t(_fileheader._reserved) * palette_size;
	const uint64_t body_offset = limb_offset + uint64_t(limb_count) * sizeof(vxl_limb_header);
	const uint64_t tail_offset = body_offset + _fileheader.body_size;
	if (limb_count == 0 || _fileheader._limb_count < limb_count || _fileheader.body_size == 0
		|| tail_offset + uint64_t(_fileheader._limb_count) * sizeof(vxl_limb_tailer) > std::numeric_limits<size_t>::max())
		return false;

	const byte* body = buffer + size_t(body_offset);
	const byte* tailers = buffer + size_t(tail_offset);
	_body_data.resize(limb_count);
	_headers.resize(limb_count);
	_tailers.resize(limb_count);
	memcpy(_headers.data(), buffer + size_t(limb_offset), limb_count * sizeof(vxl_limb_header));
	for (size_t i = 0; i < limb_count; ++i)
	{
		const auto limb_number = uint32_t(_headers[i].limb_number);
		if (limb_number >= _fileheader._limb_count)
			return fail();
		auto& tailer = _tailers[i];
		memcpy(&tailer, tailers + size_t(limb_number) * sizeof(vxl_limb_tailer), sizeof(vxl_limb_tailer));
		const auto normal_mode = uint8_t(tailer.normal_type);
		if (normal_mode > 4 || !tailer.xsize || !tailer.ysize || !tailer.zsize)
			return fail();

		const size_t span_count = tailer.xsize * tailer.ysize;
		const size_t offset_bytes = span_count * sizeof(uint32_t);
		if (uint64_t(tailer.span_start_offset) + offset_bytes > _fileheader.body_size
			|| uint64_t(tailer.span_end_offset) + offset_bytes > _fileheader.body_size
			|| tailer.span_data_offset > _fileheader.body_size)
			return fail();
		auto& limb = _body_data[i];
		limb.span_data_blocks.resize(span_count);
		limb.span_ends.resize(span_count);
		limb.span_starts.resize(span_count);
		memcpy(limb.span_starts.data(), body + tailer.span_start_offset, offset_bytes);
		memcpy(limb.span_ends.data(), body + tailer.span_end_offset, offset_bytes);

		const byte* spans = body + tailer.span_data_offset;
		const size_t span_bytes = _fileheader.body_size - tailer.span_data_offset;
		const size_t voxel_bytes = normal_mode == 0 ? 1 : sizeof(voxel);
		for (size_t n = 0; n < span_count; ++n)
		{
			auto& span = limb.span_data_blocks[n];
			span.voxels.resize(tailer.zsize);

			const size_t start = limb.span_starts[n], end = limb.span_ends[n];
			if (start == 0xffffffffu || end == 0xffffffffu)
				continue;
			if (start > end || end >= span_bytes)
				return fail();

			size_t voxel_index = 0;
			for (size_t p = start; p < end && voxel_index < span.voxels.size();)
			{
				voxel_index += spans[p++];
				const size_t count = spans[p++];
				if (voxel_index >= span.voxels.size())
					break;
				if (p > end || count * voxel_bytes > end - p)
					return fail();
				const size_t actual = std::min(count, span.voxels.size() - voxel_index);
				for (size_t k = 0; k < actual; ++k)
				{
					auto& point = span.voxels[voxel_index + k];
					point.color = spans[p + k * voxel_bytes];
					if (normal_mode != 0)
						point.normal = spans[p + k * voxel_bytes + 1];
					if (point.color)
						++span.voxels_size;
				}
				voxel_index += count;
				p += count * voxel_bytes + 1;
			}
		}
	}

#if defined(_MSC_VER) && defined(_M_IX86)
	_raw_body.assign(body, body + _fileheader.body_size);
#endif
	return true;
}


bool vxlfile::load_hva(const std::string& filename)
{
	clear_frames();
	_associated_hva = std::make_unique<hvafile>(filename);
	return _associated_hva->is_loaded() && _associated_hva->section_count() >= _body_data.size();
}

bool vxlfile::load_hva(const byte* buffer)
{
	clear_frames();
	_associated_hva = std::make_unique<hvafile>(buffer);
	return _associated_hva->is_loaded() && _associated_hva->section_count() >= _body_data.size();
}

bool vxlfile::prepare_vertecies(const size_t limb)
{
	if (!is_loaded() || limb >= limb_count())
		return false;

	if (vertecies(limb).size())
		vertecies(limb).clear();

	vxl_vertex vertex;
	vxl_limb_tailer& first_tailer = _tailers[limb];

	for (uint32_t x = 0; x < first_tailer.xsize; x++)
	{
		for (uint32_t y = 0; y < first_tailer.ysize; y++)
		{
			for (uint32_t z = 0; z < first_tailer.zsize; z++)
			{
				voxel vox = voxel_rh(limb, x, y, z);
				
				if (vox.color)
				{
					vertex.position.x = static_cast<float>(x);
					vertex.position.y = static_cast<float>(y);
					vertex.position.z = static_cast<float>(z);
					vertex.voxel = vox;

					vertecies(limb).push_back(vertex);
				}
			}
		}
	}

	return true;
}

vxlfile::vertex_cache_type& vxlfile::vertecies(const size_t limb)
{
	return _prepared_vertex[limb];
}

bool vxlfile::prepare_single_dir_cache(
	const size_t diridx,
	vplfile& vplfile,
	const int F, const int L, const int H,
	const int fire_angle,
	const bool VanillaShadow,
	const float tilt_angle,
	const float tilt_direction,
	const bool depth,
	const int shadow_index,
	const int slope_index)
{
	if (!is_loaded() || diridx >= direction_count || vplfile.section_count() == 0
		|| !std::isfinite(tilt_angle) || !std::isfinite(tilt_direction))
		return false;

	const rect buffer_view = { 0,0,buffer_width,buffer_height };
	const auto store_frames = [this, diridx](cache_storage image, cache_storage shadow) {
		if (_cache.size() != direction_count) _cache.resize(direction_count);
		if (_shadow_cache.size() != direction_count) _shadow_cache.resize(direction_count);
		_cache[diridx] = std::move(image);
		_shadow_cache[diridx] = std::move(shadow);
	};

	cache_storage yr_frame {};
	bool yr_rendered = false;
#if defined(_MSC_VER) && defined(_M_IX86)
	if (!legacy_lighting)
	{
		const yr_voxel::Pose pose { diridx, direction_count, F, L, H, fire_angle, tilt_angle, tilt_direction, depth, slope_index };
		yr_rendered = yr_voxel::render(_raw_body, _tailers, *_associated_hva, vplfile, pose, voxel_lighting, yr_frame);
		cache_storage yr_shadow {};
		if (yr_rendered && VanillaShadow
			&& yr_voxel::render_shadow(_raw_body, _tailers, *_associated_hva, pose, shadow_index, yr_shadow))
		{
			store_frames(std::move(yr_frame), std::move(yr_shadow));
			return true;
		}
	}
#endif

	constexpr size_t pixel_count = buffer_width * buffer_height;
	auto shadow_cache = std::make_unique<byte[]>(pixel_count);
	std::unique_ptr<byte[]> cache, zsrc;
	std::unique_ptr<float[]> zbuffer, fx;
	if (!yr_rendered)
	{
		cache = std::make_unique<byte[]>(pixel_count);
		zsrc = std::make_unique<byte[]>(pixel_count);
		zbuffer = std::make_unique_for_overwrite<float[]>(pixel_count);
		std::fill_n(zbuffer.get(), pixel_count, std::numeric_limits<float>::max());
		fx = std::make_unique<float[]>(pixel_count);
		D3DXVec3Normalize(&reversed_light, &reversed_light);
	}

	d3dmatrix off, rotation, rotationY, rotationTilt;

	float rotation_angle = float((diridx + direction_count / 2) % direction_count * D3DX_PI * 2.0 / direction_count);
	const int fallback_fire_angle = slope_index >= 0 ? yr_voxel::phobos_fire_angle(fire_angle) : fire_angle;
	float rotation_angle_fire = float(fallback_fire_angle / 64.0f * 90.0f / 360.0f * D3DX_PI * 2.0f);

	D3DXMatrixTranslation(&off,
		float(F * 30.0 * D3DX_SQRT2 / 256.0),
		float(L * 30.0 * D3DX_SQRT2 / 256.0),
		float(H * 30.0 * D3DX_SQRT2 / 256.0));

	D3DXMatrixRotationZ(&rotation, rotation_angle);
	D3DXMatrixRotationY(&rotationY, rotation_angle_fire);

	const auto ramp = yr_voxel::phobos_ramp_rotation(slope_index);
	const float fallback_tilt = slope_index >= 0 ? ramp.pitch : tilt_angle;
	const float fallback_direction = slope_index >= 0 ? float(D3DX_PI / 2.0) - ramp.heading : tilt_direction;
	float sin_a = sinf(fallback_tilt);
	float cos_a = cosf(fallback_tilt);
	float sin_d = sinf(fallback_direction);
	float cos_d = cosf(fallback_direction);
	float c = cos_a;
	float s = -sin_a;
	float one_minus_c = 1.0f - c;
	D3DXMatrixIdentity(&rotationTilt);
	rotationTilt.m[0][0] = 1.0f - one_minus_c * cos_d * cos_d;
	rotationTilt.m[0][1] = -one_minus_c * cos_d * sin_d;
	rotationTilt.m[0][2] = s * cos_d;
	rotationTilt.m[1][0] = -one_minus_c * sin_d * cos_d;
	rotationTilt.m[1][1] = 1.0f - one_minus_c * sin_d * sin_d;
	rotationTilt.m[1][2] = s * sin_d;
	rotationTilt.m[2][0] = -s * cos_d;
	rotationTilt.m[2][1] = -s * sin_d;
	rotationTilt.m[2][2] = c;

	float shadow_nx = cos_d * sin_a;
	float shadow_ny = sin_d * sin_a;
	float shadow_nz = cos_a;

	int xl = buffer_width - 1, xh = 0;
	int yl = buffer_height - 1, yh = 0;

	int sxl = buffer_width - 1, sxh = 0;
	int syl = buffer_height - 1, syh = 0;

	if (_prepared_vertex.empty())
	{
		_prepared_vertex.resize(limb_count());
		for (size_t i = 0; i < limb_count(); i++)
			prepare_vertecies(i);
	}

	float min_bound_z = 256.0f;
	for (size_t l = 0; l < limb_count(); l++)
	{
		auto& t = _tailers[l];

		d3dvector scales{
			(t.max_bounds.x() - t.min_bounds.x()) / t.xsize,
			(t.max_bounds.y() - t.min_bounds.y()) / t.ysize,
			(t.max_bounds.z() - t.min_bounds.z()) / t.zsize
		};

		d3dmatrix transform = _associated_hva->matrix(0, l).integrate_matrix(scales, t.scale);
		min_bound_z = std::min(min_bound_z, t.min_bounds.z() + transform.m[3][2]);
	}

	float shadow_ground = cos_a * (VanillaShadow ? min_bound_z : 0.0f);

	for (size_t l = 0; l < limb_count(); l++)
	{
		auto& vertex_cache = vertecies(l);
		if (vertex_cache.empty()) continue;

		auto& t = _tailers[l];

		d3dvector scales{
			(t.max_bounds.x() - t.min_bounds.x()) / t.xsize,
			(t.max_bounds.y() - t.min_bounds.y()) / t.ysize,
			(t.max_bounds.z() - t.min_bounds.z()) / t.zsize
		};

		d3dmatrix transform = _associated_hva->matrix(0, l).integrate_matrix(scales, t.scale);

		vector3<float> center = t.min_bounds;
		center.x() /= scales.x;
		center.y() /= scales.y;
		center.z() /= scales.z;

		d3dmatrix trans_center = math::translation_from(center);

		d3dmatrix scale;
		D3DXMatrixScaling(&scale, scales.x, scales.y, scales.z);

		d3dmatrix mirrorX;
		D3DXMatrixScaling(&mirrorX, -1.0f, 1.0f, 1.0f);

		d3dmatrix result =
			trans_center *
			scale *
			transform *
			off *
			mirrorX *
			rotationY *
			rotation *
			rotationTilt;

		auto* normal_table = normal::normal_table_directory[(uint8_t)t.normal_type];
		uint8_t normalLightIndex[256];
		if (!yr_rendered && normal_table)
		{
			for (int i = 0; i < 256; i++)
			{
				D3DXVECTOR3 n;
				D3DXVec3TransformNormal(&n, &normal_table[i], &result);
				D3DXVec3Normalize(&n, &n);

				float dot = n.x * reversed_light.x +
					n.y * reversed_light.y +
					n.z * reversed_light.z;
				dot = std::clamp(dot, -1.0f, 1.0f);
				const float angle = acosf(dot);
				const int idx = angle >= D3DX_PI / 2.0f ? 0 : 31 - int(angle / (D3DX_PI / 2.0f) * 32.0f);
				normalLightIndex[i] = uint8_t(std::min(size_t(idx), vplfile.section_count() - 1));
			}
		}

		for (auto& vertex : vertex_cache)
		{
			const auto& v = vertex.position;

			float px =
				result.m[0][0] * v.x +
				result.m[1][0] * v.y +
				result.m[2][0] * v.z +
				result.m[3][0];

			float py =
				result.m[0][1] * v.x +
				result.m[1][1] * v.y +
				result.m[2][1] * v.z +
				result.m[3][1];

			float pz =
				result.m[0][2] * v.x +
				result.m[1][2] * v.y +
				result.m[2][2] * v.z +
				result.m[3][2];

			if (!yr_rendered)
			{
				const D3DXVECTOR3 sp = math::fructum_transformation(buffer_view, { px, py, pz });
				const int x = int(sp.x);
				const int y = int(sp.y);

				if ((unsigned)x < buffer_width && (unsigned)y < buffer_height && sp.z >= 0.0f)
				{
					const size_t offset = y * buffer_width + x;
					if (sp.z < zbuffer[offset])
					{
						zbuffer[offset] = sp.z;
						zsrc[offset] = static_cast<byte>(vertex.position.z);
						fx[offset] = sp.x;
						const auto color = vertex.voxel.color;
						cache[offset] = normal_table ? vplfile[normalLightIndex[vertex.voxel.normal]][color] : color;

						xl = std::min(xl, x);
						xh = std::max(xh, x);
						yl = std::min(yl, y);
						yh = std::max(yh, y);
					}
				}
			}

			// 阴影：顶点沿斜坡法向量方向(n)投影到斜坡平面上
			// 交点 s = p + (shadow_ground - n·p) * n
			float dot_np = shadow_nx * px + shadow_ny * py + shadow_nz * pz;
			float t = shadow_ground - dot_np;
			float shadow_wx = px + t * shadow_nx;
			float shadow_wy = py + t * shadow_ny;
			float shadow_wz = pz + t * shadow_nz;

			D3DXVECTOR3 sp2 = math::fructum_transformation(buffer_view, { shadow_wx, shadow_wy, shadow_wz });

			int sx = (int)sp2.x;
			int sy = (int)sp2.y;

			if ((unsigned)sx < buffer_width && (unsigned)sy < buffer_height)
			{
				shadow_cache[sy * buffer_width + sx] = 1;

				sxl = std::min(sxl, sx);
				sxh = std::max(sxh, sx);
				syl = std::min(syl, sy);
				syh = std::max(syh, sy);
			}
		}
	}

	// Repair quantization artifacts of the isometric projection in one pass.
	// Voxels on a face project with perfectly uniform spacing (e.g. 0.7071 px for
	// the top face at dir 16), so integer truncation skips every other column.
	// A skipped pixel shows either nothing (empty crack) or a voxel from another
	// face (dark dot). In both cases its left+right neighbours belong to the same
	// face (same voxel Z). So: any pixel whose left+right neighbours share the same
	// non-zero voxel Z, while its own Z is 0 (empty) or lower (occluded by another
	// face), is a quantization artifact. Instead of copying a neighbour colour, we
	// MOVE the overlapping voxel back to where its float coordinate belongs: pick
	// the neighbour whose winning voxel's float x is closer to this pixel than to
	// its own column, and use that voxel's own colour. The hollow interior is never
	// touched: its empty pixels have empty neighbours.
	auto repair_artifacts = [](byte* buf, const byte* zsrc, const float* fx, int xl, int xh, int yl, int yh, int width)
	{
		const int bw = xh - xl + 1;
		const int bh = yh - yl + 1;
		std::vector<byte> orig(bw * bh);
		std::vector<byte> zorig(bw * bh);
		std::vector<float> fxorig(bw * bh);
		for (int y = yl; y <= yh; y++)
		{
			memcpy(&orig[(y - yl) * bw], &buf[y * width + xl], bw);
			memcpy(&zorig[(y - yl) * bw], &zsrc[y * width + xl], bw);
			memcpy(&fxorig[(y - yl) * bw], &fx[y * width + xl], bw * sizeof(float));
		}

		auto at = [&](int x, int y) -> byte
		{
			return orig[(y - yl) * bw + (x - xl)];
		};
		auto zat = [&](int x, int y) -> byte
		{
			return zorig[(y - yl) * bw + (x - xl)];
		};
		auto fxat = [&](int x, int y) -> float
		{
			return fxorig[(y - yl) * bw + (x - xl)];
		};

		for (int y = yl; y <= yh; y++)
		{
			for (int x = xl; x <= xh; x++)
			{
				if (x == xl || x == xh) continue;

				byte z = zat(x, y);
				byte l = zat(x - 1, y);
				byte r = zat(x + 1, y);

				if (l == 0 || r == 0 || l != r) continue;
				if (z == l) continue;
				if (z != 0 && z > l) continue; // shows a HIGHER voxel: correct occlusion

				if (z == 0)
				{
					// empty pixel: no voxel of its own exists, fill with a neighbour colour
					buf[y * width + x] = at(x - 1, y);
					continue;
				}

				// dark pixel: MOVE the overlapping voxel back to where its float x
				// belongs, so the gap shows that voxel's own colour
				int src = -1;
				float best = 0.0f;
				for (int dx = -1; dx <= 1; dx += 2)
				{
					int nx = x + dx;
					if (zat(nx, y) == 0) continue;
					float d_here = std::fabs(fxat(nx, y) - (float)x);
					float d_own = std::fabs(fxat(nx, y) - (float)nx);
					if (d_here < d_own && (src == -1 || d_here < best))
					{
						src = nx;
						best = d_here;
					}
				}
				if (src != -1)
					buf[y * width + x] = at(src, y);
				else
					buf[y * width + x] = at(x - 1, y); // no voxel belongs here: fall back to neighbour colour
			}
		}
	};

	// Shadow cache is a 0/1 mask: fill any pixel whose left+right neighbours are
	// both shadowed (same quantization skip as the model).
	auto repair_shadow = [](byte* buf, int xl, int xh, int yl, int yh, int width)
	{
		const int bw = xh - xl + 1;
		const int bh = yh - yl + 1;
		std::vector<byte> orig(bw * bh);
		for (int y = yl; y <= yh; y++)
			memcpy(&orig[(y - yl) * bw], &buf[y * width + xl], bw);

		auto at = [&](int x, int y) -> byte
		{
			return orig[(y - yl) * bw + (x - xl)];
		};

		for (int y = yl; y <= yh; y++)
		{
			for (int x = xl; x <= xh; x++)
			{
				if (x == xl || x == xh) continue;
				if (at(x, y)) continue;
				if (at(x - 1, y) && at(x + 1, y))
					buf[y * width + x] = 1;
			}
		}
	};

	const auto clip = [](const byte* buffer, int left, int top, int right, int bottom) -> cache_storage {
		if (left > right || top > bottom)
			return {};
		const int width = right - left + 1;
		auto frame = std::make_shared_for_overwrite<byte[]>(width * (bottom - top + 1));
		for (int y = top; y <= bottom; ++y)
			memcpy(&frame[(y - top) * width], &buffer[y * buffer_width + left], width);
		return { std::move(frame), { left, top, right + 1, bottom + 1 } };
	};

	if (!yr_rendered && xl <= xh && yl <= yh)
		repair_artifacts(cache.get(), zsrc.get(), fx.get(), xl, xh, yl, yh, buffer_width);
	if (sxl <= sxh && syl <= syh)
		repair_shadow(shadow_cache.get(), sxl, sxh, syl, syh, buffer_width);

	store_frames(yr_rendered ? std::move(yr_frame) : clip(cache.get(), xl, yl, xh, yh),
		clip(shadow_cache.get(), sxl, syl, sxh, syh));

	return true;
}

bool vxlfile::prepare_all_cache(vplfile& vplfile, const int F, const int L, const int H)
{
	bool result = true;
	for (size_t i = 0; i < direction_count; i++)
	{
		result &= prepare_single_dir_cache(i, vplfile, F, L, H);
	}

	return result;
}

vxlfile::cache_storage vxlfile::frame_cache(const size_t direction)
{
	cache_storage result {};
	if (direction >= _cache.size())
		return result;
	return _cache[direction];
}

vxlfile::cache_storage vxlfile::shadow_cache(const size_t direction)
{
	cache_storage result {};
	if (direction >= _shadow_cache.size())
		return result;
	return _shadow_cache[direction];
}

size_t vxlfile::limb_count()
{
	return is_loaded() ? _fileheader.limb_count : 0u;
}

size_t vxlfile::frame_count()
{
	return is_loaded() ? _associated_hva->frame_count() : 0u;
}

size_t vxlfile::section_count()
{
	return is_loaded() ? _associated_hva->section_count() : 0u;
}

voxel vxlfile::voxel_lh(size_t limb, uint32_t x, uint32_t y, uint32_t z)
{
	return voxel_rh(limb, y, x, z);
}

voxel vxlfile::voxel_rh(size_t limb, uint32_t x, uint32_t y, uint32_t z)
{
	voxel result;
	if (!is_loaded() || limb >= limb_count())
		return result;

	vxl_limb_tailer& tailer = _tailers[limb];
	vxl_limb& body = _body_data[limb];

	if (x >= tailer.xsize || y >= tailer.ysize || z >= tailer.zsize)
		return result;

	return body.span_data_blocks[y * tailer.xsize + x].voxels[z];
}

void vxlfile::print_info()
{
#if 0
	if (!is_loaded())
		std::cout << "Current vxl is not loaded.\n";

	std::cout << "Number of limbs : " << limb_count() << ".\n";
	for (size_t i = 0; i < limb_count(); i++)
	{
		vxl_limb_tailer& current_tailer = _tailers[i];
		vxl_limb& current_body = _body_data[i];

		std::cout << std::hex
			<< "Span start offset = " << current_tailer.span_start_offset << ".\n"
			<< "End offset = " << current_tailer.span_end_offset << ".\n"
			<< "Data offset = " << current_tailer.span_data_offset << ".\n"
			<< std::dec;

		std::cout << "Vxl dimensiton = " << (size_t)current_tailer.xsize << ", " << (size_t)current_tailer.ysize << ", " << (size_t)current_tailer.zsize << ".\n";
		for (size_t x = 0; x < current_tailer.xsize; x++)
		{
			for (size_t y = 0; y < current_tailer.ysize; y++)
			{
				span_data& span = current_body.span_data_blocks[y * current_tailer.xsize + x];
				std::cout << "Span coords = " << x << ", " << y << ", voxel count = " << (uint32_t)span.voxels_size << ".\n";

				for (auto& voxel : span.voxels)
				{
					std::cout << "(" << (int)voxel.color << ", " << (int)voxel.normal << "), ";
				}
				std::cout << std::endl;
			}
		}
		std::cout << "About to print info for next limb:\nPress any key to continue.\n";
		//std::cin.get();
	}
#endif
}

CLASSES_END
