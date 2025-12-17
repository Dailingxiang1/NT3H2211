/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2025 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "i2c.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "nt3h2211.h"
#include "nfc_data_parse.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
int fputc(int Byte,FILE *ftr)
{
	HAL_UART_Transmit(&huart1,(uint8_t*)&Byte,1,10);
	return Byte;
}
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
#define NT3H_FD_PORT  GPIOB
#define NT3H_FD_PIN   GPIO_PIN_0


extern I2C_HandleTypeDef hi2c1;

void NT3H_Scan_And_Fix_Address(void)
{
    printf("\r\n=== I2C Bus Scanner & Auto-Repair ===\r\n");

    HAL_StatusTypeDef st;
    uint8_t target_addr7 = 0x55;      // 目标 7-bit 地址
    uint8_t found_addr7 = 0;          // 实际找到的地址
    uint8_t device_found = 0;         // 标志位

    // 1. 扫描 0 - 127 所有地址
    for (uint8_t i = 0; i < 128; i++)
    {
        // HAL库使用 8-bit 地址 (i << 1)
        if (HAL_I2C_IsDeviceReady(&hi2c1, (i << 1), 2, 5) == HAL_OK)
        {
            printf("Found device at 7-bit: 0x%02X (Write Addr: 0x%02X)\r\n", i, i << 1);
            
            // 假设总线上只有 NT3H 或者我们在找丢失的 NT3H
            // 如果你有其他 I2C 传感器，请在这里排除它们的地址
            found_addr7 = i;
            device_found = 1;
            
            // 如果找到了正确的地址，直接标记并跳出（或者继续扫看有没有别的）
            if (found_addr7 == target_addr7)
            {
                printf("✔ Device is at CORRECT address (0x55).\r\n");
                return; // 一切正常，直接返回
            }
        }
    }

    if (device_found == 0)
    {
        printf("❌ No I2C devices found! Check wiring (SDA/SCL/Pull-ups).\r\n");
        return;
    }

    // 2. 如果找到了设备，但不是 0x55，尝试修复
    printf("⚠ Device found at 0x%02X, but expected 0x55. Attempting to FIX...\r\n", found_addr7);

    uint8_t current_write_addr = found_addr7 << 1;
    uint8_t block0[16];

    // --- 步骤 A: 读取 Block 0 (必须读出来，不能直接覆盖，因为里面有 UID) ---
    // 注意：使用的是扫描到的“错误”地址来读取
    st = HAL_I2C_Mem_Read(&hi2c1, current_write_addr, 0x00, I2C_MEMADD_SIZE_8BIT, block0, 16, 100);
    
    if (st != HAL_OK)
    {
        printf("❌ Read Block 0 failed! Cannot fix. Error: 0x%08X\r\n", hi2c1.ErrorCode);
        return;
    }

    printf("Original Block 0 Data: ");
    for(int i=0; i<16; i++) printf("%02X ", block0[i]);
    printf("\r\n");

    // --- 步骤 B: 修改第 0 字节为 0xAA ---
    // NT3H 的 Block 0 第 0 字节存储的是 "I2C Slave Address" (通常存 8-bit 值 0xAA)
    if (block0[0] == 0xAA)
    {
        printf("Strange... Memory says 0xAA but device responded at 0x%02X. Glitch?\r\n", found_addr7);
    }
    
    block0[0] = 0xAA; // 强制改回 0xAA

    // --- 步骤 C: 写回 Block 0 ---
    st = HAL_I2C_Mem_Write(&hi2c1, current_write_addr, 0x00, I2C_MEMADD_SIZE_8BIT, block0, 16, 100);

    if (st == HAL_OK)
    {
        printf("✔ Repair Command Sent! Address Byte set to 0xAA.\r\n");
        printf(">>> PLEASE POWER CYCLE THE DEVICE NOW <<<\r\n"); 
        // NT3H 修改地址后，通常需要断电重启或复位才能在新地址响应
    }
    else
    {
        printf("❌ Fix failed during Write. Error: 0x%08X\r\n", hi2c1.ErrorCode);
    }
}

uint8_t user[16 * 60];   // 960 bytes

