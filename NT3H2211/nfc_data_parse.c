#include "nfc_data_parse.h"

// 递归解析 WSC 数据的辅助函数
void Parse_WSC_Content(uint8_t *p, int len)
{
    int i = 0;
    while (i <= len - 4)
    {
        uint16_t tag  = (p[i] << 8) | p[i+1];
        uint16_t vlen = (p[i+2] << 8) | p[i+3];
        uint8_t *val  = &p[i+4];
        
        if (i + 4 + vlen > len) break; // 安全检查

        // 递归查找 Credential (0x100E)
        if (tag == 0x100E) {
            Parse_WSC_Content(val, vlen);
        }
        // 打印 SSID (0x1045)
        else if (tag == 0x1045) {
            printf("[WiFi] SSID: ");
            for(int k=0; k<vlen; k++) printf("%c", val[k]);
            printf("\r\n");
        }
        // 打印 密码 (0x1027)
        else if (tag == 0x1027) {
            printf("[WiFi] PASS: ");
            for(int k=0; k<vlen; k++) printf("%c", val[k]);
            printf("\r\n");
        }
        i += (4 + vlen);
    }
}

// WiFi Payload 入口处理
void Handle_WiFi_Payload(uint8_t *payload, uint32_t len)
{
    printf(">>> Found WiFi Configuration (%lu bytes)\r\n", len);
    Parse_WSC_Content(payload, len);
}

void Handle_Text_Payload(uint8_t *payload, uint32_t len)
{
    if (len < 1) return;

    uint8_t status = payload[0];
    int is_utf16   = (status & 0x80) >> 7; // 0=UTF8, 1=UTF16
    int lang_len   = (status & 0x3F);      // 语言代码长度 (如 "en" = 2)

    // 实际文本开始的位置 = 状态字节(1) + 语言代码长度
    uint8_t *text_ptr = payload + 1 + lang_len;
    uint32_t text_len = len - (1 + lang_len);

    printf(">>> Found Text Record (Lang: ");
    for(int i=1; i<=lang_len; i++) printf("%c", payload[i]);
    printf("): ");

    // 简单打印 UTF-8，如果是 UTF-16 需要转码，这里仅作 ASCII 兼容打印
    for(uint32_t i=0; i<text_len; i++) {
        // 过滤掉不可见字符，防止乱码刷屏
        if(text_ptr[i] >= 0x20 && text_ptr[i] <= 0x7E)
            printf("%c", text_ptr[i]);
        else
            printf(".");
    }
    printf("\r\n");
}

// 查找 NDEF TLV 起始点的辅助函数
uint8_t* Get_NDEF_Start(uint8_t *mem, int max_len) {
    for (int i = 0; i < max_len - 2; i++) {
        if (mem[i] == 0x03) { // NDEF Message TLV
            return &mem[i];
        }
    }
    return NULL;
}

/**
 * @brief 通用 NDEF 解析器
 * @param mem 指向内存数据的指针 (包含 Block 0/1/2...)
 * @param target 我们要查找的目标格式 (使用宏 TEXT_TAG 或 WIFI_TAG)
 */
void NDEF_Analyze_Specific(uint8_t *mem, int max_len, NdefTarget target)
{
    // 1. 寻找 NDEF 消息
    uint8_t *tlv = Get_NDEF_Start(mem, max_len);
    if (!tlv) {
        printf("No NDEF TLV found.\r\n");
        return;
    }

    // 获取总长度 (简单处理，假设长度 < 255，如果是 0xFF 需要处理 3 字节长度)
    uint32_t msg_total_len = tlv[1]; 
    if (msg_total_len == 0xFF) {
        msg_total_len = (tlv[2] << 8) | tlv[3];
        tlv += 2; 
    }

    uint8_t *p = tlv + 2;     // 指向第一条记录 Header
    uint8_t *end = p + msg_total_len;

    printf("\r\n--- Scanning for TNF:0x%02X, Type:\"%s\" ---\r\n", target.tnf, target.type_str);

    // 2. 遍历 NDEF 链表
    while (p < end)
    {
        uint8_t header = p[0];
        
        // 解析 Flags
        int sr  = (header & 0x10) >> 4; // Short Record
        int il  = (header & 0x08) >> 3; // ID Length
        int tnf = header & 0x07;        // Type Name Format

        // 计算各个字段的长度和偏移
        uint8_t type_len = p[1];
        uint32_t payload_len = 0;
        int offset = 2; // Header(1) + TypeLen(1)

        if (sr) {
            payload_len = p[2];
            offset += 1;
        } else {
            payload_len = (p[2] << 24) | (p[3] << 16) | (p[4] << 8) | p[5];
            offset += 4;
        }

        uint8_t id_len = 0;
        if (il) {
            id_len = p[offset];
            offset += 1;
        }

        // 此时 p + offset 指向 Type 字段的开始
        uint8_t *type_ptr = p + offset;
        uint8_t *payload_ptr = type_ptr + type_len + id_len;
        
        // 计算下一条记录的指针
        uint8_t *next_record = payload_ptr + payload_len;

        // --- 核心比较逻辑 ---
        // 检查 TNF 是否匹配，且 类型长度一致，且 类型内容一致
        if (tnf == target.tnf && 
            type_len == target.type_len && 
            memcmp(type_ptr, target.type_str, type_len) == 0)
        {
            // --- 匹配成功，根据类型分发 ---
            if (memcmp(target.type_str, "application/vnd.wfa.wsc", 23) == 0) {
                Handle_WiFi_Payload(payload_ptr, payload_len);
            }
            else if (memcmp(target.type_str, "T", 1) == 0) {
                Handle_Text_Payload(payload_ptr, payload_len);
            }
            else {
                // 如果定义了新类型但没写处理函数，默认打印 Hex
                printf("Found Match! (No handler for this type)\r\n");
            }
        }

        // 继续下一条
        p = next_record;
    }
    printf("--- Scan Finished ---\r\n");
}