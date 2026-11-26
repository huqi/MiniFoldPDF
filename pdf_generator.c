#include "pdf_generator.h"
#include "hpdf.h"
#include "image_compressor.h"
#include <stdio.h>

// Define the stb_image implementation in this translation unit.
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define MODULE_PDF L"PDF_GEN"

// libharu error callback.
void __stdcall pdf_error_handler(HPDF_STATUS error_no, HPDF_STATUS detail_no, void* user_data) {
    LOG_ERROR(MODULE_PDF, L"libharu error: 0x%04X, detail: 0x%04X", (unsigned int)error_no, (unsigned int)detail_no);
}

// Convert a Windows wide-character path to the active ANSI code page.
static char* WCharToLocalCodePage(const WCHAR* wstr) {
    if (!wstr) return NULL;
    
    // libharu and stb_image use narrow paths in this code path.
    int size = WideCharToMultiByte(CP_ACP, 0, wstr, -1, NULL, 0, NULL, NULL);
    if (size <= 0) return NULL;
    
    char* str = (char*)malloc(size);
    if (!str) return NULL;
    
    int result = WideCharToMultiByte(CP_ACP, 0, wstr, -1, str, size, NULL, NULL);
    if (result <= 0) {
        free(str);
        return NULL;
    }
    
    return str;
}

// Return the file extension without its leading dot.
static const WCHAR* GetExtensionW(const WCHAR* filename) {
    const WCHAR* dot = wcsrchr(filename, L'.');
    return (dot && dot != filename) ? dot + 1 : L"";
}

static BOOL GetImageFileSize(const WCHAR* path, ULONGLONG* size) {
    WIN32_FILE_ATTRIBUTE_DATA attributes;
    if (!path || !size || !GetFileAttributesExW(path, GetFileExInfoStandard, &attributes)) {
        return FALSE;
    }

    *size = ((ULONGLONG)attributes.nFileSizeHigh << 32) | attributes.nFileSizeLow;
    return TRUE;
}

static BOOL IsCompressionWorthwhile(ULONGLONG originalSize, ULONG compressedSize) {
    if (originalSize == 0 || (ULONGLONG)compressedSize >= originalSize) {
        return FALSE;
    }

    ULONGLONG requiredSavings = originalSize / 100 + (originalSize % 100 != 0);
    return originalSize - compressedSize >= requiredSavings;
}

static HPDF_Image TryLoadCompressedImage(HPDF_Doc pdf, const WCHAR* path, const WCHAR* fileName) {
    BYTE* jpegData = NULL;
    ULONG jpegSize = 0;
    IC_CompressionResult result = IC_EncodeOpaqueImageAsJpeg(path, &jpegData, &jpegSize);

    if (result == IC_COMPRESSION_FAILED) {
        LOG_WARN(MODULE_PDF, L"Image compression failed; keeping original: %ls", fileName);
        return NULL;
    }
    if (result == IC_COMPRESSION_SKIPPED) {
        LOG_DEBUG(MODULE_PDF, L"Image has transparency; keeping original: %ls", fileName);
        return NULL;
    }

    ULONGLONG originalSize = 0;
    if (!GetImageFileSize(path, &originalSize)) {
        LOG_WARN(MODULE_PDF, L"Could not read original image size; keeping original: %ls", fileName);
        free(jpegData);
        return NULL;
    }

    if (!IsCompressionWorthwhile(originalSize, jpegSize)) {
        LOG_DEBUG(MODULE_PDF, L"Compression saves less than 1%%; keeping original: %ls", fileName);
        free(jpegData);
        return NULL;
    }

    HPDF_Image image = HPDF_LoadJpegImageFromMem(pdf, jpegData, jpegSize);
    if (image) {
        LOG_INFO(MODULE_PDF, L"Image compressed: %ls (%llu -> %lu bytes, JPEG quality 88)",
            fileName, originalSize, jpegSize);
    }
    else {
        LOG_WARN(MODULE_PDF, L"Could not add compressed image to PDF; keeping original: %ls", fileName);
    }

    free(jpegData);
    return image;
}

