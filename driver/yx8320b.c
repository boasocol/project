/************************************************************************************************************
 * @file    yx8320b.c
 * @brief   YX8320B 数字温湿度传感器驱动（软件模拟 I2C，标准模式 100kHz）
 * @note    参考《YX8320B Datasheet Ver1.0 20241205》
 *          - 从机地址：7bit 0x44（写 0x88 / 读 0x89），兼容 SMBus/I2C，最高 1MHz
 *          - 单次测量命令（时钟拉伸关闭）：0x240B，测量时长 tMEAS <= 60ms
 *          - 读回 6 字节：温度MSB/LSB + CRC + 湿度MSB/LSB + CRC
 *          - 换算：RH(%RH) = 100 * raw / (2^16-1)
 *                   T(°C)   = -45 + 175 * raw / (2^16-1)
 *          - CRC-8：多项式 0x31(x8+x5+x4+1)、初值 0xFF、输入/输出不取反（例 CRC(0xABCD)=0x6F）
 *          引脚（软件 I2C，仅两根通信脚，需外接 4.7k~10k 上拉到 VCC）：
 *            PB0 = SCL，PB1 = SDA
 ************************************************************************************************************/
#include "yx8320b.h"
#include "bsp_pins.h"          /* YX_SCL/SDA 引脚映射（P1 集中，2026-09-03） */
#include "BFTM0.h"             /* bftm0_ct 1ms 节拍，用于 ms 级延时 */

/* ==================== SCL 操作（推挽输出） ==================== */
#define YX_SCL_HIGH()  GPIO_SetOutBits(YX_SCL_GPIO, YX_SCL_PIN)
#define YX_SCL_LOW()   GPIO_ClearOutBits(YX_SCL_GPIO, YX_SCL_PIN)

/* ==================== SDA 操作（双向：输出/输入切换） ==================== */
#define YX_SDA_OUT()   GPIO_DirectionConfig(YX_SDA_GPIO, YX_SDA_PIN, GPIO_DIR_OUT)
#define YX_SDA_IN()    GPIO_DirectionConfig(YX_SDA_GPIO, YX_SDA_PIN, GPIO_DIR_IN)
#define YX_SDA_HIGH()  GPIO_SetOutBits(YX_SDA_GPIO, YX_SDA_PIN)
#define YX_SDA_LOW()   GPIO_ClearOutBits(YX_SDA_GPIO, YX_SDA_PIN)
#define YX_SDA_READ()  GPIO_ReadInBit(YX_SDA_GPIO, YX_SDA_PIN)

/* ==================== 地址/命令 ==================== */
/* 用户实测：YX8320B 7 位地址 = 0x45（写 0x8A / 读 0x8B），经 8 位机验证可用。
   手册 Ordering 表亦写 0x8A（仅 I2C 时序图 Fig4/5 画 0x88/0x89）。
   故 0x8A 优先，0x88 留作备选探测。 */
#define YX_ADDR_W_LIST  { 0x8Au, 0x88u }
#define YX_ADDR_R(aw)   ((aw) | 0x01u)   /* 读地址 = 写地址 | 1 */
#define YX_CMD_MSB     0x24u        /* 单次测量命令 MSB（时钟拉伸关闭） */
#define YX_CMD_LSB     0x0Bu        /* 单次测量命令 LSB */
#define YX_T_MEAS_MS   100u         /* 等待测量完成（手册 <=60ms，留足余量 100ms） */

/* ==================== 微秒级延时（基于 SystemCoreClock 精确校准） ==================== */
/* 48MHz 下 1us = 48 周期；Cortex-M0+ 空循环约 3 周期/轮（含 volatile 读写） */
static void YX_DelayUs(volatile u32 us)
{
  volatile u32 n = us * (SystemCoreClock / 1000000u) / 3u + 1u;
  while (n--);
}

/* ==================== 毫秒级延时（基于 BFTM0 1ms 节拍） ==================== */
static void YX_DelayMs(u32 ms)
{
  vu32 target = bftm0_ct + ms;
  while ((vu32)bftm0_ct < target);
}

/* ==================== 软件 I2C 底层（标准 100kHz：半周期 5us） ==================== */
#define YX_HALF_US   5u

static void YX_I2C_Start(void)
{
  YX_SDA_OUT();
  YX_SDA_HIGH();
  YX_SCL_HIGH();
  YX_DelayUs(YX_HALF_US);
  YX_SDA_LOW();                 /* SCL 高时 SDA 拉低 = START */
  YX_DelayUs(YX_HALF_US);
  YX_SCL_LOW();
  YX_DelayUs(YX_HALF_US);
}

static void YX_I2C_Stop(void)
{
  YX_SDA_OUT();
  YX_SDA_LOW();
  YX_SCL_HIGH();
  YX_DelayUs(YX_HALF_US);
  YX_SDA_HIGH();                /* SCL 高时 SDA 拉高 = STOP */
  YX_DelayUs(YX_HALF_US);
}

