// main.c
#include "image_collector.h"
#include <shellapi.h>
#include <wchar.h>
#include <io.h>
#include <fcntl.h>

#pragma comment(lib, "Shell32.lib")

static void PrintUsage(void) {
    wprintf(L"\u7528\u6CD5\uFF1AMiniFoldPDF [--jpeg-quality 1-100] [--resize-to-a4 true|false] "
        L"[--show-image-names true|false] [\u6587\u4EF6\u5939\u8DEF\u5F84]\n"
        L"\u672A\u6307\u5B9A\u7684\u8BBE\u7F6E\u5C06\u4ECE MiniFoldPDF.ini \u4E2D\u8BFB\u53D6\u3002\n"
        L"\u6307\u5B9A\u9009\u9879\u4F46\u672A\u63D0\u4F9B\u6587\u4EF6\u5939\u8DEF\u5F84\u65F6\uFF0C\u5C06\u4F7F\u7528\u5F53\u524D\u6587\u4EF6\u5939\u3002\n");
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
        fwprintf(stderr, L"\u65E0\u6CD5\u8BFB\u53D6\u547D\u4EE4\u884C\u53C2\u6570\u3002\n");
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
        fwprintf(stderr, L"\u547D\u4EE4\u884C\u53C2\u6570\u65E0\u6548\u3002\n");
        PrintUsage();
        LocalFree(arguments);
        return 2;
    }
    if (options.hasFolder && !IsValidFolder(options.folder)) {
        fwprintf(stderr, L"\u6587\u4EF6\u5939\u4E0D\u5B58\u5728\u6216\u8DEF\u5F84\u4E0D\u662F\u76EE\u5F55\uFF1A%ls\n", options.folder);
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
