#ifndef SYSTEM_CONFIG_LOADER_H
#define SYSTEM_CONFIG_LOADER_H

#if __has_include("system_config.h")
#include "system_config.h"
#else
#include "system_config.h.example"
#endif

#endif /* SYSTEM_CONFIG_LOADER_H */
