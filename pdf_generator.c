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
    LOG_ERROR(MODULE_PDF, L"PDF \u5E93\u9519\u8BEF\uFF1A0x%04X\uFF0C\u8BE6\u7EC6\u4FE1\u606F\uFF1A0x%04X", (unsigned int)error_no, (unsigned int)detail_no);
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

typedef struct {
    float jpegQuality;
    BOOL resizeToA4;
    BOOL showImageNames;
} ImageSettings;

static BOOL ParseJpegQuality(const WCHAR* value, int* quality) {
    int parsed = 0;
    const WCHAR* cursor = value;
    if (!value || !*value || !quality) return FALSE;
    while (*cursor) {
        if (*cursor < L'0' || *cursor > L'9') return FALSE;
        parsed = parsed * 10 + (*cursor - L'0');
        if (parsed > 100) return FALSE;
        cursor++;
    }
    if (parsed < 1) return FALSE;
    *quality = parsed;
    return TRUE;
}

static BOOL ParseResizeSetting(const WCHAR* value, BOOL* resizeToA4) {
    if (!value || !resizeToA4) return FALSE;
    if (_wcsicmp(value, L"true") == 0 || wcscmp(value, L"1") == 0) {
        *resizeToA4 = TRUE;
        return TRUE;
    }
    if (_wcsicmp(value, L"false") == 0 || wcscmp(value, L"0") == 0) {
        *resizeToA4 = FALSE;
        return TRUE;
    }
    return FALSE;
}

static BOOL GetSettingsPath(WCHAR* path, DWORD pathCount) {
    DWORD length;
    WCHAR* lastSeparator;
    if (!path || pathCount == 0) return FALSE;
    length = GetModuleFileNameW(NULL, path, pathCount);
    if (length == 0 || length >= pathCount) return FALSE;
    lastSeparator = wcsrchr(path, L'\\');
    if (!lastSeparator) lastSeparator = wcsrchr(path, L'/');
    if (!lastSeparator) return FALSE;
    lastSeparator[1] = L'\0';
    return wcscat_s(path, pathCount, L"MiniFoldPDF.ini") == 0;
}

static BOOL WriteDefaultSettings(const WCHAR* path) {
    static const WCHAR defaultSection[] = L"JpegQuality=88\0ResizeToA4=false\0ShowImageNames=false\0";
    return WritePrivateProfileSectionW(L"ImageCompression", defaultSection, path);
}

static ImageSettings LoadImageSettings(void) {
    ImageSettings settings = { 0.88f, FALSE, FALSE };
    WCHAR path[MAX_PATH];
    WCHAR qualityText[16];
    WCHAR resizeText[16];
    WCHAR showImageNamesText[16];
    int quality;
    BOOL resizeToA4;
    BOOL showImageNames;

    if (!GetSettingsPath(path, MAX_PATH)) {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u83B7\u53D6\u7A0B\u5E8F\u8DEF\u5F84\uFF0C\u5C06\u4F7F\u7528\u9ED8\u8BA4\u56FE\u7247\u8BBE\u7F6E");
        return settings;
    }

    GetPrivateProfileStringW(L"ImageCompression", L"JpegQuality", L"", qualityText,
        (DWORD)_countof(qualityText), path);
    GetPrivateProfileStringW(L"ImageCompression", L"ResizeToA4", L"", resizeText,
        (DWORD)_countof(resizeText), path);
    GetPrivateProfileStringW(L"ImageCompression", L"ShowImageNames", L"", showImageNamesText,
        (DWORD)_countof(showImageNamesText), path);
    if (ParseJpegQuality(qualityText, &quality) && ParseResizeSetting(resizeText, &resizeToA4)) {
        settings.jpegQuality = (float)quality / 100.0f;
        settings.resizeToA4 = resizeToA4;
        if (*showImageNamesText && ParseResizeSetting(showImageNamesText, &showImageNames)) {
            settings.showImageNames = showImageNames;
        }
        else if (!*showImageNamesText) {
            if (!WritePrivateProfileStringW(L"ImageCompression", L"ShowImageNames", L"false", path)) {
                LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u5411 MiniFoldPDF.ini \u6DFB\u52A0 ShowImageNames\uFF0C\u56FE\u7247\u6587\u4EF6\u540D\u663E\u793A\u4FDD\u6301\u5173\u95ED");
            }
        }
        else if (!WritePrivateProfileStringW(L"ImageCompression", L"ShowImageNames", L"false", path)) {
            LOG_WARN(MODULE_PDF, L"ShowImageNames \u8BBE\u7F6E\u65E0\u6548\uFF0C\u56FE\u7247\u6587\u4EF6\u540D\u663E\u793A\u4FDD\u6301\u5173\u95ED");
        }
        return settings;
    }

    if (!WriteDefaultSettings(path)) {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u8BFB\u53D6\u6216\u521B\u5EFA MiniFoldPDF.ini\uFF0C\u5C06\u4F7F\u7528\u9ED8\u8BA4\u56FE\u7247\u8BBE\u7F6E");
    }
    else {
        LOG_INFO(MODULE_PDF, L"\u5DF2\u521B\u5EFA\u9ED8\u8BA4\u914D\u7F6E\u6587\u4EF6 MiniFoldPDF.ini");
    }
    return settings;
}

