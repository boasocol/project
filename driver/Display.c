/************************************************************************************************************
 * @file    Display.c
 * @brief   NV3031B 显示驱动（纯驱动，P2 拆分 2026-09-03：渲染调度已迁到 app_render.c）
 * @note    Display 只调用 SPI_LCD_* 传输接口，不直接操作 SPI 寄存器；
 *          MADCTL 旋转由 lcd_map() 在绘制时换算坐标，原生竖屏 240x320 不会越界。
 *          原 Display_Update（按屏分发渲染）已迁至 app_render.c（应用层）。
 ************************************************************************************************************/
#include "Display.h"
/* 仅依赖 Display.h（→ ht32.h / spi_lcd.h / bsp_pins.h / bsp_delay.h）；不含任何应用层头文件 */

/* 软件层方向（与写入硬件的 MADCTL 解耦）：
 * 本模块 MADCTL 硬件旋转实测不生效，故用“软件坐标转置”得到 90° 横屏：
 *   lcd_map 恒为 列=逻辑y、行=逻辑x，把 320x240 的逻辑图转置写入 240x320 的 GRAM；
 *   硬件 MADCTL 保持原生 0x00，面板直接按 GRAM 显示即为横屏。
 * 若上电后画面上下/左右颠倒，按实际安装方向把 SW_MAP_MX / SW_MAP_MY 改成 0x40 / 0x80。 */
#define SW_MAP_MV  LCD_MADCTL_MV   /* 恒为 1：软件行列交换(90°) */
#define SW_MAP_MX  0x00                 /* 列镜像(可选) */
#define SW_MAP_MY  0x80                /* 行镜像(可选) */

/* ------------------------------------------------------------------ */
/**
 * @brief  逻辑坐标 -> GRAM 地址换算（软件旋转，恒按 SW_MAP_* 转置）
 * @note   转置是单调映射，矩形窗口只需对四个角取 min/max（见 Display_FillRect）。
 * @param  x,y     : [输入] 逻辑坐标（应用层 320x240 坐标系）
 * @param  col,row : [输出] GRAM 列/行地址（写入 CASET/RASET）
 * @retval 无（通过指针参数输出）
 */
void lcd_map(u16 x, u16 y, u16 *col, u16 *row)
{
  if (SW_MAP_MV)
  {
    *col = (SW_MAP_MX) ? (LCD_GRAM_WIDTH  - 1 - y) : y;
    *row = (SW_MAP_MY) ? (LCD_GRAM_HEIGHT - 1 - x) : x;
  }
  else
  {
    *col = (SW_MAP_MX) ? (LCD_GRAM_WIDTH  - 1 - x) : x;
    *row = (SW_MAP_MY) ? (LCD_GRAM_HEIGHT - 1 - y) : y;
  }
}

/* ------------------------------------------------------------------ */
/**
 * @brief  GRAM 列/行 -> 逻辑坐标（lcd_map 的逆运算，供 FB_Blit 反查像素）
 * @param  col,row : [输入] GRAM 列/行地址
 * @param  x,y     : [输出] 逻辑坐标
 * @retval 无（通过指针参数输出）
 */
void lcd_unmap(u16 col, u16 row, u16 *x, u16 *y)
{
  if (SW_MAP_MV)
  {
    *y = (SW_MAP_MX) ? (LCD_GRAM_WIDTH  - 1 - col) : col;
    *x = (SW_MAP_MY) ? (LCD_GRAM_HEIGHT - 1 - row) : row;
  }
  else
  {
    *x = (SW_MAP_MX) ? (LCD_GRAM_WIDTH  - 1 - col) : col;
    *y = (SW_MAP_MY) ? (LCD_GRAM_HEIGHT - 1 - row) : row;
  }
}

static void send_command(u8 command)
{
  SPI_LCD_Select();
  SPI_LCD_WriteCmd(command);
  SPI_LCD_Deselect();
}

static void send_register(u8 command, const u8 *data, u32 length)
{
  SPI_LCD_Select();
  SPI_LCD_WriteCmd(command);
  SPI_LCD_WriteData(data, length);
  SPI_LCD_Deselect();
}

typedef struct {
  u8 command;
  u8 length;
  u8 data[8];
} PanelRegister;

