#include "spi_lcd.h"
#include "ht32l5xxxx_pdma.h"

#define SPI_WAIT_LIMIT 100000u

static u8 transfer_failed;
static u32 dma_rx_sink;

static int wait_idle(void)
{
  for (u32 attempts = SPI_WAIT_LIMIT; attempts; --attempts)
    if ((SPI_LCD_SPI->SR & (SPI_FLAG_TXE | SPI_FLAG_BUSY)) == SPI_FLAG_TXE)
      return 1;
  transfer_failed = 1;
  return 0;
}

/* Non-FIFO SPI receives a byte for each byte shifted out, even on a
 * write-only display connection. Drain that byte before starting the next. */
static int send_byte(u8 value)
{
  if (SPI_LCD_SPI->SR & SPI_FLAG_RXBNE) (void)SPI_LCD_SPI->DR;
  u32 attempts = SPI_WAIT_LIMIT;
  while (!(SPI_LCD_SPI->SR & SPI_FLAG_TXBE))
    if (--attempts == 0u) return 0;

  SPI_LCD_SPI->DR = value;
  attempts = SPI_WAIT_LIMIT;
  while (!(SPI_LCD_SPI->SR & SPI_FLAG_RXBNE))
    if (--attempts == 0u) return 0;
  (void)SPI_LCD_SPI->DR;
  return 1;
}

void SPI_LCD_Select(void)
{
  transfer_failed = 0;
  SPI_SoftwareSELCmd(SPI_LCD_SPI, SPI_SEL_ACTIVE);
}

void SPI_LCD_Deselect(void)
{
  (void)wait_idle();
  SPI_SoftwareSELCmd(SPI_LCD_SPI, SPI_SEL_INACTIVE);
}

void SPI_LCD_WriteCmd(u8 cmd)
{
  if (transfer_failed || !wait_idle()) return;
  GPIO_ClearOutBits(SPI_LCD_DC_GPIO, SPI_LCD_DC_PIN);
  transfer_failed = !send_byte(cmd);
}

void SPI_LCD_WriteData(const u8 *data, u32 length)
{
  if (length == 0u || transfer_failed || !wait_idle()) return;
  GPIO_SetOutBits(SPI_LCD_DC_GPIO, SPI_LCD_DC_PIN);
  while (length--)
  {
    if (send_byte(*data++)) continue;
    transfer_failed = 1;
    return;
  }
}

void SPI_LCD_WriteDataByte(u8 data)
{
  SPI_LCD_WriteData(&data, 1u);
}

int SPI_LCD_StartPixels(const u8 *data, u16 length)
{
  if (length == 0u || transfer_failed || !wait_idle()) return 0;

  GPIO_SetOutBits(SPI_LCD_DC_GPIO, SPI_LCD_DC_PIN);
  PDMA_ClearFlag(PDMA_SPI0_RX, PDMA_FLAG_TE);
  PDMA_ClearFlag(PDMA_SPI0_TX, PDMA_FLAG_TE);
  PDMA_SrcAddrConfig(PDMA_SPI0_TX, (u32)data);
  PDMA_TranSizeConfig(PDMA_SPI0_TX, length, 1u);
  PDMA_TranSizeConfig(PDMA_SPI0_RX, length, 1u);
  SPI_PDMACmd(SPI_LCD_SPI, SPI_PDMAREQ_TX | SPI_PDMAREQ_RX, ENABLE);
  PDMA_EnaCmd(PDMA_SPI0_RX, ENABLE);
  PDMA_EnaCmd(PDMA_SPI0_TX, ENABLE);
  return 1;
}

int SPI_LCD_FinishPixels(void)
{
  u32 attempts = SPI_WAIT_LIMIT;
  while (attempts && (PDMA_GetRemainBlkCnt(PDMA_SPI0_TX) ||
                      PDMA_GetRemainBlkCnt(PDMA_SPI0_RX)))
    --attempts;

  SPI_PDMACmd(SPI_LCD_SPI, SPI_PDMAREQ_TX | SPI_PDMAREQ_RX, DISABLE);
  PDMA_EnaCmd(PDMA_SPI0_TX, DISABLE);
  PDMA_EnaCmd(PDMA_SPI0_RX, DISABLE);

  /* TX completion alone only tells us the last byte reached the SPI data register. */
  const int idle = wait_idle();
  const int ok = attempts && idle && !(SPI_LCD_SPI->SR & SPI_FLAG_RO) &&
    !PDMA_GetFlagStatus(PDMA_SPI0_TX, PDMA_FLAG_TE) &&
    !PDMA_GetFlagStatus(PDMA_SPI0_RX, PDMA_FLAG_TE);
  if (!ok)
  {
    if (SPI_LCD_SPI->SR & SPI_FLAG_RXBNE) (void)SPI_LCD_SPI->DR;
    SPI_ClearFlag(SPI_LCD_SPI, SPI_FLAG_RO);
    transfer_failed = 1;
  }
  return ok;
}