static ImageSettings GetEffectiveImageSettings(const IC_SettingsOverrides* settingsOverrides) {
    ImageSettings settings = LoadImageSettings();
    if (settingsOverrides) {
        if (settingsOverrides->hasJpegQuality) {
            settings.jpegQuality = (float)settingsOverrides->jpegQuality / 100.0f;
        }
        if (settingsOverrides->hasResizeToA4) {
            settings.resizeToA4 = settingsOverrides->resizeToA4;
        }
        if (settingsOverrides->hasShowImageNames) {
            settings.showImageNames = settingsOverrides->showImageNames;
        }
    }
    return settings;
}

void IC_PrintImageSettings(const IC_SettingsOverrides* settingsOverrides) {
    ImageSettings settings = GetEffectiveImageSettings(settingsOverrides);
    wprintf(L"\u5F53\u524D\u56FE\u7247\u8BBE\u7F6E\uFF1A\n");
    wprintf(L"  JPEG \u8D28\u91CF\uFF1A%d%%\n", (int)(settings.jpegQuality * 100.0f + 0.5f));
    wprintf(L"  \u7F29\u653E\u81F3 A4\uFF1A%ls\n", settings.resizeToA4 ? L"\u662F" : L"\u5426");
    wprintf(L"  \u663E\u793A\u56FE\u7247\u6587\u4EF6\u540D\uFF1A%ls\n", settings.showImageNames ? L"\u662F" : L"\u5426");
    wprintf(L"\n");
}

