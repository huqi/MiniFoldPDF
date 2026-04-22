// utils.h
#ifndef UTILS_H
#define UTILS_H

#include <stdio.h>
#include <windows.h>


#ifdef __cplusplus
extern "C" {
#endif

BOOL GetPathInput(WCHAR* path, int maxSize, const WCHAR* prompt);

#ifdef __cplusplus
}
#endif


#endif // UTILS_H