#ifndef __SPI_LCD_H
#define __SPI_LCD_H

#include "ht32.h"
#include "bsp_pins.h"
#include "bsp_delay.h"

/* NV3031B bus. D/C low selects commands, D/C high selects parameters and pixels. */
void SPI_LCD_Init(void);
void SPI_LCD_PowerOff(void);
void SPI_LCD_Select(void);
void SPI_LCD_Deselect(void);
void SPI_LCD_WriteCmd(u8 cmd);
void SPI_LCD_WriteData(const u8 *data, u32 length);
void SPI_LCD_WriteDataByte(u8 data);

/* Start/finish one pixel run with D/C held high. Keep the buffer until finish. */
int SPI_LCD_StartPixels(const u8 *data, u16 length);
int SPI_LCD_FinishPixels(void);

#endif
