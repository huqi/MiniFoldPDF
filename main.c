// main.c
#include "image_collector.h"


#define MAGICKCORE_QUANTUM_DEPTH 16
#define MAGICKCORE_HDRI_ENABLE 0  // 如果你下载的是非HDRI版本


int main() {
    // 初始化ImageMagick
    IC_Test();
    return 0;
}