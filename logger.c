// logger.c
#include "logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <io.h>
#include <fcntl.h>

// 模块内部状态
static LoggerConfig g_config;
static FILE* g_logFile = NULL;
static CRITICAL_SECTION g_cs;

// 内部辅助函数
static void GetCurrentTimeString(WCHAR* buffer, int bufferSize) {
    if (!buffer || bufferSize <= 0) return;

    time_t now;
    time(&now);
    struct tm* tm_info = localtime(&now);

    if (tm_info) {
        swprintf_s(buffer, bufferSize,
            L"%04d-%02d-%02d %02d:%02d:%02d",
            tm_info->tm_year + 1900,
            tm_info->tm_mon + 1,
            tm_info->tm_mday,
            tm_info->tm_hour,
            tm_info->tm_min,
            tm_info->tm_sec);
    }
    else {
        wcscpy_s(buffer, bufferSize, L"0000-00-00 00:00:00");
    }
}

static const WCHAR* GetLevelString(LogLevel level) {
    switch (level) {
    case LOG_LEVEL_DEBUG: return L"调试";
    case LOG_LEVEL_INFO:  return L"信息";
    case LOG_LEVEL_WARN:  return L"警告";
    case LOG_LEVEL_ERROR: return L"错误";
    case LOG_LEVEL_FATAL: return L"严重";
    default: return L"未知";
    }
}

static WORD GetConsoleColor(LogLevel level) {
    switch (level) {
    case LOG_LEVEL_DEBUG: return FOREGROUND_BLUE | FOREGROUND_GREEN;
    case LOG_LEVEL_INFO:  return FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_RED;
    case LOG_LEVEL_WARN:  return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
    case LOG_LEVEL_ERROR: return FOREGROUND_RED | FOREGROUND_INTENSITY;
    case LOG_LEVEL_FATAL: return BACKGROUND_RED | FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    default: return FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE;
    }
}

static void SetConsoleColor(WORD color) {
    if (g_config.useColor) {
        HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
        SetConsoleTextAttribute(hConsole, color);
    }
}

static void ResetConsoleColor(void) {
    if (g_config.useColor) {
        SetConsoleColor(FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE);
    }
}

static BOOL FormatLogMessage(WCHAR* buffer, int bufferSize,
    LogLevel level, const WCHAR* module,
    const WCHAR* message) {
    int pos = 0;
    int written;

    if (!buffer || bufferSize <= 0 || !message) return FALSE;
    buffer[0] = L'\0';

    if (g_config.showTimestamp) {
        WCHAR timeStr[32];
        GetCurrentTimeString(timeStr, _countof(timeStr));
        if (pos >= bufferSize) goto truncated;
        written = _snwprintf_s(buffer + pos, bufferSize - pos, _TRUNCATE, L"[%s] ", timeStr);
        if (written < 0) goto truncated;
        pos += written;
    }

    if (g_config.showLevel) {
        const WCHAR* levelStr = GetLevelString(level);
        if (pos >= bufferSize) goto truncated;
        written = _snwprintf_s(buffer + pos, bufferSize - pos, _TRUNCATE, L"%-6s ", levelStr);
        if (written < 0) goto truncated;
        pos += written;
    }

    if (g_config.showModule && module) {
        if (pos >= bufferSize) goto truncated;
        written = _snwprintf_s(buffer + pos, bufferSize - pos, _TRUNCATE, L"[%s] ", module);
        if (written < 0) goto truncated;
        pos += written;
    }

    if (pos >= bufferSize) goto truncated;
    written = _snwprintf_s(buffer + pos, bufferSize - pos, _TRUNCATE, L"%s", message);
    if (written >= 0) return TRUE;

truncated:
    buffer[bufferSize - 1] = L'\0';
    if (bufferSize >= 4) {
        buffer[bufferSize - 4] = L'.';
        buffer[bufferSize - 3] = L'.';
        buffer[bufferSize - 2] = L'.';
    }
    return FALSE;
}

