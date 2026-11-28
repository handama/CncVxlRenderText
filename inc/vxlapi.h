#pragma once

#include <vxlfile.h>
#include <vplfile.h>

#define EXPORT __declspec(dllexport)

extern "C" 
{
	extern thomas::vxlfile* CncImgCurrentVXL;
	extern thomas::vplfile* CncImgCurrentVPL;

	EXPORT void* WINAPI CncImgMalloc(unsigned int sz);
	EXPORT void WINAPI CncImgFree(void* ptr);

	EXPORT void WINAPI CncImgCreate();
	EXPORT void WINAPI CncImgRelease();

	EXPORT void WINAPI CncImgSetMaxFacing(unsigned int nFacingCount);
	EXPORT unsigned int WINAPI CncImgGetMaxFacing();

	EXPORT bool WINAPI CncImgLoadVPLFile(const unsigned char* pBuffer);
	EXPORT bool WINAPI CncImgLoadVXLFile(const unsigned char* pBuffer);
	EXPORT bool WINAPI CncImgLoadHVAFile(const unsigned char* pBuffer);

	EXPORT bool WINAPI CncImgPrepareVXLCache(unsigned int nFacing, int F, int L, int H, int fireAngle, bool VanillaShadow, float tiltAngle = 0.0f, float tiltDirection = 0.0f);
	EXPORT int WINAPI CncImgGetImageWidth(unsigned int nFacing);
	EXPORT int WINAPI CncImgGetImageHeight(unsigned int nFacing);
	EXPORT void WINAPI CncImgGetImageFrame(unsigned int nFacing, int* width, int* height, int* x, int* y);
	EXPORT void WINAPI CncImgGetImageSize(unsigned int nFacing, int* width, int* height);
	EXPORT bool WINAPI CncImgGetImageData(unsigned int nFacing, unsigned char** ppBuffer);
	EXPORT void WINAPI CncImgGetShadowImageFrame(unsigned int nFacing, int* width, int* height, int* x, int* y);
	EXPORT void WINAPI CncImgGetShadowImageSize(unsigned int nFacing, int* width, int* height);
	EXPORT bool WINAPI CncImgGetShadowImageData(unsigned int nFacing, unsigned char** ppBuffer);
	EXPORT void WINAPI  CncImgSetLightingSource(float x, float y, float z);

	EXPORT void WINAPI CncImgClearCurrentVXL();
	EXPORT bool WINAPI CncImgIsVXLLoaded();
	EXPORT bool WINAPI CncImgIsVPLLoaded();

	// A null source selects the original YR light. Returns true if settings changed.
	EXPORT bool WINAPI CncImgSetPhobosVoxelLighting(bool fixed, const float* source);
	EXPORT void WINAPI CncImgSetVoxelDepthBuffer(bool enabled);
	EXPORT void WINAPI CncImgSetVoxelShadowIndex(int index);

	// Uses the Phobos pose for a YR terrain slope index (0 through 20) and the rules.ini FireAngle.
	EXPORT bool WINAPI CncImgYRPrepareVXLCache(unsigned int nFacing, int F, int L, int H, int fireAngle, bool VanillaShadow, int slopeIndex);
}
