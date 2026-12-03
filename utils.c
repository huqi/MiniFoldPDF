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
    if (path[0] != L'\0') return TRUE;

    // 显示提示
    if (prompt) {
        wprintf(L"\x8BF7\x5C06\x5305\x542B\x56FE\x7247\x7684\x76EE\x5F55\x62D6\x62FD\x5230\x8FD9\x91CC\xFF0C\x7136\x540E\x6309\x56DE\x8F66\xFF08\x4E5F\x53EF\x7C98\x8D34\x76EE\x5F55\x8DEF\x5F84\xFF09: ");
        fflush(stdout);
    }

    // 清空缓冲区
    path[0] = L'\0';

    // 使用 _getws（比 fgetws 更可靠）
    if (!fgetws(path, maxSize, stdin)) {
        return FALSE;
    }
    if (!wcschr(path, L'\n') && !feof(stdin)) {
        return FALSE;
    }

    // 移除前后空白和引号
    TrimString(path);

    // 如果是空输入，使用当前目录
    if (path[0] == L'\0') {
        DWORD pathLength = GetCurrentDirectoryW((DWORD)maxSize, path);
        if (pathLength == 0 || pathLength >= (DWORD)maxSize) {
            return FALSE;
        }
    }

    // 验证路径（简单检查）
    if (wcslen(path) == 0) {
        return FALSE;
    }

    return TRUE;
}
