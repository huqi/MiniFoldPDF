// main.c
#include "image_collector.h"
#include <shellapi.h>
#include <wchar.h>

#pragma comment(lib, "Shell32.lib")

static void PrintUsage(void) {
    wprintf(L"Usage: MiniFoldPDF [--jpeg-quality 1-100] [--resize-to-a4 true|false] "
        L"[--show-image-names true|false] [folder]\n"
        L"If a setting is omitted, its value is read from MiniFoldPDF.ini.\n"
        L"If folder is omitted when options are supplied, the current folder is used.\n");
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

int main(void) {
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (!arguments) {
        fwprintf(stderr, L"Could not read command-line arguments.\n");
        return 1;
    }

    IC_SettingsOverrides overrides = { 0 };
    WCHAR folder[MAX_PATH] = L"";
    BOOL hasFolder = FALSE;
    BOOL valid = TRUE;

    for (int i = 1; i < argumentCount && valid; ++i) {
        const WCHAR* argument = arguments[i];
        if (wcscmp(argument, L"--help") == 0 || wcscmp(argument, L"-h") == 0) {
            PrintUsage();
            LocalFree(arguments);
            return 0;
        }

        if (argument[0] == L'-') {
            WCHAR option[64];
            const WCHAR* value;
            const WCHAR* equals = wcschr(argument, L'=');
            if (equals) {
                size_t optionLength = (size_t)(equals - argument);
                if (optionLength >= _countof(option)) {
                    valid = FALSE;
                    break;
                }
                wmemcpy(option, argument, optionLength);
                option[optionLength] = L'\0';
                value = equals + 1;
            }
            else {
                if (i + 1 >= argumentCount) {
                    valid = FALSE;
                    break;
                }
                wcscpy_s(option, _countof(option), argument);
                value = arguments[++i];
            }

            if (_wcsicmp(option, L"--jpeg-quality") == 0) {
                overrides.hasJpegQuality = ParseQuality(value, &overrides.jpegQuality);
                valid = overrides.hasJpegQuality;
            }
            else if (_wcsicmp(option, L"--resize-to-a4") == 0) {
                overrides.hasResizeToA4 = ParseBoolean(value, &overrides.resizeToA4);
                valid = overrides.hasResizeToA4;
            }
            else if (_wcsicmp(option, L"--show-image-names") == 0) {
                overrides.hasShowImageNames = ParseBoolean(value, &overrides.showImageNames);
                valid = overrides.hasShowImageNames;
            }
            else {
                valid = FALSE;
            }
        }
        else if (!hasFolder && wcslen(argument) < _countof(folder)) {
            wcscpy_s(folder, _countof(folder), argument);
            hasFolder = TRUE;
        }
        else {
            valid = FALSE;
        }
    }

    if (!valid) {
        fwprintf(stderr, L"Invalid command-line arguments.\n");
        PrintUsage();
        LocalFree(arguments);
        return 2;
    }

    if (hasFolder) {
        DWORD attributes = GetFileAttributesW(folder);
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            fwprintf(stderr, L"The folder does not exist or is not a directory: %ls\n", folder);
            LocalFree(arguments);
            return 2;
        }
    }

    BOOL interactive = argumentCount == 1;
    int result = IC_Test(hasFolder ? folder : NULL, interactive, &overrides);
    LocalFree(arguments);
    return result;
}