/* 来源：2.8CTC&NV3031B初始程序代码.c.txt，ZH028IA-01B 面板。 */
static const PanelRegister panel_init_registers[] = {
  {0xFD, 2, {0x06, 0x08}},
  {0x61, 2, {0x07, 0x07}},
  {0x73, 1, {0x70}},
  {0x73, 1, {0x00}},
  {0x62, 3, {0x00, 0x44, 0x40}},
  {0x63, 4, {0x41, 0x07, 0x12, 0x12}},
  {0x65, 3, {0x09, 0x10, 0x21}},
  {0x66, 3, {0x09, 0x10, 0x21}},
  {0x67, 2, {0x21, 0x40}},
  {0x68, 4, {0x90, 0x30, 0x25, 0x21}},
  {0xB1, 3, {0x0F, 0x02, 0x01}},
  {0xB4, 1, {0x01}},
  {0xB5, 4, {0x02, 0x02, 0x0A, 0x14}},
  {0xB6, 5, {0x44, 0x01, 0x9F, 0x00, 0x02}}, /* REV 已设置显示反相极性。 */
  {0xDF, 1, {0x11}},
  {0xE0, 8, {0x05, 0x05, 0x0D, 0x0E, 0x0D, 0x10, 0x13, 0x16}},
  {0xE3, 8, {0x16, 0x13, 0x10, 0x0D, 0x0E, 0x0D, 0x06, 0x06}},
  {0xE1, 2, {0x10, 0x5A}},
  {0xE4, 2, {0x5A, 0x11}},
  {0xE2, 6, {0x06, 0x06, 0x04, 0x27, 0x2B, 0x3F}},
  {0xE5, 6, {0x3F, 0x2C, 0x27, 0x04, 0x07, 0x06}},
  {0xE6, 2, {0x00, 0xFF}},
  {0xE7, 6, {0x01, 0x04, 0x03, 0x03, 0x00, 0x12}},
  {0xE8, 3, {0x00, 0x70, 0x00}},
  {0xEC, 1, {0x52}},
  {0xF1, 3, {0x01, 0x01, 0x02}},
  {0xF6, 4, {0x01, 0x30, 0x00, 0x00}},
  {0xFB, 1, {0x10}},
  {0xFD, 2, {0xFA, 0xFC}},
  {LCD_CMD_COLMOD, 1, {0x55}},
  {0x35, 1, {0x00}},
  {LCD_CMD_MADCTL, 1, {0x00}},
};

static u8 panel_first_display_on;

void Display_Init(void)
{
  SPI_LCD_Init();
  /* 本板的 LCD_RESET 接 VDD1，采用软件复位。 */
  send_command(LCD_CMD_SWRESET);
  Delay(120);
  for (u32 i = 0; i < sizeof(panel_init_registers) / sizeof(panel_init_registers[0]); ++i)
  {
    const PanelRegister *reg = &panel_init_registers[i];
    send_register(reg->command, reg->data, reg->length);
  }
  send_command(LCD_CMD_SLPOUT);
  Delay(200);
  panel_first_display_on = 1;
}

void Display_on(void)
{
  send_command(LCD_CMD_DISPON);
  if (panel_first_display_on)
  {
    Delay(20);
    panel_first_display_on = 0;
  }
}

void Display_off(void)
{
  send_command(LCD_CMD_DISPOFF);
}

void Display_SetBacklight(int enabled)
{
  GPIO_WriteOutBits(SPI_LCD_BL_GPIO, SPI_LCD_BL_PIN, enabled ? SET : RESET);
}

void Display_Suspend(void)
{
  Display_SetBacklight(0);
  Display_off();
  send_command(LCD_CMD_SLPIN);
  Delay(5);
  SPI_LCD_PowerOff();
}

//-----------------------------------------------------------------------------
/**
 * @brief  全屏填充指定颜色（开整屏窗口后连续写 240*320 个像素）
 * @param  color : RGB565 颜色值
 * @retval 无
 */
