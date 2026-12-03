#define CINTERFACE
#define COBJMACROS

#include "image_compressor.h"

#include <objbase.h>
#include <objidl.h>
#include <oleauto.h>
#include <wincodec.h>
#include <stdint.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

static BOOL g_comInitialized = FALSE;
static BOOL g_ownsComInitialization = FALSE;
static IWICImagingFactory* g_factory = NULL;

static void ReleaseUnknown(IUnknown** object) {
	if (object && *object) {
		IUnknown_Release(*object);
		*object = NULL;
	}
}

BOOL IC_ImageCompressionInitialize(void) {
	HRESULT result;

	if (g_factory) {
		return TRUE;
	}

	result = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	if (SUCCEEDED(result)) {
		g_ownsComInitialization = TRUE;
	} else if (result != RPC_E_CHANGED_MODE) {
		return FALSE;
	}
	g_comInitialized = TRUE;

	result = CoCreateInstance(
		&CLSID_WICImagingFactory,
		NULL,
		CLSCTX_INPROC_SERVER,
		&IID_IWICImagingFactory,
		(void**)&g_factory);
	if (FAILED(result)) {
		IC_ImageCompressionShutdown();
		return FALSE;
	}

	return TRUE;
}

void IC_ImageCompressionShutdown(void) {
	if (g_factory) {
		IWICImagingFactory_Release(g_factory);
		g_factory = NULL;
	}

	if (g_comInitialized && g_ownsComInitialization) {
		CoUninitialize();
	}

	g_comInitialized = FALSE;
	g_ownsComInitialization = FALSE;
}

