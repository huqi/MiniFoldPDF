#pragma once
#ifndef PDF_GENERATOR_H
#define PDF_GENERATOR_H

#include "image_collector.h"

// 为收集到的所有目录生成对应的 PDF
void IC_GeneratePDFs(const ImageCollector* collector);

#endif