void Display_Fill_Color(u16 color)
{
  u32 i;
  u32 total = (u32)LCD_GRAM_WIDTH * LCD_GRAM_HEIGHT;

  SPI_LCD_Select();

  SPI_LCD_WriteCmd(LCD_CMD_CASET);
  {
    u8 d[4] = {0, 0, HI8(LCD_GRAM_WIDTH - 1), LO8(LCD_GRAM_WIDTH - 1)};
    SPI_LCD_WriteData(d, 4);
  }
  SPI_LCD_WriteCmd(LCD_CMD_RASET);
  {
    u8 d[4] = {0, 0, HI8(LCD_GRAM_HEIGHT - 1), LO8(LCD_GRAM_HEIGHT - 1)};
    SPI_LCD_WriteData(d, 4);
  }
  SPI_LCD_WriteCmd(LCD_CMD_RAMWR);
  for (i = 0; i < total; i++)
  {
    SPI_LCD_WriteDataByte(HI8(color));
    SPI_LCD_WriteDataByte(LO8(color));
  }

  SPI_LCD_Deselect();
}

//-----------------------------------------------------------------------------
/**
 * @brief  填充单色矩形（设计坐标，顶原点，物理正立——与 UI_Show/UI_DrawTextInk 同一约定）
 * @note   坐标映射（2026-08-28 修复）：GRAM 列 = SCREEN_H-1-y、GRAM 行 = x。
 *         历史实现用 lcd_map(MV=1, MX=0, MY=0x80) 得 col=y、row=319-x，其中 y 方向
 *         与 UI_Show 相反（不镜像 y 却镜像 x）→ chip/星期方块整体上下、左右错位
 *         （闹钟屏"最上方一排方块"根因）。现统一为设计坐标，纯色填充顺序无关。
 * @param  x,y   : 矩形左上角（设计坐标，x 0..319、y 0..239，y=0 顶）
 * @param  w,h   : 矩形宽高（像素，超出屏幕自动裁剪）
 * @param  color : RGB565 填充色
 * @retval 无
 */
void Display_FillRect(u16 x, u16 y, u16 w, u16 h, u16 color)
{
  if (x >= SCREEN_W || y >= SCREEN_H) return;
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (y + h > SCREEN_H) h = SCREEN_H - y;
  if (w == 0 || h == 0) return;

  /* 设计坐标 -> GRAM：col = 239-y（垂直镜像：设计顶 y=0 -> GRAM 列 239 -> 物理顶），
   * row = x（0..319 直映射）。单调映射，直接取角值即可。 */
  u16 col0 = (u16)((SCREEN_H - 1) - (y + h - 1));   /* 矩形底边 -> 最小 GRAM 列 */
  u16 col1 = (u16)((SCREEN_H - 1) - y);             /* 矩形顶边 -> 最大 GRAM 列 */
  u16 row0 = x;
  u16 row1 = (u16)(x + w - 1);

  u32 n = (u32)w * h;
  u32 i;

  SPI_LCD_Select();
  SPI_LCD_WriteCmd(LCD_CMD_CASET);
  {
    u8 d[4] = {HI8(col0), LO8(col0), HI8(col1), LO8(col1)};
    SPI_LCD_WriteData(d, 4);
  }
  SPI_LCD_WriteCmd(LCD_CMD_RASET);
  {
    u8 d[4] = {HI8(row0), LO8(row0), HI8(row1), LO8(row1)};
    SPI_LCD_WriteData(d, 4);
  }
  SPI_LCD_WriteCmd(LCD_CMD_RAMWR);
  for (i = 0; i < n; i++)
  {
    SPI_LCD_WriteDataByte(HI8(color));
    SPI_LCD_WriteDataByte(LO8(color));
  }
  SPI_LCD_Deselect();
}

//-----------------------------------------------------------------------------
/**
 * @brief  画一个逻辑像素点（内部即 1x1 的 FillRect）
 * @param  x,y   : 像素坐标（逻辑坐标）
 * @param  color : RGB565 颜色值
 * @retval 无
 */
void Display_DrawPixel(u16 x, u16 y, u16 color)
{
  Display_FillRect(x, y, 1, 1, color);
}

/* ------------------------------------------------------------------ */
/* 显示刷新调度 Display_Update 已迁至 app_render.c（P2 拆分，2026-09-03）；
   本文件到此为止是纯 NV3031B 驱动。 */

/* 注意：ui/calendar/flash_read/yx8320b/screen 现在各自作为独立 .c 编译（请在 IDE 源组里
 * 单独勾选），通过对应 .h 暴露接口（见 main.c 及各调用方的 #include）。
 * 切勿再用 #include "xxx.c" 聚合——会造成 multiple definition of xxx。 */
