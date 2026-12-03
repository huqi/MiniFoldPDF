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
    LOG_ERROR(MODULE_PDF, L"PDF 库错误：0x%04X，详细信息：0x%04X", (unsigned int)error_no, (unsigned int)detail_no);
}

// Convert a Windows path only when the active code page can represent every character.
static char* WCharToLocalCodePage(const WCHAR* wstr) {
    BOOL usedDefaultCharacter = FALSE;
    UINT codePage = GetACP();
    DWORD flags = codePage == CP_UTF8 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS;
    LPBOOL usedDefaultCharacterPointer = codePage == CP_UTF8 ? NULL : &usedDefaultCharacter;
    if (!wstr) return NULL;

    int size = WideCharToMultiByte(
        codePage, flags, wstr, -1, NULL, 0, NULL, usedDefaultCharacterPointer);
    if (size <= 0 || usedDefaultCharacter) return NULL;

    char* str = (char*)malloc((size_t)size);
    if (!str) return NULL;

    usedDefaultCharacter = FALSE;
    int result = WideCharToMultiByte(
        codePage, flags, wstr, -1, str, size, NULL, usedDefaultCharacterPointer);
    if (result <= 0 || usedDefaultCharacter) {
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

static IC_ImageSettings LoadImageSettings(void) {
    IC_ImageSettings settings = { 0.88f, FALSE, FALSE };
    WCHAR path[MAX_PATH];
    WCHAR qualityText[16];
    WCHAR resizeText[16];
    WCHAR showImageNamesText[16];
    int quality;
    BOOL resizeToA4;
    BOOL showImageNames;

    if (!GetSettingsPath(path, MAX_PATH)) {
        LOG_WARN(MODULE_PDF, L"无法获取配置文件路径，将使用默认图片设置");
        return settings;
    }

    DWORD attributes = GetFileAttributesW(path);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
            LOG_WARN(MODULE_PDF, L"无法访问 MiniFoldPDF.ini，将使用默认图片设置");
            return settings;
        }
        if (!WriteDefaultSettings(path)) {
            LOG_WARN(MODULE_PDF, L"无法创建 MiniFoldPDF.ini，将使用默认图片设置");
            return settings;
        }
        LOG_INFO(MODULE_PDF, L"已创建默认配置文件 MiniFoldPDF.ini");
    }

    GetPrivateProfileStringW(L"ImageCompression", L"JpegQuality", L"", qualityText,
        (DWORD)_countof(qualityText), path);
    GetPrivateProfileStringW(L"ImageCompression", L"ResizeToA4", L"", resizeText,
        (DWORD)_countof(resizeText), path);
    GetPrivateProfileStringW(L"ImageCompression", L"ShowImageNames", L"", showImageNamesText,
        (DWORD)_countof(showImageNamesText), path);

    if (*qualityText) {
        if (ParseJpegQuality(qualityText, &quality)) {
            settings.jpegQuality = (float)quality / 100.0f;
        }
        else {
            LOG_WARN(MODULE_PDF, L"JpegQuality 配置无效，将使用默认值 88");
        }
    }

    if (*resizeText) {
        if (ParseResizeSetting(resizeText, &resizeToA4)) {
            settings.resizeToA4 = resizeToA4;
        }
        else {
            LOG_WARN(MODULE_PDF, L"ResizeToA4 配置无效，将使用默认值 false");
        }
    }

    if (*showImageNamesText) {
        if (ParseResizeSetting(showImageNamesText, &showImageNames)) {
            settings.showImageNames = showImageNames;
        }
        else {
            LOG_WARN(MODULE_PDF, L"ShowImageNames 配置无效，将使用默认值 false");
        }
    }
    else if (attributes != INVALID_FILE_ATTRIBUTES &&
        !WritePrivateProfileStringW(L"ImageCompression", L"ShowImageNames", L"false", path)) {
        LOG_WARN(MODULE_PDF, L"无法向 MiniFoldPDF.ini 添加 ShowImageNames，将使用默认值 false");
    }

    return settings;
}
IC_ImageSettings IC_LoadImageSettings(const IC_SettingsOverrides* settingsOverrides) {
    IC_ImageSettings settings = LoadImageSettings();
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

void IC_PrintResolvedImageSettings(const IC_ImageSettings* settings) {
    if (!settings) return;
    wprintf(L"  ------------------------------------------------------------\n");
    wprintf(L"当前图片设置：\n");
    wprintf(L"  JPEG 质量：%d%%\n", (int)(settings->jpegQuality * 100.0f + 0.5f));
    wprintf(L"  缩放至 A4：%ls\n", settings->resizeToA4 ? L"是" : L"否");
    wprintf(L"  显示图片文件名：%ls\n", settings->showImageNames ? L"是" : L"否");
    wprintf(L"  ------------------------------------------------------------\n\n");
}

void IC_PrintImageSettings(const IC_SettingsOverrides* settingsOverrides) {
    IC_ImageSettings settings = IC_LoadImageSettings(settingsOverrides);
    IC_PrintResolvedImageSettings(&settings);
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
        LOG_WARN(MODULE_PDF, L"图片缩放失败，将保留原图：%ls", fileName);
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
        LOG_DEBUG(MODULE_PDF, L"图片已缩放为 %u x %u：%ls", resizedWidth, resizedHeight, fileName);
    }
    else {
        LOG_WARN(MODULE_PDF, L"无法将缩放后的图片加入 PDF，将保留原图：%ls", fileName);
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
        LOG_WARN(MODULE_PDF, L"图片压缩失败，将保留原图：%ls", fileName);
        return NULL;
    }
    if (result == IC_COMPRESSION_SKIPPED) {
        LOG_DEBUG(MODULE_PDF, L"图片包含透明区域，将保留原图：%ls", fileName);
        return NULL;
    }

    ULONGLONG originalSize = 0;
    if (!GetImageFileSize(path, &originalSize)) {
        LOG_WARN(MODULE_PDF, L"无法读取原图大小，将保留原图：%ls", fileName);
        free(jpegData);
        return NULL;
    }

    if (!IsCompressionWorthwhile(originalSize, jpegSize)) {
        LOG_DEBUG(MODULE_PDF, L"压缩节省不足 1%%，将保留原图：%ls", fileName);
        free(jpegData);
        return NULL;
    }

    HPDF_Image image = HPDF_LoadJpegImageFromMem(pdf, jpegData, jpegSize);
    if (image) {
        if (originalSizeOut) *originalSizeOut = originalSize;
        if (compressedSizeOut) *compressedSizeOut = jpegSize;
    }
    else {
        LOG_WARN(MODULE_PDF, L"无法将压缩图片加入 PDF，将保留原图：%ls", fileName);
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
    const IC_ImageSettings* settings,
    PdfGenerationStats* generationStats,
    DirectoryPdfStats* directoryStats) {
    WCHAR fullPath[IC_MAX_PATH];
    swprintf(fullPath, IC_MAX_PATH, L"%s\\%s", directory->path, imageInfo->fileName);
    if (settings->showImageNames) {
        Logger_CurrentItem(imageInfo->fileName);
    }

    char* localPath = WCharToLocalCodePage(fullPath);
    if (!localPath) {
        LOG_WARN(MODULE_PDF, L"无法转换文件路径：%ls", fullPath);
        generationStats->processedImages++;
        Logger_Progress(L"PDF 处理进度", generationStats->processedImages, generationStats->totalImages);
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
        LOG_WARN(MODULE_PDF, L"无法加载图片：%ls", imageInfo->fileName);
    }

    free(localPath);
    generationStats->processedImages++;
    Logger_Progress(L"PDF 处理进度", generationStats->processedImages, generationStats->totalImages);
}

static void AddDirectoryImages(
    HPDF_Doc pdf,
    const DirectoryInfo* directory,
    BOOL compressionReady,
    const IC_ImageSettings* settings,
    PdfGenerationStats* generationStats,
    DirectoryPdfStats* directoryStats) {
    for (int i = 0; i < directory->imageCount; ++i) {
        AddImageToPdf(pdf, directory, &directory->images[i], compressionReady,
            settings, generationStats, directoryStats);
    }
    if (directory->imageCount > 0) wprintf(L"\n");
}

static void AdvanceSkippedDirectory(const DirectoryInfo* directory, const IC_ImageSettings* settings,
    PdfGenerationStats* generationStats) {
    // Keep progress consistent even when a PDF document cannot be created.
    for (int i = 0; i < directory->imageCount; ++i) {
        if (settings->showImageNames) {
            Logger_CurrentItem(directory->images[i].fileName);
        }
        generationStats->processedImages++;
        Logger_Progress(L"PDF 处理进度", generationStats->processedImages, generationStats->totalImages);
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
        LOG_ERROR(MODULE_PDF, L"无法转换 PDF 文件路径：%ls", pdfPath);
        return;
    }

    if (HPDF_SaveToFile(pdf, localSavePath) == HPDF_OK) {
        // Failed saves are excluded from the completed-PDF totals.
        wprintf(L"  PDF 已生成：%ls\n", pdfPath);
        generationStats->generatedPdfs++;
        generationStats->includedImages += directoryStats->includedImages;
        generationStats->compressedImages += directoryStats->compressedImages;
        generationStats->originalCompressedBytes += directoryStats->originalCompressedBytes;
        generationStats->compressedBytes += directoryStats->compressedBytes;
    }
    else {
        LOG_ERROR(MODULE_PDF, L"无法保存 PDF：%ls", pdfPath);
    }
    free(localSavePath);
}

static BOOL BuildDirectoryPdfPath(
    const WCHAR* directoryPath,
    WCHAR* pdfPath,
    size_t pdfPathCount,
    WCHAR* directoryName,
    size_t directoryNameCount) {
    WCHAR normalizedPath[IC_MAX_PATH];
    if (!directoryPath || directoryPath[0] == L'\0' || !pdfPath || !directoryName ||
        wcscpy_s(normalizedPath, _countof(normalizedPath), directoryPath) != 0) {
        return FALSE;
    }

    size_t pathLength = wcslen(normalizedPath);
    while (pathLength > 1 &&
        (normalizedPath[pathLength - 1] == L'\\' || normalizedPath[pathLength - 1] == L'/') &&
        !(pathLength == 3 && normalizedPath[1] == L':')) {
        normalizedPath[--pathLength] = L'\0';
    }

    const WCHAR* lastSlash = wcsrchr(normalizedPath, L'\\');
    const WCHAR* lastForwardSlash = wcsrchr(normalizedPath, L'/');
    if (lastForwardSlash && (!lastSlash || lastForwardSlash > lastSlash)) lastSlash = lastForwardSlash;
    const WCHAR* name = lastSlash ? lastSlash + 1 : normalizedPath;
    if (!*name) name = L"root";
    if (wcscpy_s(directoryName, directoryNameCount, name) != 0) return FALSE;

    BOOL hasTrailingSeparator =
        normalizedPath[pathLength - 1] == L'\\' || normalizedPath[pathLength - 1] == L'/';
    int written = swprintf_s(pdfPath, pdfPathCount,
        hasTrailingSeparator ? L"%s%s.pdf" : L"%s\\%s.pdf", normalizedPath, directoryName);
    return written >= 0;
}

static void GenerateDirectoryPdf(
    const DirectoryInfo* directory,
    BOOL compressionReady,
    const IC_ImageSettings* settings,
    PdfGenerationStats* generationStats) {
    WCHAR pdfPath[IC_MAX_PATH];
    WCHAR directoryName[IC_MAX_FILENAME];
    if (!BuildDirectoryPdfPath(directory->path, pdfPath, _countof(pdfPath),
        directoryName, _countof(directoryName))) {
        LOG_ERROR(MODULE_PDF, L"PDF 文件路径过长或无效，已跳过目录");
        AdvanceSkippedDirectory(directory, settings, generationStats);
        return;
    }

    HPDF_Doc pdf = HPDF_New(pdf_error_handler, NULL);
    if (!pdf) {
        LOG_ERROR(MODULE_PDF, L"无法为文件夹创建 PDF：%ls", directoryName);
        AdvanceSkippedDirectory(directory, settings, generationStats);
        return;
    }

    HPDF_SetCompressionMode(pdf, HPDF_COMP_ALL);
    wprintf(L"\n正在生成 PDF：%ls\n", directoryName);
    DirectoryPdfStats directoryStats = { 0 };
    AddDirectoryImages(pdf, directory, compressionReady, settings, generationStats, &directoryStats);
    SaveDirectoryPdf(pdf, pdfPath, &directoryStats, generationStats);
    HPDF_Free(pdf);
}

void IC_GeneratePDFs(const ImageCollector* collector, const IC_SettingsOverrides* settingsOverrides) {
    IC_ImageSettings settings = IC_LoadImageSettings(settingsOverrides);
    IC_GeneratePDFsWithSettings(collector, &settings);
}

void IC_GeneratePDFsWithSettings(
    const ImageCollector* collector,
    const IC_ImageSettings* settings) {
    if (!collector || !settings) return;

    ULONGLONG startTime = GetTickCount64();
    IC_ImageSettings imageSettings = *settings;
    PdfGenerationStats stats = { 0 };
    stats.totalImages = collector->totalImages;

    BOOL compressionReady = IC_ImageCompressionInitialize();
    if (!compressionReady) {
        LOG_WARN(MODULE_PDF, L"图片压缩初始化失败，将使用原图");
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
    Logger_Banner(L"PDF 生成完成");
    wprintf(L"目录：%d 个（其中含图片 %d 个）\n",
        collector->dirCount, stats.imageDirectories);
    wprintf(L"图片：%d/%d 张成功加入 PDF\n",
        stats.includedImages, collector->totalImages);
    wprintf(L"PDF：%d 个\n", stats.generatedPdfs);

    if (stats.originalCompressedBytes > 0) {
        double reductionPercent =
            (double)(stats.originalCompressedBytes - stats.compressedBytes) * 100.0 /
            (double)stats.originalCompressedBytes;
        wprintf(L"压缩图片：%d 张；总体节省 %.1f%%（%.2f MB -> %.2f MB）\n",
            stats.compressedImages, reductionPercent,
            (double)stats.originalCompressedBytes / (1024.0 * 1024.0),
            (double)stats.compressedBytes / (1024.0 * 1024.0));
    }
    else {
        wprintf(L"压缩图片：" L"0 张；没有可统计的压缩节省\n");
    }
    wprintf(L"PDF 生成耗时：%.2f 秒\n", (double)elapsedMilliseconds / 1000.0);
}
