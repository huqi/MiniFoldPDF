#ifndef IMAGE_COMPRESSOR_H
#define IMAGE_COMPRESSOR_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	IC_COMPRESSION_FAILED = -1,
	IC_COMPRESSION_SKIPPED = 0,
	IC_COMPRESSION_SUCCEEDED = 1
} IC_CompressionResult;

BOOL IC_ImageCompressionInitialize(void);
void IC_ImageCompressionShutdown(void);
IC_CompressionResult IC_EncodeOpaqueImageAsJpeg(
	const WCHAR* imagePath,
	float jpegQuality,
	BYTE** jpegData,
	ULONG* jpegSize);
IC_CompressionResult IC_EncodeOversizedImageForPdf(
	const WCHAR* imagePath,
	UINT maximumSourceWidth,
	UINT targetWidth,
	float jpegQuality,
	BYTE** imageData,
	ULONG* imageSize,
	BOOL* isPng,
	UINT* resizedWidth,
	UINT* resizedHeight);

#ifdef __cplusplus
}
#endif

#endif
