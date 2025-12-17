#include "main.h"

// --- NDEF 头文件定义 ---

// 1. 定义 TNF 类型
#define TNF_WELL_KNOWN  0x01
#define TNF_MIME_MEDIA  0x02

// 2. 定义目标结构体，用于描述我们要找什么
typedef struct {
    uint8_t tnf;           // 目标 TNF (例如 0x01)
    const char *type_str;  // 目标类型字符串 (例如 "T" 或 "application/vnd.wfa.wsc")
    uint8_t type_len;      // 类型字符串长度
} NdefTarget;

// 3. 定义常用目标的宏
// 文本记录: TNF=0x01, Type="T"
#define TEXT_TAG  (NdefTarget){ TNF_WELL_KNOWN, "T", 1 }

// WiFi配网记录: TNF=0x02, Type="application/vnd.wfa.wsc"
#define WIFI_TAG  (NdefTarget){ TNF_MIME_MEDIA, "application/vnd.wfa.wsc", 23 }

// URI记录 (网页链接): TNF=0x01, Type="U"
#define URI_TAG   (NdefTarget){ TNF_WELL_KNOWN, "U", 1 }


void NDEF_Analyze_Specific(uint8_t *mem, int max_len, NdefTarget target);