static void init_pixel_dma(void)
{
  PDMACH_InitTypeDef tx = {
    .PDMACH_SrcAddr = (u32)&dma_rx_sink,
    .PDMACH_DstAddr = (u32)&SPI_LCD_SPI->DR,
    .PDMACH_BlkCnt = 1u,
    .PDMACH_BlkLen = 1u,
    .PDMACH_DataSize = WIDTH_8BIT,
    .PDMACH_Priority = H_PRIO,
    .PDMACH_AdrMod = SRC_ADR_LIN_INC | DST_ADR_FIX,
  };
  PDMACH_InitTypeDef rx = {
    .PDMACH_SrcAddr = (u32)&SPI_LCD_SPI->DR,
    .PDMACH_DstAddr = (u32)&dma_rx_sink,
    .PDMACH_BlkCnt = 1u,
    .PDMACH_BlkLen = 1u,
    .PDMACH_DataSize = WIDTH_8BIT,
    .PDMACH_Priority = VH_PRIO,
    .PDMACH_AdrMod = SRC_ADR_FIX | DST_ADR_FIX,
  };
  /* Prioritize draining RX so non-FIFO SPI cannot overrun while the CPU reads Flash. */
  PDMA_Config(PDMA_SPI0_TX, &tx);
  PDMA_Config(PDMA_SPI0_RX, &rx);
}

void SPI_LCD_Init(void)
{
  CKCU_PeripClockConfig_TypeDef clocks = {{0}};
  clocks.Bit.SPI0 = clocks.Bit.AFIO = clocks.Bit.PA = clocks.Bit.PB = 1;
  clocks.Bit.PDMA = 1;
  CKCU_PeripClockConfig(clocks, ENABLE);

  AFIO_GPxConfig(GPIO_PA, SPI_LCD_BL_PIN, AFIO_FUN_GPIO);
  AFIO_GPxConfig(GPIO_PB, SPI_LCD_POWER_PIN, AFIO_FUN_GPIO);
  AFIO_GPxConfig(GPIO_PB, SPI_LCD_DC_PIN, AFIO_FUN_GPIO);
  GPIO_ClearOutBits(SPI_LCD_BL_GPIO, SPI_LCD_BL_PIN);
  GPIO_DirectionConfig(SPI_LCD_BL_GPIO, SPI_LCD_BL_PIN, GPIO_DIR_OUT);

  /* The panel and sensor share VDD1. Keep the bus high-impedance until the rail is up. */
  GPIO_SetOutBits(SPI_LCD_POWER_GPIO, SPI_LCD_POWER_PIN);
  GPIO_DirectionConfig(SPI_LCD_POWER_GPIO, SPI_LCD_POWER_PIN, GPIO_DIR_OUT);
  GPIO_ClearOutBits(SPI_LCD_POWER_GPIO, SPI_LCD_POWER_PIN);
  Delay(10);

  GPIO_ClearOutBits(SPI_LCD_DC_GPIO, SPI_LCD_DC_PIN);
  GPIO_DirectionConfig(SPI_LCD_DC_GPIO, SPI_LCD_DC_PIN, GPIO_DIR_OUT);

  SPI_Cmd(SPI_LCD_SPI, DISABLE);
  SPI_InitTypeDef settings = {
    .SPI_Mode = SPI_MASTER,
    .SPI_FIFO = SPI_FIFO_DISABLE,
    .SPI_DataLength = SPI_DATALENGTH_8,
    .SPI_SELMode = SPI_SEL_SOFTWARE,
    .SPI_SELPolarity = SPI_SELPOLARITY_LOW,
    .SPI_CPOL = SPI_CPOL_LOW,
    .SPI_CPHA = SPI_CPHA_FIRST,
    .SPI_FirstBit = SPI_FIRSTBIT_MSB,
    .SPI_ClockPrescaler = SystemCoreClock / SPI_LCD_SPI_BAUD,
  };
  SPI_Init(SPI_LCD_SPI, &settings);
  init_pixel_dma();
  SPI_SELOutputCmd(SPI_LCD_SPI, ENABLE);
  SPI_SoftwareSELCmd(SPI_LCD_SPI, SPI_SEL_INACTIVE);
  SPI_Cmd(SPI_LCD_SPI, ENABLE);
  AFIO_GPxConfig(GPIO_PA, SPI_LCD_SCK_PIN, AFIO_FUN_SPI);
  AFIO_GPxConfig(GPIO_PA, SPI_LCD_MOSI_PIN, AFIO_FUN_SPI);
  AFIO_GPxConfig(GPIO_PB, SPI_LCD_CS_PIN, AFIO_FUN_SPI);
}

void SPI_LCD_PowerOff(void)
{
  (void)wait_idle();
  SPI_Cmd(SPI_LCD_SPI, DISABLE);
  /* Release every signal wired into the unpowered display. */
  GPIO_DirectionConfig(HT_GPIOA, SPI_LCD_SCK_PIN | SPI_LCD_MOSI_PIN, GPIO_DIR_IN);
  GPIO_DirectionConfig(HT_GPIOB, SPI_LCD_CS_PIN | SPI_LCD_DC_PIN, GPIO_DIR_IN);
  GPIO_PullResistorConfig(HT_GPIOA, SPI_LCD_SCK_PIN | SPI_LCD_MOSI_PIN, GPIO_PR_DISABLE);
  GPIO_PullResistorConfig(HT_GPIOB, SPI_LCD_CS_PIN | SPI_LCD_DC_PIN, GPIO_PR_DISABLE);
  AFIO_GPxConfig(GPIO_PA, SPI_LCD_SCK_PIN, AFIO_FUN_GPIO);
  AFIO_GPxConfig(GPIO_PA, SPI_LCD_MOSI_PIN, AFIO_FUN_GPIO);
  AFIO_GPxConfig(GPIO_PB, SPI_LCD_CS_PIN, AFIO_FUN_GPIO);
  AFIO_GPxConfig(GPIO_PB, SPI_LCD_DC_PIN, AFIO_FUN_GPIO);
  GPIO_SetOutBits(SPI_LCD_POWER_GPIO, SPI_LCD_POWER_PIN);
}
