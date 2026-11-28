#include <vxlapi.h>
#include "yr_voxel.h"

namespace
{
	bool use_voxel_depth_buffer = false;
	int voxel_shadow_index = 0;

	bool copy_image_data(const thomas::vxlfile::cache_storage& frame, unsigned char** buffer)
	{
		if (!buffer)
			return false;
		*buffer = nullptr;
		if (!frame.cache)
			return false;

		const auto& bounds = frame.frame_bound;
		const auto size = (bounds.right - bounds.left) * (bounds.bottom - bounds.top);
		auto copy = static_cast<unsigned char*>(CncImgMalloc(size));
		if (!copy)
			return false;
		memcpy(copy, frame.cache.get(), size);
		*buffer = copy;
		return true;
	}
}

extern "C"
{
	thomas::vxlfile* CncImgCurrentVXL = nullptr;
	thomas::vplfile* CncImgCurrentVPL = nullptr;

	void* WINAPI CncImgMalloc(unsigned int sz)
	{
		return malloc(sz);
	}

	void WINAPI CncImgFree(void* ptr)
	{
		free(ptr);
	}

	void WINAPI CncImgCreate()
	{
		CncImgCurrentVXL = new thomas::vxlfile;
		CncImgCurrentVPL = new thomas::vplfile;
	}

	void WINAPI CncImgRelease()
	{
		delete CncImgCurrentVXL; CncImgCurrentVXL = nullptr;
		delete CncImgCurrentVPL; CncImgCurrentVPL = nullptr;
	}

	void WINAPI CncImgSetMaxFacing(unsigned int nFacingCount)
	{
		if (CncImgCurrentVXL && nFacingCount != thomas::vxlfile::direction_count)
			CncImgCurrentVXL->clear_frames();
		thomas::vxlfile::direction_count = nFacingCount;
	}

	unsigned int WINAPI CncImgGetMaxFacing()
	{
		return static_cast<unsigned int>(thomas::vxlfile::direction_count);
	}

	bool WINAPI CncImgLoadVPLFile(const unsigned char* pBuffer)
	{
		if (CncImgCurrentVXL)
			CncImgCurrentVXL->clear_frames();
		return CncImgCurrentVPL->load(pBuffer);
	}

	bool WINAPI CncImgLoadVXLFile(const unsigned char* pBuffer)
	{
		return CncImgCurrentVXL->load(pBuffer);
	}

	bool WINAPI CncImgLoadHVAFile(const unsigned char* pBuffer)
	{
		return CncImgCurrentVXL->load_hva(pBuffer);
	}

	bool WINAPI CncImgPrepareVXLCache(unsigned int nFacing, int F, int L, int H, int fireAngle, bool VanillaShadow, float tiltAngle, float tiltDirection)
	{
		return CncImgCurrentVXL->prepare_single_dir_cache(nFacing, *CncImgCurrentVPL,
			F, L, H, fireAngle, VanillaShadow, tiltAngle, tiltDirection, use_voxel_depth_buffer, voxel_shadow_index);
	}

	int WINAPI CncImgGetImageWidth(unsigned int nFacing)
	{
		return CncImgCurrentVXL->frame_cache(nFacing).frame_bound.right - CncImgCurrentVXL->frame_cache(nFacing).frame_bound.left;
	}

	int WINAPI CncImgGetImageHeight(unsigned int nFacing)
	{
		return CncImgCurrentVXL->frame_cache(nFacing).frame_bound.bottom - CncImgCurrentVXL->frame_cache(nFacing).frame_bound.top;
	}

	void WINAPI CncImgGetImageFrame(unsigned int nFacing, int* width, int* height, int* x, int* y)
	{
		const auto& bound = CncImgCurrentVXL->frame_cache(nFacing).frame_bound;
		if (width)
			*width = bound.right - bound.left;
		if (height)
			*height = bound.bottom - bound.top;
		if (x)
			*x = bound.left;
		if (y)
			*y = bound.top;
	}

	void WINAPI CncImgGetImageSize(unsigned int nFacing, int* width, int* height)
	{
		CncImgGetImageFrame(nFacing, width, height, nullptr, nullptr);
	}

	bool WINAPI CncImgGetImageData(unsigned int nFacing, unsigned char** ppBuffer)
	{
		return copy_image_data(CncImgCurrentVXL->frame_cache(nFacing), ppBuffer);
	}

	void WINAPI CncImgGetShadowImageFrame(unsigned int nFacing, int* width, int* height, int* x, int* y)
	{
		const auto& bound = CncImgCurrentVXL->shadow_cache(nFacing).frame_bound;
		if (width)
			*width = bound.right - bound.left;
		if (height)
			*height = bound.bottom - bound.top;
		if (x)
			*x = bound.left;
		if (y)
			*y = bound.top;

	}
	void WINAPI CncImgGetShadowImageSize(unsigned int nFacing, int* width, int* height)
	{
		CncImgGetShadowImageFrame(nFacing, width, height, nullptr, nullptr);
	}
	bool WINAPI CncImgGetShadowImageData(unsigned int nFacing, unsigned char** ppBuffer)
	{
		return copy_image_data(CncImgCurrentVXL->shadow_cache(nFacing), ppBuffer);
	}
	void WINAPI CncImgSetLightingSource(float x, float y, float z)
	{
		thomas::vxlfile::reversed_light = { x,y,z };
		thomas::vxlfile::use_legacy_lighting();
		if (CncImgCurrentVXL)
			CncImgCurrentVXL->clear_frames();
	}

	void WINAPI CncImgClearCurrentVXL()
	{
		CncImgCurrentVXL->clear();
	}

	bool WINAPI CncImgIsVXLLoaded()
	{
		return CncImgCurrentVXL->is_loaded();
	}

	bool WINAPI CncImgIsVPLLoaded()
	{
		return CncImgCurrentVPL->is_loaded();
	}

	bool WINAPI CncImgSetPhobosVoxelLighting(bool fixed, const float* source)
	{
		const bool changed = thomas::vxlfile::set_phobos_lighting(fixed, source);
		if (changed && CncImgCurrentVXL)
			CncImgCurrentVXL->clear_frames();
		return changed;
	}

	void WINAPI CncImgSetVoxelDepthBuffer(bool enabled)
	{
		if (use_voxel_depth_buffer != enabled && CncImgCurrentVXL)
			CncImgCurrentVXL->clear_frames();
		use_voxel_depth_buffer = enabled;
	}

	void WINAPI CncImgSetVoxelShadowIndex(int index)
	{
		if (voxel_shadow_index != index && CncImgCurrentVXL)
			CncImgCurrentVXL->clear_frames();
		voxel_shadow_index = index;
	}

	bool WINAPI CncImgYRPrepareVXLCache(unsigned int nFacing, int F, int L, int H, int fireAngle, bool VanillaShadow, int slopeIndex)
	{
		if (slopeIndex < 0 || slopeIndex >= thomas::yr_voxel::slope_count)
			return false;
		return CncImgCurrentVXL->prepare_single_dir_cache(nFacing, *CncImgCurrentVPL,
			F, L, H, fireAngle, VanillaShadow, 0.0f, 0.0f, use_voxel_depth_buffer, voxel_shadow_index, slopeIndex);
	}
}


