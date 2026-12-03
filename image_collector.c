// image_collector.c
#include "image_collector.h"
#include "pdf_generator.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <locale.h>
#include <io.h>
#include <fcntl.h>



#define MODULE_IC L"IMAGE_COLLECTOR"

// ==================== 内部辅助函数声明 ====================
static BOOL IsImageFileW(const WCHAR* filename);
static int NaturalCompareW(const WCHAR* a, const WCHAR* b);
static void SortImagesNaturalW(DirectoryInfo* dir);
static BOOL AddImageToDirectoryW(DirectoryInfo* dir, const WCHAR* filename);
static DirectoryInfo* FindOrCreateDirectoryW(ImageCollector* collector, const WCHAR* path);
static BOOL RecursiveScanDirectoryW(ImageCollector* collector, const WCHAR* path, unsigned int depth);

typedef struct {
    size_t capacity;
} ImageArrayHeader;

static void FreeImageArray(ImageInfo* images) {
    if (images) free((unsigned char*)images - sizeof(ImageArrayHeader));
}

// ==================== 内部辅助函数实现 ====================

// 检查是否为图片文件
static BOOL IsImageFileW(const WCHAR* filename) {
    if (!filename || filename[0] == L'\0') return FALSE;

    const WCHAR* dot = wcsrchr(filename, L'.');
    if (!dot || dot == filename) return FALSE;

    WCHAR ext[16] = { 0 };
    const WCHAR* p = dot + 1;
    int i = 0;
    while (*p && i < 15) {
        ext[i++] = towlower(*p++);
    }
    ext[i] = L'\0';

    // 推荐的扩展列表
    const WCHAR* supported[] = { 
        L"jpg", L"jpeg", L"png", L"gif", L"bmp", 
        L"webp", L"tiff", L"tif", L"ico", L"avif" 
    };

    for (int j = 0; j < sizeof(supported) / sizeof(supported[0]); j++) {
        if (wcscmp(ext, supported[j]) == 0) return TRUE;
    }
    return FALSE;
}

// 自然排序比较函数
static int NaturalCompareW(const WCHAR* a, const WCHAR* b) {
    if (!a || !b) return 0;

    while (*a && *b) {
        if (iswdigit(*a) && iswdigit(*b)) {
            const WCHAR* numberA = a;
            const WCHAR* numberB = b;
            const WCHAR* significantA;
            const WCHAR* significantB;
            const WCHAR* endA;
            const WCHAR* endB;
            size_t lengthA;
            size_t lengthB;

            while (*numberA == L'0') numberA++;
            while (*numberB == L'0') numberB++;
            significantA = numberA;
            significantB = numberB;
            while (iswdigit(*numberA)) numberA++;
            while (iswdigit(*numberB)) numberB++;
            endA = numberA;
            endB = numberB;
            lengthA = (size_t)(endA - significantA);
            lengthB = (size_t)(endB - significantB);

            if (lengthA != lengthB) return lengthA < lengthB ? -1 : 1;
            for (size_t i = 0; i < lengthA; ++i) {
                if (significantA[i] != significantB[i]) {
                    return significantA[i] < significantB[i] ? -1 : 1;
                }
            }

            while (iswdigit(*a)) a++;
            while (iswdigit(*b)) b++;
        }
        else {
            WCHAR ca = towlower(*a);
            WCHAR cb = towlower(*b);
            if (ca < cb) return -1;
            if (ca > cb) return 1;
            a++;
            b++;
        }
    }

    if (*a) return 1;
    if (*b) return -1;
    return 0;
}

// 对目录中的图片进行自然排序
static void SortImagesNaturalW(DirectoryInfo* dir) {
    if (!dir || dir->imageCount <= 1) return;

    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"开始排序目录: %s (%d个文件)",
        dir->path, dir->imageCount);

    ImageInfo* temporary = (ImageInfo*)malloc((size_t)dir->imageCount * sizeof(*temporary));
    if (!temporary) {
        for (int i = 0; i < dir->imageCount - 1; i++) {
            for (int j = 0; j < dir->imageCount - i - 1; j++) {
                if (NaturalCompareW(dir->images[j].fileName, dir->images[j + 1].fileName) > 0) {
                    ImageInfo temp = dir->images[j];
                    dir->images[j] = dir->images[j + 1];
                    dir->images[j + 1] = temp;
                }
            }
        }
        return;
    }

    for (int width = 1; width < dir->imageCount; width *= 2) {
        for (int start = 0; start < dir->imageCount; start += width * 2) {
            int middle = start + width < dir->imageCount ? start + width : dir->imageCount;
            int end = middle + width < dir->imageCount ? middle + width : dir->imageCount;
            int left = start;
            int right = middle;
            int output = start;

            while (left < middle && right < end) {
                if (NaturalCompareW(dir->images[left].fileName, dir->images[right].fileName) <= 0) {
                    temporary[output++] = dir->images[left++];
                }
                else {
                    temporary[output++] = dir->images[right++];
                }
            }
            while (left < middle) temporary[output++] = dir->images[left++];
            while (right < end) temporary[output++] = dir->images[right++];
            memcpy(&dir->images[start], &temporary[start], (size_t)(end - start) * sizeof(*temporary));
        }
    }
    free(temporary);

    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"目录排序完成: %s", dir->path);
}