void NT3H_Read_FullUser()
{
    for (uint8_t block = 1; block <= 0x38; block++)   // 1 → 56 blocks
    {
        HAL_I2C_Mem_Read(&hi2c1,
                         0xAA,                     // NT3H I2C 地址 (write)
                         block,                   // block number
                         I2C_MEMADD_SIZE_8BIT,
                         &user[(block - 1) * 16],
                         16,
                         100);

        HAL_Delay(2);
    }
}
int FindNDEF(uint8_t *mem, int len)
{
    for (int i = 0; i < len - 1; i++)
    {
        if (mem[i] == 0x03)      // TLV type = NDEF message
            return i;
    }
    return -1;
}
void Parse_WSC(uint8_t *p, int len)
{
    // Credential wrapper
    if (len > 4)
    {
        uint16_t tag = (p[0] << 8) | p[1];
        uint16_t plen = (p[2] << 8) | p[3];

        if (tag == 0x100E)
        {
            printf("Found Credential Wrapper\n");
            p += 4;
            len = plen;
        }
    }

    int i = 0;
    while (i + 4 < len)
    {
        uint16_t attr = (p[i] << 8) | p[i+1];
        uint16_t vlen = (p[i+2] << 8) | p[i+3];
        uint8_t *val  = &p[i+4];

        if (attr == 0x1045)   // SSID
        {
            printf("SSID: ");
            for (int k = 0; k < vlen; k++)
                printf("%c", val[k]);
            printf("\r\n");
        }

        if (attr == 0x1027)   // Password
        {
            printf("Password: ");
            for (int k = 0; k < vlen; k++)
                printf("%c", val[k]);
            printf("\r\n");
        }

        i += 4 + vlen;
    }
}


void Parse_WiFi_WSC(uint8_t *p, int len)
{
    // --- 修复部分开始 ---
    // 检查是否有 Credential Header (0x100E) 包裹
    // WiFi 配置通常被包裹在 Credential (10 0E) 属性中，这是一个容器
    if (len > 4)
    {
        uint16_t top_tag = (p[0] << 8) | p[1];
        uint16_t top_len = (p[2] << 8) | p[3];

        if (top_tag == 0x100E) 
        {
            printf("Found Credential Tag (0x100E), stripping header...\r\n");
            // 剥离头部，指针向后移4字节，长度减4
            p += 4;
            len = top_len; // 或者 len -= 4，通常 top_len 就是剩余长度
        }
    }
    // --- 修复部分结束 ---

    int i = 0;
    while (i < len - 4)
    {
        uint16_t attr = (p[i] << 8) | p[i+1];
        uint16_t vlen = (p[i+2] << 8) | p[i+3];
        uint8_t *val  = &p[i+4];

        if (attr == 0x1045)
        {
            printf("SSID: ");
            for (int k=0; k<vlen; k++) printf("%c", val[k]);
            printf("\r\n");
        }

        if (attr == 0x1027)
        {
            printf("Password: ");
            for (int k=0; k<vlen; k++) printf("%c", val[k]);
            printf("\r\n");
        }

        // 增加安全检查，防止 vlen 异常导致死循环或越界
        if (vlen == 0 && attr == 0) break; 
        
        i += 4 + vlen; 
    }
}

uint8_t* SkipRecord(uint8_t* p)
{
    uint8_t header   = p[0];
    uint8_t type_len = p[1];
    uint32_t payload_len;

    int offset = 2;

    // SR flag
    if (header & 0x10)
    {
        payload_len = p[2];
        offset += 1;
    }
    else
    {
        payload_len = (p[2] << 24) | (p[3] << 16) |
                      (p[4] << 8)  |  p[5];
        offset += 4;
    }

    // ID flag
    if (header & 0x08)
    {
        uint8_t id_len = p[offset];
        offset += (1 + id_len);
    }

    offset += type_len;
    offset += payload_len;

    return p + offset;
}

