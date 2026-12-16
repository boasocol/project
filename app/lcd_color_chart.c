#include "BFTM0.h"
#include "Display.h"

#define CHART_HALF_HEIGHT (SCREEN_H / 2u)

static u8 row_pixels[SCREEN_W * 2u] __attribute__((aligned(4)));
static const u16 primaries[] = {
  0x0000, 0xFFFF, 0xF800, 0x07E0, 0x001F, 0x07FF, 0xF81F, 0xFFE0,
};
static const u16 reference_colors[] = {
  0x2104, 0x630C, 0xC618, 0xF77C, 0xFEDD, 0xFCCF, 0x8410, 0x6D35,
};

static void enable_backlight_supply(void)
{
  CKCU_PeripClockConfig_TypeDef clock = {{0}};
  clock.Bit.AFIO = clock.Bit.PB = 1;
  CKCU_PeripClockConfig(clock, ENABLE);
  AFIO_GPxConfig(GPIO_PB, VOICE_PWR_PIN, AFIO_FUN_GPIO);
  GPIO_SetOutBits(VOICE_PWR_GPIO, VOICE_PWR_PIN);
  GPIO_DirectionConfig(VOICE_PWR_GPIO, VOICE_PWR_PIN, GPIO_DIR_OUT);
}

static u16 patch_color(unsigned x, unsigned y)
{
  if (y < 2u || y >= 118u || (y >= 45u && y < 48u) || (y >= 85u && y < 88u))
    return WHITE;

  if (y < 45u)
  {
    const unsigned gray = (x / 20u) * 17u;
    return (u16)(((gray >> 3) << 11) | ((gray >> 2) << 5) | (gray >> 3));
  }

  return y < 85u ? primaries[x / 40u] : reference_colors[x / 40u];
}

static int paint_half(unsigned first_y, int dma)
{
  const u8 rows[] = {0, 0, HI8(SCREEN_W - 1), LO8(SCREEN_W - 1)};
  SPI_LCD_Select();
  SPI_LCD_WriteCmd(LCD_CMD_RASET);
  SPI_LCD_WriteData(rows, sizeof(rows));
  for (unsigned y = 0; y < CHART_HALF_HEIGHT; ++y)
  {
    for (unsigned x = 0; x < SCREEN_W; ++x)
    {
      const u16 color = patch_color(x, y);
      row_pixels[x * 2u] = HI8(color);
      row_pixels[x * 2u + 1u] = LO8(color);
    }
    const u8 col = (u8)(SCREEN_H - 1u - first_y - y);
    const u8 columns[] = {0, col, 0, col};
    SPI_LCD_WriteCmd(LCD_CMD_CASET);
    SPI_LCD_WriteData(columns, sizeof(columns));
    SPI_LCD_WriteCmd(LCD_CMD_RAMWR);
    if (dma)
    {
      if (!SPI_LCD_StartPixels(row_pixels, sizeof(row_pixels)) || !SPI_LCD_FinishPixels())
      {
        SPI_LCD_Deselect();
        return 0;
      }
    }
    else SPI_LCD_WriteData(row_pixels, sizeof(row_pixels));
  }
  SPI_LCD_Deselect();
  return 1;
}

void LCD_ColorChart_Run(void)
{
  BFTM0_Configuration();
  enable_backlight_supply();
  Display_Init();
  const int dma_ok = paint_half(0, 1);

  /* The top half uses production 24 MHz PDMA. The bottom uses 12 MHz polling. */
  SPI_Cmd(SPI_LCD_SPI, DISABLE);
  SPI_LCD_SPI->CPR = 1u;
  SPI_Cmd(SPI_LCD_SPI, ENABLE);
  (void)paint_half(CHART_HALF_HEIGHT, 0);
  if (!dma_ok) Display_FillRect(0, 0, 12, 12, 0xF800u);

  Display_on();
  Display_SetBacklight(1);
  for (;;)
    __WFI();
}
