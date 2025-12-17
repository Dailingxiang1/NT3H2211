#include "nt3h2211.h"

extern I2C_HandleTypeDef hi2c1;
#define NT3H_I2C_ADDR  (0x55 << 1)  // HAL 需要 8bit 地址

uint8_t NT3H_WriteBlock(uint8_t block, uint8_t *data16)
{
    return HAL_I2C_Mem_Write(&hi2c1,
                             NT3H_I2C_ADDR,
                             block,
                             I2C_MEMADD_SIZE_8BIT,
                             data16,
                             16,
                             100);
}

uint8_t NT3H_ReadBlock(uint8_t block, uint8_t *data16)
{
    return HAL_I2C_Mem_Read(&hi2c1,
                             NT3H_I2C_ADDR,
                             block,
                             I2C_MEMADD_SIZE_8BIT,
                             data16,
                             16,
                             100);
}


void NT3H_Init_CC()
{
    uint8_t block0[16];

    // 读取 block0（地址 00h，包含 page00~03）
    NT3H_ReadBlock(0x00, block0);

    // 修改 page03（block0 的 byte 12~15）
    block0[12] = 0xE1;
    block0[13] = 0x10;
    block0[14] = 0xEA;
    block0[15] = 0x00;

		block0[0] = 0xAA; // block0 第一字节代表I2C地址，要强制写回0xAA,不然会出问题，读出来不是真实的值
    // 回写 block0
    NT3H_WriteBlock(0x00, block0);

    HAL_Delay(5); // EEPROM 编程时间
}

void NT3H_DisablePassword()
{
    uint8_t block38[16];

    NT3H_ReadBlock(0x38, block38);

    block38[3] = 0xFF;  // AUTH0 = FF -> no password protection

    NT3H_WriteBlock(0x38, block38);

    HAL_Delay(5);
}

void Debug_Read_CC()
{
    uint8_t block0[16];
    NT3H_ReadBlock(0x00, block0);

    printf("CC: %02X %02X %02X %02X\r\n",
           block0[12], block0[13], block0[14], block0[15]);
}

void NT3H_Config_FD_FieldDetect(void)
{
    uint8_t cfg[16];

    // 1. 读取 Block 0x3A（配置寄存器区）
    if (HAL_I2C_Mem_Read(&hi2c1, 0xAA, 0x3A, I2C_MEMADD_SIZE_8BIT,
                         cfg, 16, 100) != HAL_OK)
    {
        printf("Read Block 3A failed!\r\n");
        return;
    }

    // 2. 修改 NC_REG (Byte 0)
    // FD_OFF = 11 (bit5=1, bit4=1) → 无 RF 场时 FD = High
    // FD_ON  = 00 (bit3=0, bit2=0) → 有 RF 场时 FD = Low
    // 保留其他位（如 TRANSFER_DIR=1）
    cfg[0] &= 0x03;        // 清除 bit2~bit5
    cfg[0] |= 0x30;        // 设置 FD_OFF=11 + FD_ON=00

    // 3. 写回配置
    if (HAL_I2C_Mem_Write(&hi2c1, 0xAA, 0x3A, I2C_MEMADD_SIZE_8BIT,
                          cfg, 16, 100) != HAL_OK)
    {
        printf("Write Block 3A failed!\r\n");
        return;
    }

    printf("? NT3H FD Config OK: FD_OFF=11, FD_ON=00\r\n");
}
