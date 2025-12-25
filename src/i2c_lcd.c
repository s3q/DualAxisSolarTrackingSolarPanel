#include "i2c_lcd.h"           // LCD function prototypes (lcd_init, lcd_send_cmd, etc.)
#include "i2c.h"               // Low-level I2C (TWI) functions: I2C_init/start/write/stop
#include <util/delay.h>        // _delay_ms(), _delay_us()

// NOTE:
// our phiscal I2C LCD backpack modules use addresse 0x27.
// You MUST match this to your hardware by scanning the bus or checking the module.
#define LCD_ADDR 0x3F          // Possible: 0x20, 0x27, 0x38, 0x3F, 0x3E depending on backpack hardware

// Bit mapping for PCF8574 I/O expander pins -> LCD control lines.
// These values represent bit positions on the PCF8574 output byte.
#define LCD_BACKLIGHT 0x08     // Backlight control bit (often P3)
#define LCD_ENABLE    0x04     // Enable (E) line (often P2)
#define LCD_RW        0x02     // Read/Write line (often P1)  [not used here, we only write]
#define LCD_RS        0x01     // Register Select (RS) line (often P0)

// ------------------------------------------------------------
// Send a raw byte to the I2C LCD backpack (PCF8574).
// This writes to the expander, not directly to the LCD.
// The LCD_BACKLIGHT bit is always OR'ed to keep backlight ON.
static void lcd_write(uint8_t data) {
    I2C_start();                          // Generate I2C START condition
    I2C_write(LCD_ADDR << 1);             // Send 7-bit address + write bit (0). (Shift left by 1)
    I2C_write(data | LCD_BACKLIGHT);      // Send byte to PCF8574 outputs + keep backlight on
    I2C_stop();                           // Generate I2C STOP condition
}

// Pulse the LCD "Enable" pin to latch the current nibble into the LCD.
// LCD latches data on the falling edge of E.
// Timing delays ensure LCD sees the pulse properly.
static void lcd_pulse(uint8_t data) {
    lcd_write(data | LCD_ENABLE);         // Set E = 1 (enable high)
    _delay_us(1);                         // Short enable pulse width
    lcd_write(data & ~LCD_ENABLE);        // Set E = 0 (enable low) -> LCD latches data now
    _delay_us(50);                        // Wait for LCD to process the nibble
}

// ------------------------------------------------------------
// Send an LCD command byte in 4-bit mode.
// In 4-bit mode, we must send upper nibble first, then lower nibble.
// RS=0 for commands.
void lcd_send_cmd(uint8_t cmd) {
    uint8_t upper = cmd & 0xF0;           // Upper 4 bits of command (already aligned to high nibble)
    uint8_t lower = (cmd << 4) & 0xF0;    // Lower 4 bits shifted into high nibble position

    lcd_pulse(upper | 0x00);              // Send upper nibble with RS=0 (command)
    lcd_pulse(lower | 0x00);              // Send lower nibble with RS=0 (command)
}

// Send an LCD data byte (character) in 4-bit mode.
// RS=1 for data.
void lcd_send_data(uint8_t data) {
    uint8_t upper = data & 0xF0;          // Upper nibble
    uint8_t lower = (data << 4) & 0xF0;   // Lower nibble shifted into upper position

    lcd_pulse(upper | 0x01);              // RS=1 (data)
    lcd_pulse(lower | 0x01);              // RS=1 (data)
}

// ------------------------------------------------------------
// Initialize LCD in 4-bit mode through I2C backpack.
// Sequence is common for HD44780 initialization.
void lcd_init(void) {
    I2C_init();                           // Initialize AVR TWI hardware
    _delay_ms(40);                        // Wait for LCD power-up (LCD needs >15ms, safe to use 40ms)

    // Initialization sequence:
    // 0x33, 0x32 -> force 4-bit mode (standard init trick)
    lcd_send_cmd(0x33);                   // Initialize
    lcd_send_cmd(0x32);                   // Set to 4-bit mode

    lcd_send_cmd(0x28);                   // Function set: 4-bit, 2 lines, 5x8 font
    lcd_send_cmd(0x0C);                   // Display ON, cursor OFF, blink OFF
    lcd_send_cmd(0x06);                   // Entry mode: increment cursor, no display shift
    lcd_clear();                          // Clear display (also returns cursor home)
}

// Clear LCD display and wait for the clear command to complete.
// Clear command (0x01) is slow (~1.5-2ms).
void lcd_clear(void) {
    lcd_send_cmd(0x01);                   // Clear display command
    _delay_ms(2);                         // Wait for LCD internal clear operation
}

// Set cursor position to (row, col).
// DDRAM addresses differ by row for HD44780.
// row_offsets[] matches typical 20x4 addressing.
// For 16x2, only first two are used (0x00, 0x40).
void lcd_set_cursor(uint8_t row, uint8_t col) {
    uint8_t row_offsets[] = {0x00, 0x40, 0x14, 0x54}; // Start address of each row in DDRAM
    lcd_send_cmd(0x80 | (col + row_offsets[row]));    // 0x80 sets DDRAM address
}

// Print a null-terminated string to LCD at current cursor position.
void lcd_printf(const char *str) {
    while (*str) {                        // Loop until '\0'
        lcd_send_data(*str++);            // Send each character and advance pointer
    }
}
