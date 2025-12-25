#ifndef I2C_LCD_H
#define I2C_LCD_H

#include <avr/io.h>

void lcd_init(void);
void lcd_clear(void);
void lcd_set_cursor(uint8_t row, uint8_t col);
void lcd_printf(const char *str);

#endif
