#if 1

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CUSTOM
#define LV_USE_STDLIB_STRING  LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_STDINT_INCLUDE     "stdint.h"
#define LV_STDDEF_INCLUDE     "stddef.h"
#define LV_STDBOOL_INCLUDE    "stdbool.h"
#define LV_INTTYPES_INCLUDE   "inttypes.h"
#define LV_LIMITS_INCLUDE     "limits.h"
#define LV_STDARG_INCLUDE     "stdarg.h"

#define LV_USE_OS             LV_OS_WINDOWS
#define LV_USE_WINDOWS        0

#define LV_COLOR_DEPTH          16
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565
#define LV_DEF_REFR_PERIOD      16
#define LV_DPI_DEF              130
#define LV_USE_FLOAT            1

#define LV_USE_LOG            1
#define LV_LOG_LEVEL          LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF         1

#define LV_USE_THEME_DEFAULT  1
#define LV_THEME_DEFAULT_DARK 1
#define LV_USE_FLEX           1
#define LV_USE_GRID           1

#define LV_FONT_MONTSERRAT_10 1
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEFAULT       &lv_font_montserrat_14

#define LV_USE_ANIMIMG        0
#define LV_USE_BAR            1
#define LV_USE_BUTTON         1
#define LV_USE_BUTTONMATRIX   1
#define LV_USE_IMAGE          1
#define LV_USE_LABEL          1
#define LV_USE_MSGBOX         1
#define LV_USE_SLIDER         1
#define LV_USE_SWITCH         1
#define LV_USE_TEXTAREA       1
#define LV_USE_TILEVIEW       1

#define LV_USE_SYSMON         0
#define LV_USE_THORVG         0
#define LV_BUILD_DEMOS        0
#define LV_BUILD_EXAMPLES     0

#endif /* LV_CONF_H */
#endif