/* 发送一字节，返回从机 ACK（0=有 ACK，1=无 ACK/NACK） */
static u8 YX_I2C_WriteByte(u8 data)
{
  u8 ack;
  YX_SDA_OUT();
  for (u8 i = 0; i < 8; i++)
  {
    if (data & 0x80u) YX_SDA_HIGH();
    else              YX_SDA_LOW();
    data <<= 1;
    YX_DelayUs(YX_HALF_US / 2);
    YX_SCL_HIGH();
    YX_DelayUs(YX_HALF_US);
    YX_SCL_LOW();
    YX_DelayUs(YX_HALF_US / 2);
  }
  /* 读 ACK：释放 SDA，时钟第 9 个上升沿采样 */
  YX_SDA_IN();
  YX_DelayUs(YX_HALF_US / 2);
  YX_SCL_HIGH();
  YX_DelayUs(YX_HALF_US);
  ack = (u8)YX_SDA_READ();      /* 低=ACK，高=NACK */
  YX_SCL_LOW();
  YX_DelayUs(YX_HALF_US / 2);
  YX_SDA_OUT();
  return ack;
}

/* 接收一字节；ack=1 主发 ACK，ack=0 主发 NACK（最后一字节） */
static u8 YX_I2C_ReadByte(u8 ack)
{
  u8 data = 0;
  YX_SDA_IN();
  for (u8 i = 0; i < 8; i++)
  {
    data <<= 1;
    YX_SCL_HIGH();
    YX_DelayUs(YX_HALF_US);
    if (YX_SDA_READ()) data |= 0x01u;
    YX_SCL_LOW();
    YX_DelayUs(YX_HALF_US);
  }
  /* 应答位 */
  YX_SDA_OUT();
  if (ack) YX_SDA_LOW();
  else     YX_SDA_HIGH();
  YX_DelayUs(YX_HALF_US / 2);
  YX_SCL_HIGH();
  YX_DelayUs(YX_HALF_US);
  YX_SCL_LOW();
  YX_DelayUs(YX_HALF_US / 2);
  YX_SDA_IN();
  return data;
}

/* 探测指定写地址是否有从机 ACK（1=有应答，0=无） */
static u8 YX_ProbeAck(u8 addr_w)
{
  u8 ok;
  YX_I2C_Start();
  ok = (YX_I2C_WriteByte(addr_w) == 0);
  YX_I2C_Stop();
  YX_DelayMs(1);
  return ok;
}

/* ==================== CRC-8（多项式 0x31，初值 0xFF，非反射） ==================== */
static u8 YX_CRC8(const u8 *data, u8 len)
{
  u8 crc = 0xFFu;
  for (u8 i = 0; i < len; i++)
  {
    crc ^= data[i];
    for (u8 j = 0; j < 8; j++)
      crc = (crc & 0x80u) ? (u8)((crc << 1) ^ 0x31u) : (u8)(crc << 1);
  }
  return crc;
}

/* ==================== 初始化 ==================== */
/**
 * @brief  初始化软件 I2C 引脚（PB0=SCL, PB1=SDA）
 * @note   使能 GPIOB 时钟；SCL 推挽输出；SDA 默认释放（输入+上拉），待用时切换方向。
 *         上电后传感器需 <=3ms 准备，此处延时 10ms 保证就绪。
 *         初始化末尾对 0x88/0x8A 两个候选地址做 ACK 探测，可通过
 *         YX8320B_GetAddr() 查询实际应答地址（未应答返回 2）。
 * @retval 无
 */
static u8 g_yx_addr = 0;   /* 0=0x8A 应答，1=0x88 应答，2=均无应答 */

/* 最近一次有效温湿度缓存（读数失败时保留上次值，界面始终有数可显示） */
static int g_temp_cache = 260;   /* 默认 26.0°C（传感器未接/读失败时） */
static int g_humi_cache = 600;   /* 默认 60.0%RH */
static u8  g_first_ok   = 0;     /* 是否已成功读到过一次（用于首条成功日志） */

void YX8320B_ReleaseBus(void)
{
  GPIO_DirectionConfig(YX_SCL_GPIO, YX_SCL_PIN, GPIO_DIR_IN);
  GPIO_DirectionConfig(YX_SDA_GPIO, YX_SDA_PIN, GPIO_DIR_IN);
  GPIO_PullResistorConfig(YX_SCL_GPIO, YX_SCL_PIN, GPIO_PR_DISABLE);
  GPIO_PullResistorConfig(YX_SDA_GPIO, YX_SDA_PIN, GPIO_PR_DISABLE);
}