// API实现
BOOL Logger_Init(const LoggerConfig* config) {
    if (!config) return FALSE;

    memcpy(&g_config, config, sizeof(LoggerConfig));
    InitializeCriticalSection(&g_cs);

    _setmode(_fileno(stdout), _O_U16TEXT);
    _setmode(_fileno(stderr), _O_U16TEXT);
    _setmode(_fileno(stdin), _O_U16TEXT);  // 宽字符模式
    //SetConsoleCP(CP_UTF8);                 // 设置控制台输入代码页为UTF-8
    //SetConsoleOutputCP(CP_UTF8);           // 设置控制台输出代码页为UTF-8

    if ((g_config.target & LOG_TARGET_FILE) && g_config.logFile[0]) {
        g_logFile = _wfopen(g_config.logFile, L"a, ccs=UTF-8");
        if (!g_logFile) {
            g_config.target = LOG_TARGET_CONSOLE;
            DeleteCriticalSection(&g_cs);
            return FALSE;
        }

        fwprintf(g_logFile, L"\n\n========== 新会话开始 ==========\n");

        WCHAR timeStr[32];
        GetCurrentTimeString(timeStr, 32);
        fwprintf(g_logFile, L"时间: %s\n", timeStr);
        fwprintf(g_logFile, L"===============================\n\n");
    }

    LOG_INFO(L"LOGGER", L"日志模块初始化完成");
    return TRUE;
}

void Logger_Shutdown(void) {
    LOG_INFO(L"LOGGER", L"日志模块关闭");

    if (g_logFile) {
        fclose(g_logFile);
        g_logFile = NULL;
    }

    DeleteCriticalSection(&g_cs);
    ResetConsoleColor();
}

void Logger_SetLevel(LogLevel level) {
    EnterCriticalSection(&g_cs);
    g_config.level = level;
    LeaveCriticalSection(&g_cs);

    LOG_INFO(L"LOGGER", L"日志级别设置为: %d", level);
}

void Logger_SetTarget(LogTarget target) {
    EnterCriticalSection(&g_cs);
    g_config.target = target;
    LeaveCriticalSection(&g_cs);

    LOG_INFO(L"LOGGER", L"日志输出目标设置为: %d", target);
}

BOOL Logger_SetLogFile(const WCHAR* filename) {
    if (!filename || wcslen(filename) >= _countof(g_config.logFile)) return FALSE;

    EnterCriticalSection(&g_cs);

    if (g_logFile) {
        fclose(g_logFile);
        g_logFile = NULL;
    }

    if (wcscpy_s(g_config.logFile, _countof(g_config.logFile), filename) != 0) {
        LeaveCriticalSection(&g_cs);
        return FALSE;
    }

    if (g_config.target & LOG_TARGET_FILE) {
        g_logFile = _wfopen(filename, L"a, ccs=UTF-8");
        if (!g_logFile) {
            g_config.target &= ~LOG_TARGET_FILE;
            LeaveCriticalSection(&g_cs);
            return FALSE;
        }
    }

    LeaveCriticalSection(&g_cs);
    LOG_INFO(L"LOGGER", L"日志文件设置为: %s", filename);
    return TRUE;
}

void Logger_Log(LogLevel level, const WCHAR* module, const WCHAR* format, ...) {
    if (!format) return;

    EnterCriticalSection(&g_cs);
    if (level < g_config.level) {
        LeaveCriticalSection(&g_cs);
        return;
    }

    WCHAR message[1024];
    va_list args;
    va_start(args, format);
    int formatResult = _vsnwprintf_s(message, _countof(message), _TRUNCATE, format, args);
    va_end(args);
    if (formatResult < 0) {
        size_t length = wcslen(message);
        if (length >= 3) {
            message[length - 3] = L'.';
            message[length - 2] = L'.';
            message[length - 1] = L'.';
        }
    }

    WCHAR logLine[2048];
    FormatLogMessage(logLine, _countof(logLine), level, module, message);

    if (g_config.target & LOG_TARGET_CONSOLE) {
        SetConsoleColor(GetConsoleColor(level));
        wprintf(L"%s\n", logLine);
        ResetConsoleColor();
    }

    if ((g_config.target & LOG_TARGET_FILE) && g_logFile) {
        fwprintf(g_logFile, L"%s\n", logLine);
        fflush(g_logFile);
    }

    LeaveCriticalSection(&g_cs);
}

void Logger_Debug(const WCHAR* module, const WCHAR* message) {
    Logger_Log(LOG_LEVEL_DEBUG, module, L"%s", message);
}

void Logger_Info(const WCHAR* module, const WCHAR* message) {
    Logger_Log(LOG_LEVEL_INFO, module, L"%s", message);
}

void Logger_Warn(const WCHAR* module, const WCHAR* message) {
    Logger_Log(LOG_LEVEL_WARN, module, L"%s", message);
}

void Logger_Error(const WCHAR* module, const WCHAR* message) {
    Logger_Log(LOG_LEVEL_ERROR, module, L"%s", message);
}