IC_CompressionResult IC_EncodeOpaqueImageAsJpeg(
	const WCHAR* imagePath,
	float jpegQuality,
	BYTE** jpegData,
	ULONG* jpegSize) {
	IWICBitmapDecoder* decoder = NULL;
	IWICBitmapFrameDecode* sourceFrame = NULL;
	IWICFormatConverter* alphaConverter = NULL;
	IWICFormatConverter* jpegConverter = NULL;
	IWICBitmapFrameEncode* frameEncoder = NULL;
	IPropertyBag2* propertyBag = NULL;
	IWICBitmapEncoder* encoder = NULL;
	IStream* stream = NULL;
	HGLOBAL memoryHandle = NULL;
	BYTE* row = NULL;
	BYTE* output = NULL;
	UINT width = 0;
	UINT height = 0;
	UINT rowSize = 0;
	UINT y;
	ULONG outputSize = 0;
	BOOL hasTransparency = FALSE;
	HRESULT result;
	IC_CompressionResult status = IC_COMPRESSION_FAILED;

	if (!imagePath || !jpegData || !jpegSize || !g_factory ||
		jpegQuality <= 0.0f || jpegQuality > 1.0f) {
		return IC_COMPRESSION_FAILED;
	}

	*jpegData = NULL;
	*jpegSize = 0;

	result = IWICImagingFactory_CreateDecoderFromFilename(
		g_factory,
		imagePath,
		NULL,
		GENERIC_READ,
		WICDecodeMetadataCacheOnLoad,
		&decoder);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapDecoder_GetFrame(decoder, 0, &sourceFrame);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapFrameDecode_GetSize(sourceFrame, &width, &height);
	if (FAILED(result) || width == 0 || height == 0 || width > UINT_MAX / 4 ||
		width > INT_MAX || height > INT_MAX) {
		goto cleanup;
	}

	rowSize = width * 4;
	row = (BYTE*)malloc(rowSize);
	if (!row) {
		goto cleanup;
	}

	result = IWICImagingFactory_CreateFormatConverter(g_factory, &alphaConverter);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICFormatConverter_Initialize(
		alphaConverter,
		(IWICBitmapSource*)sourceFrame,
		&GUID_WICPixelFormat32bppBGRA,
		WICBitmapDitherTypeNone,
		NULL,
		0.0,
		WICBitmapPaletteTypeCustom);
	if (FAILED(result)) {
		goto cleanup;
	}

	for (y = 0; y < height; ++y) {
		WICRect rect = { 0, (INT)y, (INT)width, 1 };
		UINT x;

		result = IWICFormatConverter_CopyPixels(alphaConverter, &rect, rowSize, rowSize, row);
		if (FAILED(result)) {
			goto cleanup;
		}

		for (x = 0; x < width; ++x) {
			if (row[x * 4 + 3] != 0xff) {
				hasTransparency = TRUE;
				break;
			}
		}

		if (hasTransparency) {
			break;
		}
	}

	if (hasTransparency) {
		status = IC_COMPRESSION_SKIPPED;
		goto cleanup;
	}

	result = CreateStreamOnHGlobal(NULL, TRUE, &stream);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICImagingFactory_CreateEncoder(
		g_factory,
		&GUID_ContainerFormatJpeg,
		NULL,
		&encoder);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapEncoder_Initialize(encoder, stream, WICBitmapEncoderNoCache);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapEncoder_CreateNewFrame(encoder, &frameEncoder, &propertyBag);
	if (FAILED(result)) {
		goto cleanup;
	}

	{
		PROPBAG2 option = { 0 };
		VARIANT quality;

		option.pstrName = L"ImageQuality";
		VariantInit(&quality);
		quality.vt = VT_R4;
		quality.fltVal = jpegQuality;
		result = IPropertyBag2_Write(propertyBag, 1, &option, &quality);
		VariantClear(&quality);
	}
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapFrameEncode_Initialize(frameEncoder, propertyBag);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapFrameEncode_SetSize(frameEncoder, width, height);
	if (FAILED(result)) {
		goto cleanup;
	}

	{
		WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat24bppBGR;
		result = IWICBitmapFrameEncode_SetPixelFormat(frameEncoder, &pixelFormat);
		if (FAILED(result) || !IsEqualGUID(&pixelFormat, &GUID_WICPixelFormat24bppBGR)) {
			goto cleanup;
		}
	}

	result = IWICImagingFactory_CreateFormatConverter(g_factory, &jpegConverter);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICFormatConverter_Initialize(
		jpegConverter,
		(IWICBitmapSource*)sourceFrame,
		&GUID_WICPixelFormat24bppBGR,
		WICBitmapDitherTypeNone,
		NULL,
		0.0,
		WICBitmapPaletteTypeCustom);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapFrameEncode_WriteSource(
		frameEncoder,
		(IWICBitmapSource*)jpegConverter,
		NULL);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapFrameEncode_Commit(frameEncoder);
	if (FAILED(result)) {
		goto cleanup;
	}

	result = IWICBitmapEncoder_Commit(encoder);
	if (FAILED(result)) {
		goto cleanup;
	}

	{
		STATSTG stats;
		void* memory;

		result = IStream_Stat(stream, &stats, STATFLAG_NONAME);
		if (FAILED(result) || stats.cbSize.QuadPart == 0 || stats.cbSize.QuadPart > ULONG_MAX) {
			goto cleanup;
		}

		result = GetHGlobalFromStream(stream, &memoryHandle);
		if (FAILED(result)) {
			goto cleanup;
		}

		memory = GlobalLock(memoryHandle);
		if (!memory) {
			goto cleanup;
		}

		outputSize = (ULONG)stats.cbSize.QuadPart;
		output = (BYTE*)malloc(outputSize);
		if (output) {
			memcpy(output, memory, outputSize);
		}
		GlobalUnlock(memoryHandle);
	}

	if (!output) {
		goto cleanup;
	}

	*jpegData = output;
	*jpegSize = outputSize;
	output = NULL;
	status = IC_COMPRESSION_SUCCEEDED;

cleanup:
	free(output);
	free(row);
	ReleaseUnknown((IUnknown**)&jpegConverter);
	ReleaseUnknown((IUnknown**)&alphaConverter);
	ReleaseUnknown((IUnknown**)&frameEncoder);
	ReleaseUnknown((IUnknown**)&propertyBag);
	ReleaseUnknown((IUnknown**)&encoder);
	ReleaseUnknown((IUnknown**)&sourceFrame);
	ReleaseUnknown((IUnknown**)&decoder);
	ReleaseUnknown((IUnknown**)&stream);
	return status;
}

