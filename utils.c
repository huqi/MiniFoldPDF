#include "utils.h"
#include "logger.h"
#include <wchar.h>



#define MODULE_UTILS L"UTILS"


// 移除字符串前后的空白字符和引号
static void TrimString(WCHAR* str) {
    if (!str || str[0] == L'\0') return;

    size_t len = wcslen(str);
    size_t start = 0;
    size_t end = len - 1;

    // 移除前面的空白字符和引号
    while (start <= end &&
        (iswspace(str[start]) || str[start] == L'\"' || str[start] == L'\'')) {
        start++;
    }

    // 移除后面的空白字符和引号
    while (end >= start &&
        (iswspace(str[end]) || str[end] == L'\"' || str[end] == L'\'')) {
        str[end] = L'\0';
        end--;
    }

    // 如果有需要，移动字符串
    if (start > 0) {
        size_t newLen = end - start + 1;
        if (newLen > 0) {
            wmemmove(str, str + start, newLen);
        }
        str[newLen] = L'\0';
    }
}


// 专门的路径输入函数
BOOL GetPathInput(WCHAR* path, int maxSize, const WCHAR* prompt) {
    if (!path || maxSize <= 0) return FALSE;

    // 显示提示
    if (prompt) {
        LOG_DEBUG(MODULE_UTILS, L"prompt:%s", prompt);
        fflush(stdout);
    }

    // 清空缓冲区
    path[0] = L'\0';

    // 使用 _getws（比 fgetws 更可靠）
    if (!_getws(path, maxSize, stdin)) {
        return FALSE;
    }

    // 移除前后空白和引号
    TrimString(path);

    // 如果是空输入，使用当前目录
    if (path[0] == L'\0') {
        if (!GetCurrentDirectoryW(maxSize, path)) {
            return FALSE;
        }
    }

    // 验证路径（简单检查）
    if (wcslen(path) == 0) {
        return FALSE;
    }

    return TRUE;
}