// 为目录添加图片
static BOOL AddImageToDirectoryW(DirectoryInfo* dir, const WCHAR* filename) {
    if (!dir || !filename) return FALSE;

    if (dir->imageCount >= 10000) {
        LOG_WARN(MODULE_IMAGE_COLLECTOR, L"目录 %s 图片数量达到上限", dir->path);
        return FALSE;
    }

    if (wcslen(filename) >= IC_MAX_FILENAME) {
        LOG_WARN(MODULE_IMAGE_COLLECTOR, L"图片文件名超长，已跳过: %s", filename);
        return FALSE;
    }

    ImageArrayHeader* currentHeader = dir->images
        ? (ImageArrayHeader*)((unsigned char*)dir->images - sizeof(ImageArrayHeader))
        : NULL;
    size_t currentCapacity = currentHeader ? currentHeader->capacity : 0;
    if ((size_t)dir->imageCount == currentCapacity) {
        size_t newCapacity = currentCapacity ? currentCapacity * 2 : 16;
        if (newCapacity > 10000) newCapacity = 10000;
        ImageArrayHeader* allocation = (ImageArrayHeader*)realloc(
            dir->images ? (unsigned char*)dir->images - sizeof(ImageArrayHeader) : NULL,
            sizeof(*allocation) + newCapacity * sizeof(ImageInfo));
        if (!allocation) {
            LOG_ERROR(MODULE_IMAGE_COLLECTOR, L"?????????: %s", dir->path);
            return FALSE;
        }
        allocation->capacity = newCapacity;
        dir->images = (ImageInfo*)((unsigned char*)allocation + sizeof(*allocation));
    }

    wcscpy_s(dir->images[dir->imageCount].fileName, IC_MAX_FILENAME, filename);
    dir->images[dir->imageCount].fileName[IC_MAX_FILENAME - 1] = L'\0';

    dir->imageCount++;
    return TRUE;
}

// 查找或创建目录条目
static DirectoryInfo* FindOrCreateDirectoryW(ImageCollector* collector, const WCHAR* path) {
    if (!collector || !path) return NULL;

    for (int i = 0; i < collector->dirCount; i++) {
        if (wcscmp(collector->directories[i].path, path) == 0) {
            return &collector->directories[i];
        }
    }

    if (collector->dirCount >= 1000) {
        LOG_ERROR(MODULE_IMAGE_COLLECTOR, L"目录数量达到上限");
        return NULL;
    }

    DirectoryInfo* dir = &collector->directories[collector->dirCount];

    wcsncpy(dir->path, path, IC_MAX_PATH - 1);
    dir->path[IC_MAX_PATH - 1] = L'\0';

    dir->images = NULL;
    dir->imageCount = 0;
    collector->dirCount++;

    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"创建新目录条目: %s", path);
    return dir;
}

