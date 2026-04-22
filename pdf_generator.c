#include "pdf_generator.h"
#include "hpdf.h"
#include <stdio.h>

// 在包含 stb_image 之前定义这个宏，将实现代码编译进此文件
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define MODULE_PDF L"PDF_GEN"

// 错误处理回调
void __stdcall pdf_error_handler(HPDF_STATUS error_no, HPDF_STATUS detail_no, void* user_data) {
    LOG_ERROR(MODULE_PDF, L"libharu 错误: 0x%04X, 详情: 0x%04X", (unsigned int)error_no, (unsigned int)detail_no);
}

// 辅助：WCHAR 路径转本地代码页 (ANSI - GBK/GB2312 on Chinese Windows)
static char* WCharToLocalCodePage(const WCHAR* wstr) {
    if (!wstr) return NULL;
    
    // 使用 CP_ACP 而不是 CP_UTF8 - 这是 libharu 和 stb_image 期望的格式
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

// 获取文件后缀
static const WCHAR* GetExtensionW(const WCHAR* filename) {
    const WCHAR* dot = wcsrchr(filename, L'.');
    return (dot && dot != filename) ? dot + 1 : L"";
}

// 使用 stb_image 加载非原生格式并转为 PDF 图像
static HPDF_Image LoadImageViaStb(HPDF_Doc pdf, const char* u8Path) {
    int width, height, channels;
    // 强制转换为 3 通道 (RGB)
    unsigned char* data = stbi_load(u8Path, &width, &height, &channels, 3);
    if (!data) return NULL;

    HPDF_Image img = HPDF_LoadRawImageFromMem(pdf, data, width, height, HPDF_CS_DEVICE_RGB, 8);
    stbi_image_free(data);
    return img;
}

void IC_GeneratePDFs(const ImageCollector* collector) {
    if (!collector) return;

    for (int d = 0; d < collector->dirCount; d++) {
        DirectoryInfo* dir = &collector->directories[d];
        if (dir->imageCount == 0) continue;

        // 1. 确定输出路径 (当前目录名.pdf)
        const WCHAR* lastSlash = wcsrchr(dir->path, L'\\');
        const WCHAR* dirName = lastSlash ? lastSlash + 1 : dir->path;
        WCHAR pdfPath[IC_MAX_PATH];
        swprintf(pdfPath, IC_MAX_PATH, L"%s\\%s.pdf", dir->path, dirName);

        HPDF_Doc pdf = HPDF_New(pdf_error_handler, NULL);
        if (!pdf) continue;

        HPDF_SetCompressionMode(pdf, HPDF_COMP_ALL); // 启用压缩

        LOG_INFO(MODULE_PDF, L"正在为目录 [%s] 生成 PDF...", dirName);

        // 2. 遍历已排好序的图片
        for (int i = 0; i < dir->imageCount; i++) {
            WCHAR fullPath[IC_MAX_PATH];
            swprintf(fullPath, IC_MAX_PATH, L"%s\\%s", dir->path, dir->images[i].fileName);

            char* u8Path = WCharToLocalCodePage(fullPath);
            
            if (!u8Path) {
                LOG_WARN(MODULE_PDF, L"路径转换失败: %s", fullPath);
                continue;
            }

            LOG_INFO(MODULE_PDF, L"处理文件: %s", fullPath);

            const WCHAR* ext = GetExtensionW(dir->images[i].fileName);
            HPDF_Image image = NULL;

            // 混合模式逻辑
            if (_wcsicmp(ext, L"jpg") == 0 || _wcsicmp(ext, L"jpeg") == 0) {
                image = HPDF_LoadJpegImageFromFile(pdf, u8Path);
            }
            else if (_wcsicmp(ext, L"png") == 0) {
                image = HPDF_LoadPngImageFromFile(pdf, u8Path);
            }
            else {
                // 兜底：使用 stb_image 处理 BMP, WebP, GIF 等
                image = LoadImageViaStb(pdf, u8Path);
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
                LOG_WARN(MODULE_PDF, L"无法加载图片: %s", dir->images[i].fileName);
            }
            free(u8Path);
        }

        // 3. 保存
        char* u8SavePath = WCharToLocalCodePage(pdfPath);
        if (u8SavePath) {
            if (HPDF_SaveToFile(pdf, u8SavePath) == HPDF_OK) {
                LOG_INFO(MODULE_PDF, L"PDF 已生成: %s", pdfPath);
            }
            free(u8SavePath);
        }
        HPDF_Free(pdf);
    }
}