/* 辅助函数：在内存中寻找 NDEF 消息的起始点 (TLV Type = 0x03) */
uint8_t* Find_NDEF_Start_Ptr(uint8_t *mem, int total_len)
{
    for (int i = 0; i < total_len - 2; i++)
    {
        if (mem[i] == 0x03) // NDEF TLV
        {
            uint8_t len = mem[i+1];

            if (len == 0) continue;      // 跳过“空 NDEF TLV”
            if (len == 0xFF) continue;   // 跳过未知 TLV

            printf("Found NDEF TLV at offset: %d\r\n", i);
            return &mem[i];
        }
    }

    return NULL;
}

void HexDump(const char* desc, void* addr, int len) {
    int i;
    unsigned char* buff = (unsigned char*)addr;
    printf("%s:\r\n", desc);
    for (i = 0; i < len; i++) {
        if (i % 16 == 0) printf("  %04X: ", i);
        printf("%02X ", buff[i]);
        if ((i + 1) % 16 == 0) printf("\r\n");
    }
    printf("\r\n");
}

// 定义 WSC 常量
#define WSC_ATTR_CREDENTIAL 0x100E
#define WSC_ATTR_SSID       0x1045
#define WSC_ATTR_KEY        0x1027
// 全局变量存储 WiFi 信息
char wifi_ssid[64];
char wifi_pass[64];
uint8_t new_config_flag = 0;

// 递归解析 WSC TLV 数据
void Parse_WSC_Recursive(uint8_t *p, int len)
{
    int i = 0;
    
    // 循环直到剩余长度不足以包含一个最小 TLV (Tag 2B + Len 2B)
    while (i <= len - 4)
    {
        uint16_t tag  = (p[i] << 8) | p[i+1];
        uint16_t vlen = (p[i+2] << 8) | p[i+3];
        uint8_t *val  = &p[i+4];

        // 安全检查：防止长度越界导致死循环或非法访问
        if (i + 4 + vlen > len) {
            printf("Error: WSC TLV length overflow at offset %d\r\n", i);
            break; 
        }

        // --- 1. 发现 Credential 容器 (0x100E) ---
        // 密码通常包裹在这里面，必须进入查找
        if (tag == WSC_ATTR_CREDENTIAL)
        {
            printf("Found Credential Container (0x100E), Length: %d. Diving in...\r\n", vlen);
            Parse_WSC_Recursive(val, vlen); // 递归调用解析 Value 部分
        }

        // --- 2. 发现 SSID (0x1045) ---
        else if (tag == WSC_ATTR_SSID)
        {
            memset(wifi_ssid, 0, sizeof(wifi_ssid));
            // 保护一下最大长度
            int copy_len = (vlen < sizeof(wifi_ssid) - 1) ? vlen : sizeof(wifi_ssid) - 1;
            memcpy(wifi_ssid, val, copy_len);
            printf("Found SSID: %s\r\n", wifi_ssid);
        }

        // --- 3. 发现密码 (0x1027) ---
        else if (tag == WSC_ATTR_KEY)
        {
            memset(wifi_pass, 0, sizeof(wifi_pass));
            int copy_len = (vlen < sizeof(wifi_pass) - 1) ? vlen : sizeof(wifi_pass) - 1;
            memcpy(wifi_pass, val, copy_len);
            printf("Found PASS: %s\r\n", wifi_pass);
        }
        else
        {
             // printf("Skipping Tag: 0x%04X, Len: %d\r\n", tag, vlen);
        }

        // 移动到下一个 TLV
        i += (4 + vlen);
    }
}