void Logger_Separator(void) {
    if (g_config.level > LOG_LEVEL_INFO) return;

    EnterCriticalSection(&g_cs);

    const WCHAR* separator = L"------------------------------------------------";

    if (g_config.target & LOG_TARGET_CONSOLE) {
        wprintf(L"%s\n", separator);
    }

    if ((g_config.target & LOG_TARGET_FILE) && g_logFile) {
        fwprintf(g_logFile, L"%s\n", separator);
    }

    LeaveCriticalSection(&g_cs);
}

void Logger_Section(const WCHAR* title) {
    if (g_config.level > LOG_LEVEL_INFO) return;

    EnterCriticalSection(&g_cs);

    Logger_Separator();

    WCHAR formatted[256];
    _snwprintf_s(formatted, _countof(formatted), _TRUNCATE, L"  %s  ", title);

    if (g_config.target & LOG_TARGET_CONSOLE) {
        SetConsoleColor(FOREGROUND_BLUE | FOREGROUND_INTENSITY);
        wprintf(L"%s\n", formatted);
        ResetConsoleColor();
    }

    if ((g_config.target & LOG_TARGET_FILE) && g_logFile) {
        fwprintf(g_logFile, L"%s\n", formatted);
    }

    Logger_Separator();

    LeaveCriticalSection(&g_cs);
}

void Logger_Banner(const WCHAR* title) {
    if (!title || !(g_config.target & LOG_TARGET_CONSOLE)) return;

    EnterCriticalSection(&g_cs);
    HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    BOOL canColor = g_config.useColor && GetConsoleScreenBufferInfo(console, &info);
    if (canColor) {
        SetConsoleTextAttribute(console, FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    }
    wprintf(L"\n  ============================================================\n");
    wprintf(L"  %s\n", title);
    wprintf(L"  ============================================================\n\n");
    if (canColor) SetConsoleTextAttribute(console, info.wAttributes);
    fflush(stdout);
    LeaveCriticalSection(&g_cs);
}

void Logger_CurrentItem(const WCHAR* itemName) {
    if (!itemName || !(g_config.target & LOG_TARGET_CONSOLE)) return;

    EnterCriticalSection(&g_cs);
    HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    BOOL canColor = g_config.useColor && GetConsoleScreenBufferInfo(console, &info);
    wprintf(L"\n  > 正在处理：");
    if (canColor) SetConsoleTextAttribute(console, FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY);
    wprintf(L"%s", itemName);
    if (canColor) SetConsoleTextAttribute(console, info.wAttributes);
    wprintf(L"\n");
    fflush(stdout);
    LeaveCriticalSection(&g_cs);
}

void Logger_Progress(const WCHAR* operation, int current, int total) {
    if (!operation || total <= 0) return;
    if (current < 0) current = 0;
    if (current > total) current = total;

    int percent = (int)(((long long)current * 100) / total);
    EnterCriticalSection(&g_cs);

    if (g_config.target & LOG_TARGET_CONSOLE) {
        HANDLE console = GetStdHandle(STD_OUTPUT_HANDLE);
        CONSOLE_SCREEN_BUFFER_INFO info;
        BOOL canColor = g_config.useColor && GetConsoleScreenBufferInfo(console, &info);
        const int barWidth = 28;
        int filled = (percent * barWidth) / 100;

        wprintf(L"\r  %s [", operation);
        if (canColor) SetConsoleTextAttribute(console, FOREGROUND_GREEN | FOREGROUND_INTENSITY);
        for (int i = 0; i < filled; ++i) wprintf(L"=");
        if (filled < barWidth) {
            if (canColor) SetConsoleTextAttribute(console, FOREGROUND_INTENSITY);
            wprintf(L">");
        }
        if (canColor) SetConsoleTextAttribute(console, info.wAttributes);
        for (int i = filled + (filled < barWidth); i < barWidth; ++i) wprintf(L".");
        wprintf(L"] %3d%%  (%d/%d)", percent, current, total);
        if (current == total) wprintf(L"\n");
        fflush(stdout);
    }

    LeaveCriticalSection(&g_cs);

    if (percent % 10 == 0 || current == total) {
        WCHAR message[256];
        _snwprintf_s(message, _countof(message), _TRUNCATE, L"%s：%d/%d（%d%%）", operation, current, total, percent);
        Logger_Log(LOG_LEVEL_INFO, L"PROGRESS", L"%s", message);
    }
}