void YX8320B_Init(void)
{
  CKCU_PeripClockConfig_TypeDef CKCUClock = {{0}};
  CKCUClock.Bit.PB = 1;                     /* 使能 GPIOB 时钟 */
  CKCU_PeripClockConfig(CKCUClock, ENABLE);

  /* SCL：推挽输出，初始高 */
  GPIO_DirectionConfig(YX_SCL_GPIO, YX_SCL_PIN, GPIO_DIR_OUT);
  GPIO_PullResistorConfig(YX_SCL_GPIO, YX_SCL_PIN, GPIO_PR_UP);
  YX_SCL_HIGH();

  /* SDA：双向（软件 I2C）。
     注意：HT32 读 GPIO 输入需先 GPIO_InputConfig() 使能数字输入(INER)，
     否则 GPIO_ReadInBit() 读 DINR 恒为 0——这正是之前读到全 0 的根因。
     这里把 SDA 配成输入+输入使能+上拉；输出时由 YX_SDA_OUT() 切方向。 */
  GPIO_DirectionConfig(YX_SDA_GPIO, YX_SDA_PIN, GPIO_DIR_IN);
  GPIO_InputConfig(YX_SDA_GPIO, YX_SDA_PIN, ENABLE);   /* 使能数字输入(INER) */
  GPIO_PullResistorConfig(YX_SDA_GPIO, YX_SDA_PIN, GPIO_PR_UP);

  YX_DelayMs(10);                           /* 等待传感器上电就绪（<=3ms，留余量） */

  /* ACK 探测：0x8A(用户验证) 优先，0x88 备选 */
  g_yx_addr = 2;
  if (YX_ProbeAck(0x8Au))       g_yx_addr = 0;
  else if (YX_ProbeAck(0x88u))  g_yx_addr = 1;
}

/* 返回确认的地址索引：0=0x8A 应答，1=0x88 应答，2=均无应答（硬件问题） */
u8 YX8320B_GetAddr(void)
{
  return g_yx_addr;
}

static u8 yx_start_measurement(u8 address)
{
  u8 error = 0;
  YX_I2C_Start();
  if (YX_I2C_WriteByte(address) != 0) error = 1;
  else if (YX_I2C_WriteByte(YX_CMD_MSB) != 0 || YX_I2C_WriteByte(YX_CMD_LSB) != 0) error = 5;
  YX_I2C_Stop();
  return error;
}

static u8 yx_read_measurement(u8 address, int *temp, int *humi)
{
  u8 buf[6];
  YX_I2C_Start();
  if (YX_I2C_WriteByte(YX_ADDR_R(address)) != 0)
  {
    YX_I2C_Stop();
    return 2;
  }
  for (u8 i = 0; i < 6; ++i) buf[i] = YX_I2C_ReadByte(i < 5);
  YX_I2C_Stop();

  if (YX_CRC8(&buf[0], 2) != buf[2]) return 3;
  if (YX_CRC8(&buf[3], 2) != buf[5]) return 4;

  const u32 traw = ((u32)buf[0] << 8) | buf[1];
  const u32 hraw = ((u32)buf[3] << 8) | buf[4];
  const float tc = -45.0f + 175.0f * (float)traw / 65535.0f;
  const float rh = 100.0f * (float)hraw / 65535.0f;
  *temp = (int)(tc >= 0.0f ? tc * 10.0f + 0.5f : tc * 10.0f - 0.5f);
  *humi = (int)(rh * 10.0f + 0.5f);
  return 0;
}

/* RTC 每秒预约一次。测量转换期间总线空闲，主循环继续处理按键和显示。 */
static u8 attempts_left;
static u8 measurement_pending;
static u32 sample_due_ms;
static u8 last_sample_error;

void YX8320B_StartSample(void)
{
  if (attempts_left) return;
  attempts_left = 3;
  sample_due_ms = (u32)bftm0_ct;
}

void YX8320B_Task(void)
{
  if (!attempts_left || (u32)((u32)bftm0_ct - sample_due_ms) >= 0x80000000u) return;

  static const u8 addr_w_list[] = YX_ADDR_W_LIST;
  /* 未找到地址时按优先、备选、优先的顺序重试。读阶段复用本次写入地址。 */
  const u8 index = g_yx_addr < 2u ? g_yx_addr : (attempts_left == 2u);
  const u8 address = addr_w_list[index];
  int t, h;
  u8 error;
  if (!measurement_pending)
  {
    error = yx_start_measurement(address);
    if (!error)
    {
      measurement_pending = 1;
      sample_due_ms = (u32)bftm0_ct + YX_T_MEAS_MS;
      return;
    }
  }
  else
  {
    measurement_pending = 0;
    error = yx_read_measurement(address, &t, &h);
    if (!error)
    {
      attempts_left = 0;
      g_yx_addr = index;
      g_temp_cache = t;
      g_humi_cache = h;
      if (!g_first_ok || last_sample_error)
      {
        g_first_ok = 1;
        printf("[YX8320B] OK: T=%d.%d C, H=%d.%d %%RH\r\n", t / 10, t % 10, h / 10, h % 10);
      }
      last_sample_error = 0;
      return;
    }
  }

  --attempts_left;
  sample_due_ms = (u32)bftm0_ct + 2u;
  if (!attempts_left && last_sample_error != error)
  {
    last_sample_error = error;
    printf("[YX8320B] read fail(err=%u), keep last\r\n", (unsigned)error);
  }
}

int YX8320B_GetTemp(void) { return g_temp_cache; }
int YX8320B_GetHumi(void) { return g_humi_cache; }