// 递归扫描目录的核心函数
static BOOL RecursiveScanDirectoryW(ImageCollector* collector, const WCHAR* path, unsigned int depth) {
    WIN32_FIND_DATAW findData;
    WCHAR searchPattern[IC_MAX_PATH];
    size_t pathLength = wcslen(path);
    BOOL success = TRUE;

    if (depth >= 128 || pathLength + 3 > IC_MAX_PATH) {
        LOG_WARN(MODULE_IMAGE_COLLECTOR, L"目录层级或路径超出支持范围: %s", path);
        return FALSE;
    }
    if (swprintf_s(searchPattern, _countof(searchPattern), L"%s\\*", path) < 0) {
        LOG_WARN(MODULE_IMAGE_COLLECTOR, L"无法构造目录搜索路径: %s", path);
        return FALSE;
    }

    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"开始扫描目录: %s", path);

    HANDLE hFind = FindFirstFileW(searchPattern, &findData);
    if (hFind == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        LOG_WARN(MODULE_IMAGE_COLLECTOR, L"无法访问目录: %s (错误码: %lu)", path, err);
        return FALSE;
    }

    DirectoryInfo* currentDir = FindOrCreateDirectoryW(collector, path);
    if (!currentDir) {
        FindClose(hFind);
        return FALSE;
    }

    int filesInDir = 0;
    do {
        if (wcscmp(findData.cFileName, L".") == 0 ||
            wcscmp(findData.cFileName, L"..") == 0) {
            continue;
        }

        size_t nameLength = wcslen(findData.cFileName);
        size_t separatorLength = pathLength && path[pathLength - 1] != L'\\' &&
            path[pathLength - 1] != L'/' ? 1 : 0;
        if (pathLength + separatorLength + nameLength >= IC_MAX_PATH) {
            LOG_WARN(MODULE_IMAGE_COLLECTOR, L"子路径超出支持范围: %s\\%s", path, findData.cFileName);
            success = FALSE;
            continue;
        }

        WCHAR fullPath[IC_MAX_PATH];
        if (swprintf_s(fullPath, _countof(fullPath), L"%s%s%s", path,
            separatorLength ? L"\\" : L"", findData.cFileName) < 0) {
            success = FALSE;
            continue;
        }

        if (findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (findData.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                LOG_WARN(MODULE_IMAGE_COLLECTOR, L"跳过重解析点目录以避免循环扫描: %s", fullPath);
            }
            else if (!RecursiveScanDirectoryW(collector, fullPath, depth + 1)) {
                success = FALSE;
            }
        }
        else if (IsImageFileW(findData.cFileName)) {
            if (AddImageToDirectoryW(currentDir, findData.cFileName)) {
                collector->totalImages++;
                filesInDir++;
            }
            else {
                success = FALSE;
            }
        }
    } while (FindNextFileW(hFind, &findData));

    DWORD enumerationError = GetLastError();
    FindClose(hFind);
    if (enumerationError != ERROR_NO_MORE_FILES) {
        LOG_WARN(MODULE_IMAGE_COLLECTOR, L"目录扫描未完成: %s (错误码: %lu)", path, enumerationError);
        success = FALSE;
    }

    if (filesInDir > 0) {
        LOG_INFO(MODULE_IMAGE_COLLECTOR,
            L"目录扫描完成: %s, 找到 %d 张图片文件",
            path, filesInDir);
    }
    return success;
}
// ==================== API 函数实现 ====================

// Release prior scan data before collecting another root.
static void ResetCollectedImages(ImageCollector* collector) {
    for (int i = 0; i < collector->dirCount; i++) {
        if (collector->directories[i].images) {
            FreeImageArray(collector->directories[i].images);
        }
        collector->directories[i].path[0] = L'\0';
        collector->directories[i].images = NULL;
        collector->directories[i].imageCount = 0;
    }
    collector->dirCount = 0;
    collector->totalImages = 0;
}

static void SortCollectedImages(ImageCollector* collector) {
    for (int i = 0; i < collector->dirCount; i++) {
        if (collector->directories[i].imageCount > 0) {
            SortImagesNaturalW(&collector->directories[i]);
        }
    }
}

// Allocate the collector and its fixed-capacity directory table.
ImageCollector* IC_Create(void) {
    ImageCollector* collector = (ImageCollector*)calloc(1, sizeof(ImageCollector));
    if (!collector) {
        LOG_ERROR(L"SYSTEM", L"无法分配ImageCollector内存");
        return NULL;
    }

    collector->directories = (DirectoryInfo*)calloc(1000, sizeof(DirectoryInfo));
    if (!collector->directories) {
        free(collector);
        LOG_ERROR(L"SYSTEM", L"无法分配DirectoryInfo数组内存");
        return NULL;
    }

    collector->dirCount = 0;
    collector->totalImages = 0;
    collector->rootPath[0] = L'\0';

    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"ImageCollector创建成功");
    return collector;
}

// 销毁图片收集器
void IC_Destroy(ImageCollector* collector) {
    if (!collector) return;

    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"开始销毁ImageCollector");

    for (int i = 0; i < collector->dirCount; i++) {
        if (collector->directories[i].images) {
            FreeImageArray(collector->directories[i].images);
            collector->directories[i].images = NULL;
        }
    }

    if (collector->directories) {
        free(collector->directories);
    }

    free(collector);
    LOG_DEBUG(MODULE_IMAGE_COLLECTOR, L"ImageCollector销毁完成");
}