void ParseNDEF(void)
{
    // 1. 寻找 NDEF 消息起点
    uint8_t *tlv = Find_NDEF_Start_Ptr(user, 960); // 假设 user 足够大
    if (!tlv) {
        printf("No NDEF Message TLV found in memory.\r\n");
        return;
    }

    // TLV 格式: [Type 0x03] [Len] [Value...]
    // 注意: 这里简单假设 NDEF 消息本身长度 < 255 (Len 为 1 字节)
    // 如果整个 NDEF 很大，Len 可能是 0xFF, L_High, L_Low (3字节)，这里暂按1字节处理
    uint32_t msg_len = tlv[1];
    if (msg_len == 0xFF) {
        msg_len = (tlv[2] << 8) | tlv[3];
        tlv += 2; // 跳过扩充长度字节
    }
    
    uint8_t* p = tlv + 2; 
    uint8_t* end = p + msg_len;

    printf("NDEF Message Found. Len: %lu bytes\r\n", msg_len);

    // 2. 遍历 NDEF Records
    while (p < end)
    {
        uint8_t header = p[0];
        
        // 解析 Header Flags
        int mb = (header & 0x80) >> 7; // Message Begin
        int me = (header & 0x40) >> 6; // Message End
        int cf = (header & 0x20) >> 5; // Chunk Flag
        int sr = (header & 0x10) >> 4; // Short Record (关键!)
        int il = (header & 0x08) >> 3; // ID Length Present (关键!)
        int tnf = header & 0x07;

        uint8_t type_len = p[1];
        uint32_t payload_len = 0;
        int header_size = 2; // Header byte + Type Len byte

        // 计算 Payload Length
        if (sr) {
            payload_len = p[2];
            header_size += 1;
        } else {
            payload_len = (p[2] << 24) | (p[3] << 16) | (p[4] << 8) | p[5];
            header_size += 4;
        }

        // 处理 ID Length (如果存在)
        uint8_t id_len = 0;
        if (il) {
            id_len = p[header_size];
            header_size += 1;
        }

        // 计算指针位置
        // Record 结构: [Header] [TypeLen] [PayloadLen] [IDLen(opt)] [Type] [ID(opt)] [Payload]
        uint8_t* type_ptr = p + header_size;
        uint8_t* id_ptr   = type_ptr + type_len;
        uint8_t* payload_ptr = id_ptr + id_len;
        
        // 下一条 Record 的起始位置 (即使我们不处理当前条，也要算对位置)
        uint8_t* next_record = payload_ptr + payload_len;

        // 打印调试信息
        printf("Record: TNF=%d, TypeLen=%d, PayloadLen=%lu, SR=%d, IL=%d\r\n", 
               tnf, type_len, payload_len, sr, il);

        // 检查是否是 WiFi 配置 (MIME Type: application/vnd.wfa.wsc)
        if (tnf == 0x02 && type_len == 23 && 
            memcmp(type_ptr, "application/vnd.wfa.wsc", 23) == 0)
        {
            printf(">>> Found WiFi WSC Record! Parsing Payload...\r\n");
            // 打印 Payload 数据以便调试
            HexDump("WSC Payload", payload_ptr, payload_len > 64 ? 64 : payload_len);
            
            // 解析 WiFi 数据
            Parse_WSC_Recursive(payload_ptr, payload_len);
        }
        else
        {
             // 打印 Type 看看是什么
             printf("Skipping Type: ");
             for(int k=0; k<type_len; k++) printf("%c", type_ptr[k]);
             printf("\r\n");
        }

        // 移动到下一条
        p = next_record;
    }
}

void DumpUserMemory()
{
    uint8_t buf[16];

    for (uint8_t block = 0; block < 59; block++)
    {
        HAL_I2C_Mem_Read(&hi2c1,
                         0xAA,              // NT3H 地址
                         block,
                         I2C_MEMADD_SIZE_8BIT,
                         buf,
                         16,
                         100);

        printf("Block %02d: ", block);
        for (int i = 0; i < 16; i++)
            printf("%02X ", buf[i]);
        printf("\r\n");
    }
}



void Process_WiFi_Tag(void)
{
    uint8_t header_block[16];
    
    // 1. 读取 Block 0 (为了确认是 NTAG) 和 Block 1/2 (NDEF 头)
    // 通常 NDEF 消息开始于 Block 1 或 2，取决于 Capability Container
    // 我们假设它是标准的 NDEF 格式，从 Block 4 (User Memory Start) 或紧接 CC 之后
    // 你的代码里直接读 User Memory，我们先读前 16 字节分析
    
    // 简单起见，调用你原来的全量读取，或者只读前 64 字节如果配置不长
    printf("Reading NTAG Memory...\r\n");
    NT3H_Read_FullUser(); 
    
    // 2. 解析
    printf("Parsing NDEF...\r\n");
    ParseNDEF(); // 你的解析函数需要稍作修改把 SSID/Pass 存到全局变量
}



