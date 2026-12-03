#pragma once
#ifndef PDF_GENERATOR_H
#define PDF_GENERATOR_H

#include "image_collector.h"

// 为收集到的所有目录生成对应的 PDF
typedef struct {
    float jpegQuality;
    BOOL resizeToA4;
    BOOL showImageNames;
} IC_ImageSettings;

IC_ImageSettings IC_LoadImageSettings(const IC_SettingsOverrides* settingsOverrides);
void IC_PrintResolvedImageSettings(const IC_ImageSettings* settings);
void IC_GeneratePDFsWithSettings(
    const ImageCollector* collector,
    const IC_ImageSettings* settings);
void IC_PrintImageSettings(const IC_SettingsOverrides* settingsOverrides);
void IC_GeneratePDFs(const ImageCollector* collector, const IC_SettingsOverrides* settingsOverrides);

#endif