static HPDF_Image TryLoadResizedImage(
    HPDF_Doc pdf,
    const WCHAR* path,
    const WCHAR* fileName,
    float jpegQuality,
    ULONGLONG* originalSizeOut,
    ULONGLONG* resizedSizeOut) {
    BYTE* imageData = NULL;
    ULONG imageSize = 0;
    BOOL isPng = FALSE;
    UINT resizedWidth = 0;
    UINT resizedHeight = 0;
    IC_CompressionResult result = IC_EncodeOversizedImageForPdf(
        path, 595, 655, jpegQuality, &imageData, &imageSize, &isPng, &resizedWidth, &resizedHeight);

    if (result == IC_COMPRESSION_FAILED) {
        LOG_WARN(MODULE_PDF, L"\u56FE\u7247\u7F29\u653E\u5931\u8D25\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
        return NULL;
    }
    if (result == IC_COMPRESSION_SKIPPED) return NULL;

    HPDF_Image image = isPng
        ? HPDF_LoadPngImageFromMem(pdf, imageData, imageSize)
        : HPDF_LoadJpegImageFromMem(pdf, imageData, imageSize);
    if (image) {
        ULONGLONG originalSize = 0;
        if (GetImageFileSize(path, &originalSize) && originalSize > imageSize) {
            *originalSizeOut = originalSize;
            *resizedSizeOut = imageSize;
        }
        LOG_DEBUG(MODULE_PDF, L"\u56FE\u7247\u5DF2\u7F29\u653E\u4E3A %u x %u\uFF1A%ls", resizedWidth, resizedHeight, fileName);
    }
    else {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u5C06\u7F29\u653E\u540E\u7684\u56FE\u7247\u52A0\u5165 PDF\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
    }
    free(imageData);
    return image;
}

static HPDF_Image TryLoadCompressedImage(
    HPDF_Doc pdf,
    const WCHAR* path,
    const WCHAR* fileName,
    float jpegQuality,
    ULONGLONG* originalSizeOut,
    ULONGLONG* compressedSizeOut) {
    if (originalSizeOut) *originalSizeOut = 0;
    if (compressedSizeOut) *compressedSizeOut = 0;

    BYTE* jpegData = NULL;
    ULONG jpegSize = 0;
    IC_CompressionResult result = IC_EncodeOpaqueImageAsJpeg(path, jpegQuality, &jpegData, &jpegSize);

    if (result == IC_COMPRESSION_FAILED) {
        LOG_WARN(MODULE_PDF, L"\u56FE\u7247\u538B\u7F29\u5931\u8D25\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
        return NULL;
    }
    if (result == IC_COMPRESSION_SKIPPED) {
        LOG_DEBUG(MODULE_PDF, L"\u56FE\u7247\u5305\u542B\u900F\u660E\u533A\u57DF\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
        return NULL;
    }

    ULONGLONG originalSize = 0;
    if (!GetImageFileSize(path, &originalSize)) {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u8BFB\u53D6\u539F\u56FE\u5927\u5C0F\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
        free(jpegData);
        return NULL;
    }

    if (!IsCompressionWorthwhile(originalSize, jpegSize)) {
        LOG_DEBUG(MODULE_PDF, L"\u538B\u7F29\u8282\u7701\u4E0D\u8DB3 1%%\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
        free(jpegData);
        return NULL;
    }

    HPDF_Image image = HPDF_LoadJpegImageFromMem(pdf, jpegData, jpegSize);
    if (image) {
        if (originalSizeOut) *originalSizeOut = originalSize;
        if (compressedSizeOut) *compressedSizeOut = jpegSize;
    }
    else {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u5C06\u538B\u7F29\u56FE\u7247\u52A0\u5165 PDF\uFF0C\u5C06\u4FDD\u7559\u539F\u56FE\uFF1A%ls", fileName);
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

typedef struct {
    int processedImages;
    int totalImages;
    int imageDirectories;
    int includedImages;
    int compressedImages;
    int generatedPdfs;
    ULONGLONG originalCompressedBytes;
    ULONGLONG compressedBytes;
} PdfGenerationStats;

typedef struct {
    int includedImages;
    int compressedImages;
    ULONGLONG originalCompressedBytes;
    ULONGLONG compressedBytes;
} DirectoryPdfStats;

static void AddImageToPdf(
    HPDF_Doc pdf,
    const DirectoryInfo* directory,
    const ImageInfo* imageInfo,
    BOOL compressionReady,
    const ImageSettings* settings,
    PdfGenerationStats* generationStats,
    DirectoryPdfStats* directoryStats) {
    WCHAR fullPath[IC_MAX_PATH];
    swprintf(fullPath, IC_MAX_PATH, L"%s\\%s", directory->path, imageInfo->fileName);
    if (settings->showImageNames) {
        Logger_CurrentItem(imageInfo->fileName);
    }

    char* localPath = WCharToLocalCodePage(fullPath);
    if (!localPath) {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u8F6C\u6362\u6587\u4EF6\u8DEF\u5F84\uFF1A%ls", fullPath);
        generationStats->processedImages++;
        Logger_Progress(L"PDF \u5904\u7406\u8FDB\u5EA6", generationStats->processedImages, generationStats->totalImages);
        return;
    }

    const WCHAR* extension = GetExtensionW(imageInfo->fileName);
    HPDF_Image image = NULL;
    ULONGLONG originalCompressedSize = 0;
    ULONGLONG compressedSize = 0;

    if (compressionReady) {
        if (settings->resizeToA4) {
            image = TryLoadResizedImage(
                pdf, fullPath, imageInfo->fileName, settings->jpegQuality,
                &originalCompressedSize, &compressedSize);
        }
        if (!image) {
            image = TryLoadCompressedImage(
                pdf, fullPath, imageInfo->fileName, settings->jpegQuality,
                &originalCompressedSize, &compressedSize);
        }
    }

    if (!image) {
        if (_wcsicmp(extension, L"jpg") == 0 || _wcsicmp(extension, L"jpeg") == 0) {
            image = HPDF_LoadJpegImageFromFile(pdf, localPath);
        }
        else if (_wcsicmp(extension, L"png") == 0) {
            image = HPDF_LoadPngImageFromFile(pdf, localPath);
        }
        else {
            image = LoadImageViaStb(pdf, localPath);
        }
    }

    if (image) {
        HPDF_Page page = HPDF_AddPage(pdf);
        HPDF_REAL width = HPDF_Image_GetWidth(image);
        HPDF_REAL height = HPDF_Image_GetHeight(image);
        HPDF_Page_SetWidth(page, width);
        HPDF_Page_SetHeight(page, height);
        HPDF_Page_DrawImage(page, image, 0, 0, width, height);
        directoryStats->includedImages++;
        if (originalCompressedSize > 0) {
            directoryStats->compressedImages++;
            directoryStats->originalCompressedBytes += originalCompressedSize;
            directoryStats->compressedBytes += compressedSize;
        }
    }
    else {
        LOG_WARN(MODULE_PDF, L"\u65E0\u6CD5\u52A0\u8F7D\u56FE\u7247\uFF1A%ls", imageInfo->fileName);
    }

    free(localPath);
    generationStats->processedImages++;
    Logger_Progress(L"PDF \u5904\u7406\u8FDB\u5EA6", generationStats->processedImages, generationStats->totalImages);
}

static void AddDirectoryImages(
    HPDF_Doc pdf,
    const DirectoryInfo* directory,
    BOOL compressionReady,
    const ImageSettings* settings,
    PdfGenerationStats* generationStats,
    DirectoryPdfStats* directoryStats) {
    for (int i = 0; i < directory->imageCount; ++i) {
        AddImageToPdf(pdf, directory, &directory->images[i], compressionReady,
            settings, generationStats, directoryStats);
    }
    if (directory->imageCount > 0) wprintf(L"\n");
}

static void AdvanceSkippedDirectory(const DirectoryInfo* directory, const ImageSettings* settings,
    PdfGenerationStats* generationStats) {
    // Keep progress consistent even when a PDF document cannot be created.
    for (int i = 0; i < directory->imageCount; ++i) {
        if (settings->showImageNames) {
            Logger_CurrentItem(directory->images[i].fileName);
        }
        generationStats->processedImages++;
        Logger_Progress(L"PDF \u5904\u7406\u8FDB\u5EA6", generationStats->processedImages, generationStats->totalImages);
    }
    wprintf(L"\n");
}

static void SaveDirectoryPdf(
    HPDF_Doc pdf,
    const WCHAR* pdfPath,
    const DirectoryPdfStats* directoryStats,
    PdfGenerationStats* generationStats) {
    char* localSavePath = WCharToLocalCodePage(pdfPath);
    if (!localSavePath) {
        LOG_ERROR(MODULE_PDF, L"\u65E0\u6CD5\u8F6C\u6362 PDF \u6587\u4EF6\u8DEF\u5F84\uFF1A%ls", pdfPath);
        return;
    }

    if (HPDF_SaveToFile(pdf, localSavePath) == HPDF_OK) {
        // Failed saves are excluded from the completed-PDF totals.
        wprintf(L"  PDF \u5DF2\u751F\u6210\uFF1A%ls\n", pdfPath);
        generationStats->generatedPdfs++;
        generationStats->includedImages += directoryStats->includedImages;
        generationStats->compressedImages += directoryStats->compressedImages;
        generationStats->originalCompressedBytes += directoryStats->originalCompressedBytes;
        generationStats->compressedBytes += directoryStats->compressedBytes;
    }
    else {
        LOG_ERROR(MODULE_PDF, L"\u65E0\u6CD5\u4FDD\u5B58 PDF\uFF1A%ls", pdfPath);
    }
    free(localSavePath);
}

static void GenerateDirectoryPdf(
    const DirectoryInfo* directory,
    BOOL compressionReady,
    const ImageSettings* settings,
    PdfGenerationStats* generationStats) {
    const WCHAR* lastSlash = wcsrchr(directory->path, L'\\');
    const WCHAR* directoryName = lastSlash ? lastSlash + 1 : directory->path;
    WCHAR pdfPath[IC_MAX_PATH];
    swprintf(pdfPath, IC_MAX_PATH, L"%s\\%s.pdf", directory->path, directoryName);

    HPDF_Doc pdf = HPDF_New(pdf_error_handler, NULL);
    if (!pdf) {
        LOG_ERROR(MODULE_PDF, L"\u65E0\u6CD5\u4E3A\u6587\u4EF6\u5939\u521B\u5EFA PDF\uFF1A%ls", directoryName);
        AdvanceSkippedDirectory(directory, settings, generationStats);
        return;
    }

    HPDF_SetCompressionMode(pdf, HPDF_COMP_ALL);
    wprintf(L"\n\u6B63\u5728\u751F\u6210 PDF\uFF1A%ls\n", directoryName);
    DirectoryPdfStats directoryStats = { 0 };
    AddDirectoryImages(pdf, directory, compressionReady, settings, generationStats, &directoryStats);
    SaveDirectoryPdf(pdf, pdfPath, &directoryStats, generationStats);
    HPDF_Free(pdf);
}

void IC_GeneratePDFs(const ImageCollector* collector, const IC_SettingsOverrides* settingsOverrides) {
    if (!collector) return;

    ULONGLONG startTime = GetTickCount64();
    ImageSettings imageSettings = GetEffectiveImageSettings(settingsOverrides);
    PdfGenerationStats stats = { 0 };
    stats.totalImages = collector->totalImages;

    BOOL compressionReady = IC_ImageCompressionInitialize();
    if (!compressionReady) {
        LOG_WARN(MODULE_PDF, L"\u56FE\u7247\u538B\u7F29\u521D\u59CB\u5316\u5931\u8D25\uFF0C\u5C06\u4F7F\u7528\u539F\u56FE");
    }

    for (int d = 0; d < collector->dirCount; d++) {
        const DirectoryInfo* directory = &collector->directories[d];
        if (directory->imageCount == 0) continue;
        stats.imageDirectories++;
        GenerateDirectoryPdf(directory, compressionReady, &imageSettings, &stats);
    }

    if (compressionReady) {
        IC_ImageCompressionShutdown();
    }

    ULONGLONG elapsedMilliseconds = GetTickCount64() - startTime;
    Logger_Banner(L"PDF \u751F\u6210\u5B8C\u6210");
    wprintf(L"\u76EE\u5F55\uFF1A%d \u4E2A\uFF08\u5176\u4E2D\u542B\u56FE\u7247 %d \u4E2A\uFF09\n",
        collector->dirCount, stats.imageDirectories);
    wprintf(L"\u56FE\u7247\uFF1A%d/%d \u5F20\u6210\u529F\u52A0\u5165 PDF\n",
        stats.includedImages, collector->totalImages);
    wprintf(L"PDF\uFF1A%d \u4E2A\n", stats.generatedPdfs);

    if (stats.originalCompressedBytes > 0) {
        double reductionPercent =
            (double)(stats.originalCompressedBytes - stats.compressedBytes) * 100.0 /
            (double)stats.originalCompressedBytes;
        wprintf(L"\u538B\u7F29\u56FE\u7247\uFF1A%d \u5F20\uFF1B\u603B\u4F53\u8282\u7701 %.1f%%\uFF08%.2f MB -> %.2f MB\uFF09\n",
            stats.compressedImages, reductionPercent,
            (double)stats.originalCompressedBytes / (1024.0 * 1024.0),
            (double)stats.compressedBytes / (1024.0 * 1024.0));
    }
    else {
        wprintf(L"\u538B\u7F29\u56FE\u7247\uFF1A" L"0 \u5F20\uFF1B\u6CA1\u6709\u53EF\u7EDF\u8BA1\u7684\u538B\u7F29\u8282\u7701\n");
    }
    wprintf(L"PDF \u751F\u6210\u8017\u65F6\uFF1A%.2f \u79D2\n", (double)elapsedMilliseconds / 1000.0);
}
