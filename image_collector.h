// image_collector.h
#ifndef IMAGE_COLLECTOR_H
#define IMAGE_COLLECTOR_H

#include <windows.h>
#include "logger.h"  // 包含Logger模块

#ifdef __cplusplus
extern "C" {
#endif

    // 定义模块名（用于Logger）
#define MODULE_IMAGE_COLLECTOR L"IMG_COLLECTOR"

// ============ 配置常量 ============
#define IC_MAX_PATH        MAX_PATH
#define IC_MAX_FILENAME    256

// ============ 核心数据结构 ============
typedef struct {
    WCHAR fileName[IC_MAX_FILENAME];
} ImageInfo;

typedef struct {
    WCHAR path[IC_MAX_PATH];
    ImageInfo* images;
    int imageCount;
} DirectoryInfo;

typedef struct {
    WCHAR rootPath[IC_MAX_PATH];
    DirectoryInfo* directories;
    int dirCount;
    int totalImages;
} ImageCollector;

// ============ API 函数声明 ============
typedef struct {
    BOOL hasJpegQuality;
    int jpegQuality;
    BOOL hasResizeToA4;
    BOOL resizeToA4;
    BOOL hasShowImageNames;
    BOOL showImageNames;
} IC_SettingsOverrides;

ImageCollector* IC_Create(void);
void IC_Destroy(ImageCollector* collector);
int IC_CollectImages(ImageCollector* collector, const WCHAR* rootPath);
void IC_PrintAllImages(const ImageCollector* collector);
void IC_PrintSummary(const ImageCollector* collector);
void IC_ExportToFile(const ImageCollector* collector, const WCHAR* filename);
int IC_Test(const WCHAR* rootPath, BOOL interactive, const IC_SettingsOverrides* settingsOverrides);

#ifdef __cplusplus
}
#endif

#endif // IMAGE_COLLECTOR_H