void DumpBlock(uint8_t addr)
{
    uint8_t buf[16];
	
        HAL_I2C_Mem_Read(&hi2c1,
                         0xAA,              // NT3H 地址
                         addr,
                         I2C_MEMADD_SIZE_8BIT,
                         buf,
                         16,
                         100);

        printf("Block %02x: ", addr);
        for (int i = 0; i < 16; i++)
            printf("%02X ", buf[i]);
        printf("\r\n");
}

void NT3H_Full_Repair_CorrectAddr(void)
{
    HAL_StatusTypeDef st;
    uint8_t b38[16];
    uint8_t b39[16];
    uint8_t b3A[16];

    printf("\r\n=== NT3H Full Repair (Correct I2C Addr) ===\r\n");

    // ---------- Block 0x38 : 包含 E0~E3 ----------
    st = HAL_I2C_Mem_Read(&hi2c1, 0xAA, 0x38,
                          I2C_MEMADD_SIZE_8BIT, b38, 16, 100);
    printf("Read 0x38: %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");
    if (st != HAL_OK) return;

    // E2 : Dynamic Lock Bytes -> 全部清零（4字节）
    // E2 在 block 0x38 中的偏移：2 * 4 = 8
    b38[8]  = 0x00;
    b38[9]  = 0x00;
    b38[10] = 0x00;
    b38[11] = 0x00;

    // E3 : RFU, RFU, RFU, AUTH0
    // 偏移：3 * 4 = 12
    b38[12] = 0x00;  // RFU
    b38[13] = 0x00;  // RFU
    b38[14] = 0x00;  // RFU
    b38[15] = 0xFF;  // AUTH0 = 0xFF -> 完全关闭密码保护

    st = HAL_I2C_Mem_Write(&hi2c1, 0xAA, 0x38,
                           I2C_MEMADD_SIZE_8BIT, b38, 16, 100);
    printf("Fix Block 0x38 (DynLock + AUTH0): %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");
    if (st != HAL_OK) return;

    // ---------- Block 0x39 : 包含 E4~E7 ----------
    st = HAL_I2C_Mem_Read(&hi2c1, 0xAA, 0x39,
                          I2C_MEMADD_SIZE_8BIT, b39, 16, 100);
    printf("Read 0x39: %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");
    if (st != HAL_OK) return;

    // E4 : ACCESS, RFU, RFU, RFU
    // 偏移：0 * 4 = 0
    b39[0] = 0x00; // ACCESS = 0x00 (NFC_PROT=0, AUTHLIM=0)
    b39[1] = 0x00;
    b39[2] = 0x00;
    b39[3] = 0x00;

    // E5 : PWD (32-bit)
    // 偏移：1 * 4 = 4
    b39[4] = 0xFF;
    b39[5] = 0xFF;
    b39[6] = 0xFF;
    b39[7] = 0xFF;

    // E6 : PACK (16-bit), RFU, RFU
    // 偏移：2 * 4 = 8
    b39[8]  = 0x00; // PACK[15:8]
    b39[9]  = 0x00; // PACK[7:0]
    b39[10] = 0x00; // RFU
    b39[11] = 0x00; // RFU

    // E7 : PT_I2C, RFU, RFU, RFU
    // 偏移：3 * 4 = 12
    b39[12] = 0x00; // PT_I2C: 默认 0x00 (2K_PROT=0, I2C_PROT=00)
    b39[13] = 0x00;
    b39[14] = 0x00;
    b39[15] = 0x00;

    st = HAL_I2C_Mem_Write(&hi2c1, 0xAA, 0x39,
                           I2C_MEMADD_SIZE_8BIT, b39, 16, 100);
    printf("Fix Block 0x39 (ACCESS/PWD/PACK/PT_I2C): %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");
    if (st != HAL_OK) return;

    // ---------- Block 0x3A : E8~EB (配置寄存器) ----------
    st = HAL_I2C_Mem_Read(&hi2c1, 0xAA, 0x3A,
                          I2C_MEMADD_SIZE_8BIT, b3A, 16, 100);
    printf("Read 0x3A: %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");
    if (st != HAL_OK) return;

    // E8 : NC_REG, LAST_NDEF_BLOCK, SRAM_MIRROR_BLOCK, WDT_LS
    // 偏移：0 * 4 = 0
    b3A[0] = 0x01; // NC_REG: TRANSFER_DIR=1, 其余 0 -> NFC 可以正常写 EEPROM
    b3A[1] = 0x00; // LAST_NDEF_BLOCK = 0（后面手机写了再更新）
    b3A[2] = 0xF8; // SRAM_MIRROR_BLOCK 默认 F8h
    b3A[3] = 0x48; // WDT_LS 默认 0x48

    // E9 : WDT_MS, I2C_CLOCK_STR, REG_LOCK, RFU
    // 偏移：1 * 4 = 4
    b3A[4] = 0x08; // WDT_MS 默认 0x08
    b3A[5] = 0x01; // I2C_CLOCK_STR = 1 (允许时钟拉伸)
    b3A[6] = 0x00; // REG_LOCK = 0 (不锁配置)
    b3A[7] = 0x00; // RFU

    st = HAL_I2C_Mem_Write(&hi2c1, 0xAA, 0x3A,
                           I2C_MEMADD_SIZE_8BIT, b3A, 16, 100);
    printf("Fix Block 0x3A (NC_REG/.../REG_LOCK): %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");
    if (st != HAL_OK) return;

    // ---------- Block 0x01 : 写回一个空 NDEF 方便手机 ----------
//    uint8_t block1[16] = {0};
//    block1[0] = 0x03; // NDEF Message TLV
//    block1[1] = 0x00; // Len = 0
//    block1[2] = 0xFE; // Terminator TLV

//    st = HAL_I2C_Mem_Write(&hi2c1, 0xAA, 0x01,
//                           I2C_MEMADD_SIZE_8BIT, block1, 16, 100);
//    printf("Fix Block 0x01 (Empty NDEF): %s\r\n", (st == HAL_OK) ? "OK" : "FAIL");

//    printf("=== Repair finished. Power-cycle the NT3H is recommended. ===\r\n");
}



