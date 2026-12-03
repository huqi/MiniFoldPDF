// main.c
#include "image_collector.h"
#include <shellapi.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>

#pragma comment(lib, "Shell32.lib")

static void PrintUsage(void) {
    wprintf(L"用法：MiniFoldPDF [--jpeg-quality 1-100] [--resize-to-a4 true|false] "
        L"[--show-image-names true|false] [文件夹路径]\n"
        L"未指定的设置将从 MiniFoldPDF.ini 中读取。\n"
        L"指定选项但未提供文件夹路径时，将使用当前文件夹。\n");
}

static BOOL ParseQuality(const WCHAR* value, int* quality) {
    int parsed = 0;
    if (!value || !*value || !quality) return FALSE;
    while (*value) {
        if (*value < L'0' || *value > L'9') return FALSE;
        parsed = parsed * 10 + (*value - L'0');
        if (parsed > 100) return FALSE;
        value++;
    }
    if (parsed < 1) return FALSE;
    *quality = parsed;
    return TRUE;
}

static BOOL ParseBoolean(const WCHAR* value, BOOL* result) {
    if (!value || !result) return FALSE;
    if (_wcsicmp(value, L"true") == 0 || wcscmp(value, L"1") == 0) {
        *result = TRUE;
        return TRUE;
    }
    if (_wcsicmp(value, L"false") == 0 || wcscmp(value, L"0") == 0) {
        *result = FALSE;
        return TRUE;
    }
    return FALSE;
}

typedef struct {
    IC_SettingsOverrides settings;
    WCHAR folder[MAX_PATH];
    BOOL hasFolder;
} CommandLineOptions;

typedef enum {
    COMMAND_LINE_INVALID,
    COMMAND_LINE_VALID,
    COMMAND_LINE_HELP
} CommandLineResult;

static BOOL ReadOptionValue(
    LPWSTR* arguments,
    int argumentCount,
    int* argumentIndex,
    WCHAR* option,
    size_t optionCount,
    const WCHAR** value) {
    const WCHAR* argument = arguments[*argumentIndex];
    const WCHAR* equals = wcschr(argument, L'=');

    if (equals) {
        size_t optionLength = (size_t)(equals - argument);
        if (optionLength >= optionCount) return FALSE;
        wmemcpy(option, argument, optionLength);
        option[optionLength] = L'\0';
        *value = equals + 1;
        return TRUE;
    }

    if (*argumentIndex + 1 >= argumentCount ||
        wcscpy_s(option, optionCount, argument) != 0) {
        return FALSE;
    }

    *value = arguments[++(*argumentIndex)];
    return TRUE;
}

static BOOL ParseSettingOption(
    const WCHAR* option,
    const WCHAR* value,
    IC_SettingsOverrides* settings) {
    if (_wcsicmp(option, L"--jpeg-quality") == 0) {
        settings->hasJpegQuality = ParseQuality(value, &settings->jpegQuality);
        return settings->hasJpegQuality;
    }
    if (_wcsicmp(option, L"--resize-to-a4") == 0) {
        settings->hasResizeToA4 = ParseBoolean(value, &settings->resizeToA4);
        return settings->hasResizeToA4;
    }
    if (_wcsicmp(option, L"--show-image-names") == 0) {
        settings->hasShowImageNames = ParseBoolean(value, &settings->showImageNames);
        return settings->hasShowImageNames;
    }
    return FALSE;
}

static CommandLineResult ParseCommandLine(
    LPWSTR* arguments,
    int argumentCount,
    CommandLineOptions* options) {
    for (int i = 1; i < argumentCount; ++i) {
        const WCHAR* argument = arguments[i];
        if (wcscmp(argument, L"--help") == 0 || wcscmp(argument, L"-h") == 0) {
            return COMMAND_LINE_HELP;
        }

        if (argument[0] == L'-') {
            WCHAR option[64];
            const WCHAR* value;
            if (!ReadOptionValue(arguments, argumentCount, &i,
                option, _countof(option), &value) ||
                !ParseSettingOption(option, value, &options->settings)) {
                return COMMAND_LINE_INVALID;
            }
            continue;
        }

        if (options->hasFolder || wcslen(argument) >= _countof(options->folder) ||
            wcscpy_s(options->folder, _countof(options->folder), argument) != 0) {
            return COMMAND_LINE_INVALID;
        }
        options->hasFolder = TRUE;
    }

    return COMMAND_LINE_VALID;
}

static BOOL IsValidFolder(const WCHAR* folder) {
    DWORD attributes = GetFileAttributesW(folder);
    return attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

int main(void) {
    _setmode(_fileno(stdout), _O_U16TEXT);
    _setmode(_fileno(stderr), _O_U16TEXT);

    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (!arguments) {
        fwprintf(stderr, L"无法读取命令行参数。\n");
        return 1;
    }

    CommandLineOptions options = { 0 };
    CommandLineResult parseResult = ParseCommandLine(arguments, argumentCount, &options);
    if (parseResult == COMMAND_LINE_HELP) {
        PrintUsage();
        LocalFree(arguments);
        return 0;
    }
    if (parseResult == COMMAND_LINE_INVALID) {
        fwprintf(stderr, L"命令行参数无效。\n");
        PrintUsage();
        LocalFree(arguments);
        return 2;
    }
    if (options.hasFolder && !IsValidFolder(options.folder)) {
        fwprintf(stderr, L"文件夹不存在或路径不是目录：%ls\n", options.folder);
        LocalFree(arguments);
        return 2;
    }

    BOOL interactive = argumentCount == 1;
    int result = IC_Test(
        options.hasFolder ? options.folder : NULL,
        interactive,
        &options.settings);
    LocalFree(arguments);
    return result;
}