// 收集图片（主函数）
int IC_CollectImages(ImageCollector* collector, const WCHAR* rootPath) {
    if (!collector || !rootPath || rootPath[0] == L'\0' || wcslen(rootPath) >= IC_MAX_PATH) {
        LOG_ERROR(MODULE_IMAGE_COLLECTOR, L"无效参数");
        return -1;
    }

    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"开始收集图片，根目录: %s", rootPath);
    Logger_Separator();

    ResetCollectedImages(collector);

    if (wcscpy_s(collector->rootPath, _countof(collector->rootPath), rootPath) != 0) {
        LOG_ERROR(MODULE_IMAGE_COLLECTOR, L"根目录路径超出支持范围");
        return -1;
    }

    if (!RecursiveScanDirectoryW(collector, rootPath, 0)) {
        LOG_ERROR(MODULE_IMAGE_COLLECTOR, L"目录扫描未完成，已取消 PDF 生成");
        return -1;
    }

    SortCollectedImages(collector);

    LOG_INFO(MODULE_IMAGE_COLLECTOR,
        L"图片收集完成，共 %d 个目录，%d 张图片",
        collector->dirCount, collector->totalImages);
    Logger_Separator();

    return collector->totalImages;
}

// 打印所有图片
void IC_PrintAllImages(const ImageCollector* collector) {
    if (!collector || collector->totalImages == 0) {
        LOG_INFO(MODULE_IMAGE_COLLECTOR, L"没有找到图片文件");
        return;
    }

    Logger_Section(L"图片收集结果");

    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"根目录: %s", collector->rootPath);
    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"发现 %d 个目录，共 %d 张图片",
        collector->dirCount, collector->totalImages);

    for (int d = 0; d < collector->dirCount; d++) {
        const DirectoryInfo* dir = &collector->directories[d];

        if (dir->imageCount > 0) {
            LOG_INFO(MODULE_IMAGE_COLLECTOR,
                L"目录 [%d]: %s (%d 张图片)",
                d + 1, dir->path, dir->imageCount);

            Logger_Separator();

            for (int i = 0; i < dir->imageCount; i++) {
                LOG_INFO(MODULE_IMAGE_COLLECTOR,
                    L"  %3d. %s",
                    i + 1, dir->images[i].fileName);
            }

            Logger_Separator();
        }
    }
}

// 打印摘要
void IC_PrintSummary(const ImageCollector* collector) {
    if (!collector) return;

    Logger_Section(L"图片收集摘要");

    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"根目录: %s", collector->rootPath);
    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"目录总数: %d", collector->dirCount);
    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"图片总数: %d", collector->totalImages);

    if (collector->dirCount > 0) {
        LOG_INFO(MODULE_IMAGE_COLLECTOR, L"各目录图片分布:");

        for (int i = 0; i < collector->dirCount; i++) {
            if (collector->directories[i].imageCount > 0) {
                LOG_INFO(MODULE_IMAGE_COLLECTOR,
                    L"  %-60s : %4d 张",
                    collector->directories[i].path,
                    collector->directories[i].imageCount);
            }
        }
    }
}

// 导出到文本文件
void IC_ExportToFile(const ImageCollector* collector, const WCHAR* filename) {
    if (!collector || !filename) return;

    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"开始导出到文件: %s", filename);

    FILE* fp = _wfopen(filename, L"w, ccs=UTF-8");
    if (!fp) {
        LOG_ERROR(MODULE_IMAGE_COLLECTOR, L"无法创建文件: %s", filename);
        return;
    }

    fwprintf(fp, L"图片收集结果 - 根目录: %s\n\n", collector->rootPath);
    fwprintf(fp, L"目录总数: %d, 图片总数: %d\n\n",
        collector->dirCount, collector->totalImages);

    for (int d = 0; d < collector->dirCount; d++) {
        const DirectoryInfo* dir = &collector->directories[d];

        if (dir->imageCount > 0) {
            fwprintf(fp, L"目录: %s (%d 张图片)\n", dir->path, dir->imageCount);
            fwprintf(fp, L"%s\n", L"----------------------------------------");

            for (int i = 0; i < dir->imageCount; i++) {
                fwprintf(fp, L"%s\n", dir->images[i].fileName);
            }
            fwprintf(fp, L"\n");
        }
    }

    fclose(fp);
    LOG_INFO(MODULE_IMAGE_COLLECTOR, L"结果已导出到文件: %s", filename);
}

// 初始化日志系统
static BOOL InitLogger(void) {
    LoggerConfig config = { 0 };

    config.level = LOG_LEVEL_WARN;
    config.target = LOG_TARGET_CONSOLE;
    // wcscpy(config.logFile, L"app.log");

    config.useColor = TRUE;
    config.showTimestamp = TRUE;
    config.showLevel = TRUE;
    config.showModule = TRUE;

    return Logger_Init(&config);
}


