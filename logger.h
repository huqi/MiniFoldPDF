// logger.h
#ifndef LOGGER_H
#define LOGGER_H

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

// ============ 日志级别 ============
typedef enum {
    LOG_LEVEL_DEBUG = 0,   // 调试信息
    LOG_LEVEL_INFO,        // 一般信息
    LOG_LEVEL_WARN,        // 警告
    LOG_LEVEL_ERROR,       // 错误
    LOG_LEVEL_FATAL        // 致命错误
} LogLevel;

// ============ 日志输出目标 ============
typedef enum {
    LOG_TARGET_CONSOLE = 0x01,   // 输出到控制台
    LOG_TARGET_FILE = 0x02,   // 输出到文件
    LOG_TARGET_BOTH = 0x03    // 两者都输出
} LogTarget;

// ============ 日志配置 ============
typedef struct {
    LogLevel level;              // 最小日志级别
    LogTarget target;            // 输出目标
    WCHAR logFile[MAX_PATH];     // 日志文件路径
    BOOL useColor;               // 控制台是否使用颜色
    BOOL showTimestamp;          // 是否显示时间戳
    BOOL showLevel;              // 是否显示日志级别
    BOOL showModule;             // 是否显示模块名
} LoggerConfig;

// ============ 日志模块 API ============
BOOL Logger_Init(const LoggerConfig* config);
void Logger_Shutdown(void);
void Logger_SetLevel(LogLevel level);
void Logger_SetTarget(LogTarget target);
BOOL Logger_SetLogFile(const WCHAR* filename);
void Logger_Log(LogLevel level, const WCHAR* module, const WCHAR* format, ...);

// 便捷宏
#define LOG_DEBUG(module, format, ...) \
Logger_Log(LOG_LEVEL_DEBUG, module, format, ##__VA_ARGS__)

#define LOG_INFO(module, format, ...) \
Logger_Log(LOG_LEVEL_INFO, module, format, ##__VA_ARGS__)

#define LOG_WARN(module, format, ...) \
Logger_Log(LOG_LEVEL_WARN, module, format, ##__VA_ARGS__)

#define LOG_ERROR(module, format, ...) \
Logger_Log(LOG_LEVEL_ERROR, module, format, ##__VA_ARGS__)

#define LOG_FATAL(module, format, ...) \
Logger_Log(LOG_LEVEL_FATAL, module, format, ##__VA_ARGS__)

// 便捷函数
void Logger_Debug(const WCHAR* module, const WCHAR* message);
void Logger_Info(const WCHAR* module, const WCHAR* message);
void Logger_Warn(const WCHAR* module, const WCHAR* message);
void Logger_Error(const WCHAR* module, const WCHAR* message);
void Logger_Separator(void);
void Logger_Section(const WCHAR* title);
void Logger_Banner(const WCHAR* title);
void Logger_CurrentItem(const WCHAR* itemName);
void Logger_Progress(const WCHAR* operation, int current, int total);

#ifdef __cplusplus
}
#endif

#endif // LOGGER_H