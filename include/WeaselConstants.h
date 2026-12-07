#pragma once

#ifndef VERSION_MAJOR
#define VERSION_MAJOR 0
#endif
#ifndef VERSION_MINOR
#define VERSION_MINOR 1
#endif
#ifndef VERSION_PATCH
#define VERSION_PATCH 0
#endif
#ifndef PRODUCT_VERSION
#define PRODUCT_VERSION 0.1.0
#endif
#ifndef FILE_VERSION
#define FILE_VERSION "0.1.0.0"
#endif

#define WEASEL_CODE_NAME "SayItIME"
#define WEASEL_REG_KEY L"Software\\SayIt\\IME"
#define RIME_REG_KEY L"Software\\SayIt"

#define STRINGIZE(x) #x
#define VERSION_STR(x) STRINGIZE(x)
#define WEASEL_VERSION VERSION_STR(VERSION_MAJOR.VERSION_MINOR.VERSION_PATCH)
#define WEASEL_PRODUCT_VERSION VERSION_STR(PRODUCT_VERSION)