// Decode unsupported formats through stb_image as a fallback.
static HPDF_Image LoadImageViaStb(HPDF_Doc pdf, const char* u8Path) {
    int width, height, channels;
    // Decode the image as RGB for libharu.
    unsigned char* data = stbi_load(u8Path, &width, &height, &channels, 3);
    if (!data) return NULL;

    HPDF_Image img = HPDF_LoadRawImageFromMem(pdf, data, width, height, HPDF_CS_DEVICE_RGB, 8);
    stbi_image_free(data);
    return img;
}

void IC_GeneratePDFs(const ImageCollector* collector) {
    if (!collector) return;

    BOOL compressionReady = IC_ImageCompressionInitialize();
    if (!compressionReady) {
        LOG_WARN(MODULE_PDF, L"Image compression initialization failed; using original images");
    }

    for (int d = 0; d < collector->dirCount; d++) {
        DirectoryInfo* dir = &collector->directories[d];
        if (dir->imageCount == 0) continue;

        // Build the PDF path in the image directory.
        const WCHAR* lastSlash = wcsrchr(dir->path, L'\\');
        const WCHAR* dirName = lastSlash ? lastSlash + 1 : dir->path;
        WCHAR pdfPath[IC_MAX_PATH];
        swprintf(pdfPath, IC_MAX_PATH, L"%s\\%s.pdf", dir->path, dirName);

        HPDF_Doc pdf = HPDF_New(pdf_error_handler, NULL);
        if (!pdf) continue;

        HPDF_SetCompressionMode(pdf, HPDF_COMP_ALL); // Compress PDF streams.

        LOG_INFO(MODULE_PDF, L"Creating PDF for folder [%ls]...", dirName);

        // Add images in the collector order.
        for (int i = 0; i < dir->imageCount; i++) {
            WCHAR fullPath[IC_MAX_PATH];
            swprintf(fullPath, IC_MAX_PATH, L"%s\\%s", dir->path, dir->images[i].fileName);

            char* u8Path = WCharToLocalCodePage(fullPath);
            
            if (!u8Path) {
                LOG_WARN(MODULE_PDF, L"Could not convert path: %ls", fullPath);
                continue;
            }

            LOG_INFO(MODULE_PDF, L"Processing file: %ls", fullPath);

            const WCHAR* ext = GetExtensionW(dir->images[i].fileName);
            HPDF_Image image = NULL;

            // Try in-memory compression first; fall back to the original image.
            if (compressionReady) {
                image = TryLoadCompressedImage(pdf, fullPath, dir->images[i].fileName);
            }

            if (!image) {
                if (_wcsicmp(ext, L"jpg") == 0 || _wcsicmp(ext, L"jpeg") == 0) {
                    image = HPDF_LoadJpegImageFromFile(pdf, u8Path);
                }
                else if (_wcsicmp(ext, L"png") == 0) {
                    image = HPDF_LoadPngImageFromFile(pdf, u8Path);
                }
                else {
                    image = LoadImageViaStb(pdf, u8Path);
                }
            }

            if (image) {
                HPDF_Page page = HPDF_AddPage(pdf);
                HPDF_REAL w = HPDF_Image_GetWidth(image);
                HPDF_REAL h = HPDF_Image_GetHeight(image);
                HPDF_Page_SetWidth(page, w);
                HPDF_Page_SetHeight(page, h);
                HPDF_Page_DrawImage(page, image, 0, 0, w, h);
            }
            else {
                LOG_WARN(MODULE_PDF, L"Could not load image: %ls", dir->images[i].fileName);
            }
            free(u8Path);
        }

        // Save the generated PDF.
        char* u8SavePath = WCharToLocalCodePage(pdfPath);
        if (u8SavePath) {
            if (HPDF_SaveToFile(pdf, u8SavePath) == HPDF_OK) {
                LOG_INFO(MODULE_PDF, L"PDF saved: %ls", pdfPath);
            }
            free(u8SavePath);
        }
        HPDF_Free(pdf);
    }

    if (compressionReady) {
        IC_ImageCompressionShutdown();
    }
}