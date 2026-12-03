#pragma once
#ifndef PDF_GENERATOR_H
#define PDF_GENERATOR_H

#include "image_collector.h"

// 为收集到的所有目录生成对应的 PDF
void IC_PrintImageSettings(const IC_SettingsOverrides* settingsOverrides);
void IC_GeneratePDFs(const ImageCollector* collector, const IC_SettingsOverrides* settingsOverrides);

#endif