typedef enum {
    STATE_IDLE = 0,         // 无手机，等待
    STATE_RF_PRESENT,        // 手机贴着，正在写
    STATE_DATA_READY         // 手机拿开，MCU 应该读取
} NFC_STATE;

NFC_STATE nfc_state = STATE_IDLE;
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_I2C1_Init();
  /* USER CODE BEGIN 2 */
	__HAL_RCC_GPIOC_CLK_ENABLE();
	GPIO_InitTypeDef GPIO_InitStruct = {0};
	GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);
	
	__HAL_RCC_GPIOB_CLK_ENABLE();
	GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
	
	uint8_t last_fd = 1;   // 上一次状态，开始认为 FD=High（无手机）
	uint8_t fd;

	NT3H_Read_FullUser();
	NDEF_Analyze_Specific(user,sizeof(user),WIFI_TAG);
	NDEF_Analyze_Specific(user,sizeof(user),TEXT_TAG);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    fd = HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0);

    switch (nfc_state)
    {
        case STATE_IDLE:
            if (fd == 0)  // 手机靠近
            {
                printf("📱 手机靠近，等待写入...\r\n");
                nfc_state = STATE_RF_PRESENT;
							
								HAL_GPIO_WritePin(GPIOC,GPIO_PIN_13,GPIO_PIN_SET);
            }
            break;

        case STATE_RF_PRESENT:
            if (fd == 1)  // 手机拿开
            {
                printf("📴 手机离开！准备读取 NDEF...\r\n");
                nfc_state = STATE_DATA_READY;
							
								HAL_GPIO_WritePin(GPIOC,GPIO_PIN_13,GPIO_PIN_RESET);
            }
            break;

        case STATE_DATA_READY:
            printf("🔍 正在读取并解析 NFC 数据...\r\n");

            NT3H_Read_FullUser();  
            NDEF_Analyze_Specific(user, sizeof(user), WIFI_TAG);
            NDEF_Analyze_Specific(user, sizeof(user), TEXT_TAG);

            printf("✔ 解析完成，回到空闲状态。\r\n\r\n");
            nfc_state = STATE_IDLE;
            break;
    }

    HAL_Delay(20);
  
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