IC_CompressionResult IC_EncodeOversizedImageForPdf(
	const WCHAR* imagePath,
	UINT maximumSourceWidth,
	UINT targetWidth,
	float jpegQuality,
	BYTE** imageData,
	ULONG* imageSize,
	BOOL* isPng,
	UINT* resizedWidth,
	UINT* resizedHeight) {
	IWICBitmapDecoder* decoder = NULL;
	IWICBitmapFrameDecode* sourceFrame = NULL;
	IWICFormatConverter* alphaConverter = NULL;
	IWICFormatConverter* jpegConverter = NULL;
	IWICBitmapScaler* scaler = NULL;
	IWICBitmapFrameEncode* frameEncoder = NULL;
	IPropertyBag2* propertyBag = NULL;
	IWICBitmapEncoder* encoder = NULL;
	IStream* stream = NULL;
	HGLOBAL memoryHandle = NULL;
	BYTE* row = NULL;
	BYTE* output = NULL;
	UINT width = 0;
	UINT height = 0;
	UINT outputWidth = 0;
	UINT outputHeight = 0;
	UINT rowSize = 0;
	UINT y;
	ULONG outputSize = 0;
	BOOL hasTransparency = FALSE;
	HRESULT result;
	IC_CompressionResult status = IC_COMPRESSION_FAILED;

	if (!imagePath || !imageData || !imageSize || !isPng || !resizedWidth ||
		!resizedHeight || !g_factory || targetWidth == 0 ||
		jpegQuality <= 0.0f || jpegQuality > 1.0f) {
		return IC_COMPRESSION_FAILED;
	}

	*imageData = NULL;
	*imageSize = 0;
	*isPng = FALSE;
	*resizedWidth = 0;
	*resizedHeight = 0;

	result = IWICImagingFactory_CreateDecoderFromFilename(
		g_factory, imagePath, NULL, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
	if (FAILED(result)) goto cleanup;

	result = IWICBitmapDecoder_GetFrame(decoder, 0, &sourceFrame);
	if (FAILED(result)) goto cleanup;

	result = IWICBitmapFrameDecode_GetSize(sourceFrame, &width, &height);
	if (FAILED(result) || width == 0 || height == 0 || width <= maximumSourceWidth ||
		width > UINT_MAX / 4 || width > INT_MAX || height > INT_MAX) {
		if (SUCCEEDED(result) && width > 0 && height > 0 && width <= maximumSourceWidth) {
			status = IC_COMPRESSION_SKIPPED;
		}
		goto cleanup;
	}

	double scaledHeight = ((double)height * targetWidth / width) + 0.5;
	if (targetWidth > INT_MAX || scaledHeight > INT_MAX) goto cleanup;
	outputWidth = targetWidth;
	outputHeight = (UINT)scaledHeight;
	if (outputHeight == 0) outputHeight = 1;
	rowSize = width * 4;
	row = (BYTE*)malloc(rowSize);
	if (!row) goto cleanup;

	result = IWICImagingFactory_CreateFormatConverter(g_factory, &alphaConverter);
	if (FAILED(result)) goto cleanup;
	result = IWICFormatConverter_Initialize(
		alphaConverter, (IWICBitmapSource*)sourceFrame, &GUID_WICPixelFormat32bppBGRA,
		WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
	if (FAILED(result)) goto cleanup;

	for (y = 0; y < height; ++y) {
		WICRect rect = { 0, (INT)y, (INT)width, 1 };
		UINT x;
		result = IWICFormatConverter_CopyPixels(alphaConverter, &rect, rowSize, rowSize, row);
		if (FAILED(result)) goto cleanup;
		for (x = 0; x < width; ++x) {
			if (row[x * 4 + 3] != 0xff) {
				hasTransparency = TRUE;
				break;
			}
		}
		if (hasTransparency) break;
	}

	result = IWICImagingFactory_CreateBitmapScaler(g_factory, &scaler);
	if (FAILED(result)) goto cleanup;
	result = IWICBitmapScaler_Initialize(
		scaler, (IWICBitmapSource*)alphaConverter, outputWidth, outputHeight,
		WICBitmapInterpolationModeFant);
	if (FAILED(result)) goto cleanup;

	result = CreateStreamOnHGlobal(NULL, TRUE, &stream);
	if (FAILED(result)) goto cleanup;
	result = IWICImagingFactory_CreateEncoder(
		g_factory,
		hasTransparency ? &GUID_ContainerFormatPng : &GUID_ContainerFormatJpeg,
		NULL,
		&encoder);
	if (FAILED(result)) goto cleanup;
	result = IWICBitmapEncoder_Initialize(encoder, stream, WICBitmapEncoderNoCache);
	if (FAILED(result)) goto cleanup;
	result = IWICBitmapEncoder_CreateNewFrame(encoder, &frameEncoder, &propertyBag);
	if (FAILED(result)) goto cleanup;

	if (!hasTransparency) {
		PROPBAG2 option = { 0 };
		VARIANT quality;
		option.pstrName = L"ImageQuality";
		VariantInit(&quality);
		quality.vt = VT_R4;
		quality.fltVal = jpegQuality;
		result = IPropertyBag2_Write(propertyBag, 1, &option, &quality);
		VariantClear(&quality);
		if (FAILED(result)) goto cleanup;
	}

	result = IWICBitmapFrameEncode_Initialize(frameEncoder, propertyBag);
	if (FAILED(result)) goto cleanup;
	result = IWICBitmapFrameEncode_SetSize(frameEncoder, outputWidth, outputHeight);
	if (FAILED(result)) goto cleanup;
	{
		WICPixelFormatGUID pixelFormat = hasTransparency
			? GUID_WICPixelFormat32bppBGRA
			: GUID_WICPixelFormat24bppBGR;
		result = IWICBitmapFrameEncode_SetPixelFormat(frameEncoder, &pixelFormat);
		if (FAILED(result) || !IsEqualGUID(&pixelFormat,
			hasTransparency ? &GUID_WICPixelFormat32bppBGRA : &GUID_WICPixelFormat24bppBGR)) {
			goto cleanup;
		}
	}

	if (hasTransparency) {
		result = IWICBitmapFrameEncode_WriteSource(frameEncoder, (IWICBitmapSource*)scaler, NULL);
	}
	else {
		result = IWICImagingFactory_CreateFormatConverter(g_factory, &jpegConverter);
		if (FAILED(result)) goto cleanup;
		result = IWICFormatConverter_Initialize(
			jpegConverter, (IWICBitmapSource*)scaler, &GUID_WICPixelFormat24bppBGR,
			WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
		if (FAILED(result)) goto cleanup;
		result = IWICBitmapFrameEncode_WriteSource(frameEncoder, (IWICBitmapSource*)jpegConverter, NULL);
	}
	if (FAILED(result)) goto cleanup;
	result = IWICBitmapFrameEncode_Commit(frameEncoder);
	if (FAILED(result)) goto cleanup;
	result = IWICBitmapEncoder_Commit(encoder);
	if (FAILED(result)) goto cleanup;

	{
		STATSTG stats;
		void* memory;
		result = IStream_Stat(stream, &stats, STATFLAG_NONAME);
		if (FAILED(result) || stats.cbSize.QuadPart == 0 || stats.cbSize.QuadPart > ULONG_MAX) goto cleanup;
		result = GetHGlobalFromStream(stream, &memoryHandle);
		if (FAILED(result)) goto cleanup;
		memory = GlobalLock(memoryHandle);
		if (!memory) goto cleanup;
		outputSize = (ULONG)stats.cbSize.QuadPart;
		output = (BYTE*)malloc(outputSize);
		if (output) memcpy(output, memory, outputSize);
		GlobalUnlock(memoryHandle);
	}
	if (!output) goto cleanup;

	*imageData = output;
	*imageSize = outputSize;
	*isPng = hasTransparency;
	*resizedWidth = outputWidth;
	*resizedHeight = outputHeight;
	output = NULL;
	status = IC_COMPRESSION_SUCCEEDED;

cleanup:
	free(output);
	free(row);
	ReleaseUnknown((IUnknown**)&jpegConverter);
	ReleaseUnknown((IUnknown**)&scaler);
	ReleaseUnknown((IUnknown**)&frameEncoder);
	ReleaseUnknown((IUnknown**)&propertyBag);
	ReleaseUnknown((IUnknown**)&encoder);
	ReleaseUnknown((IUnknown**)&alphaConverter);
	ReleaseUnknown((IUnknown**)&sourceFrame);
	ReleaseUnknown((IUnknown**)&decoder);
	ReleaseUnknown((IUnknown**)&stream);
	return status;
}