static BOOL GetCurrentDirectoryPath(WCHAR* path, size_t pathCount) {
    DWORD length = GetCurrentDirectoryW((DWORD)pathCount, path);
    return length > 0 && length < pathCount;
}

static BOOL ResolveScanPath(const WCHAR* rootPath, BOOL interactive, WCHAR* path, size_t pathCount) {
    path[0] = L'\0';
    if (rootPath && rootPath[0]) {
        if (wcscpy_s(path, pathCount, rootPath) != 0) {
            LOG_ERROR(MODULE_IC, L"文件夹路径无效");
            return FALSE;
        }
    }
    else if (!interactive && !GetCurrentDirectoryPath(path, pathCount)) {
        LOG_ERROR(MODULE_IC, L"无法获取当前文件夹路径");
        return FALSE;
    }

    return TRUE;
}

static void PrintScanSummary(const ImageCollector* collector) {
    wprintf(L"\n========== \x56FE\x7247\x626B\x63CF\x6458\x8981 ==========\n");
    wprintf(L"\x6839\x76EE\x5F55\xFF1A%ls\n", collector->rootPath);
    wprintf(L"\x76EE\x5F55\xFF1A%d \x4E2A\xFF0C\x56FE\x7247\xFF1A%d \x5F20\n",
        collector->dirCount, collector->totalImages);
}

int IC_Test(const WCHAR* rootPath, BOOL interactive, const IC_SettingsOverrides* settingsOverrides) {
    int exitCode = 0;
    // 初始化日志系统
    if (!InitLogger()) {
        wprintf(L"无法初始化日志系统！\n");
        return 1;
    }

    Logger_Banner(L"MiniFoldPDF | 图片转 PDF");
    IC_ImageSettings settings = IC_LoadImageSettings(settingsOverrides);
    IC_PrintResolvedImageSettings(&settings);
    Logger_Section(L"图片收集器启动");
    LOG_INFO(MODULE_IC, L"程序开始运行");

    // 创建收集器
    ImageCollector* collector = IC_Create();
    if (!collector) {
        LOG_ERROR(MODULE_IC, L"创建图片收集器失败");
        Logger_Shutdown();
        return 1;
    }

    LOG_INFO(MODULE_IC, L"图片收集器创建成功");

    // 输入目录路径
    WCHAR path[MAX_PATH];
    if (!ResolveScanPath(rootPath, interactive, path, _countof(path))) {
        IC_Destroy(collector);
        Logger_Shutdown();
        return 1;
    }

        
    if (!GetPathInput(path, MAX_PATH, L"请输入要扫描的目录路径: ")) {
        LOG_ERROR(MODULE_IC, L"输入错误");
        IC_Destroy(collector);
        Logger_Shutdown();
        return 1;
    }

    // 移除换行符
    size_t len = wcslen(path);
    if (len > 0 && path[len - 1] == L'\n') {
        path[len - 1] = L'\0';
    }

    // 如果用户直接按回车，使用当前目录
    if (path[0] == L'\0') {
        GetCurrentDirectoryW(MAX_PATH, path);
    }


    LOG_INFO(MODULE_IC, L"开始扫描目录: %s", path);
    Logger_Separator();

    // 收集图片
    wprintf(L"\n\x6B63\x5728\x626B\x63CF\x76EE\x5F55\xFF0C\x8BF7\x7A0D\x5019...\n");
    ULONGLONG runStartTime = GetTickCount64();
    int result = IC_CollectImages(collector, path);

    if (result < 0) {
        exitCode = 1;
        LOG_ERROR(MODULE_IC, L"扫描失败！");
    }
    else if (result == 0) {
        LOG_WARN(MODULE_IC, L"没有找到图片文件");
    }
    else {
        LOG_INFO(MODULE_IC, L"扫描完成！找到 %d 张图片", result);
        Logger_Separator();

        // 打印摘要
        PrintScanSummary(collector);

    }


    if (result >= 0) {
        IC_GeneratePDFsWithSettings(collector, &settings);
    }
    wprintf(L"\x672C\x6B21\x603B\x8017\x65F6\xFF1A%.2f \x79D2\n",
        (double)(GetTickCount64() - runStartTime) / 1000.0);
    // 开始生成 PDF
    // 清理
    IC_Destroy(collector);
    LOG_INFO(MODULE_IC, L"图片收集器已释放");

    Logger_Separator();
    LOG_INFO(MODULE_IC, L"程序结束");

    // 关闭日志系统
    Logger_Shutdown();

    // 等待用户按键
    wprintf(L"按任意键退出...");
    if (interactive) _getwch();
    return exitCode;
}
