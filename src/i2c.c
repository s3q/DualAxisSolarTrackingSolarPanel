#include "i2c.h"                 // Your header file (should include <avr/io.h> and prototypes)

#define F_SCL 100000UL           // Desired I2C clock speed (SCL) = 100 kHz (Standard Mode)
#define Prescaler 1              // TWI prescaler value (1, 4, 16, 64). Here = 1 means prescaler bits = 0
#define TWBR_val (((F_CPU / F_SCL) - 16 ) / (2 * Prescaler))
// TWBR formula from AVR datasheet (approx):
// SCL = F_CPU / (16 + 2*TWBR*Prescaler)
// -> TWBR = ((F_CPU / SCL) - 16) / (2*Prescaler)

void I2C_init(void) {
    TWSR = 0x00;                 // Set prescaler bits (TWPS1:0) to 0 => prescaler = 1
                                 // Also clears status bits (status is read-only, but writing 0 keeps TWPS=0)

    TWBR = (uint8_t)TWBR_val;    // Set bit rate register to generate the desired SCL frequency
}

void I2C_start(void) {
    // Send START condition on the I2C bus:
    // TWINT = 1 clears the interrupt flag (starts the operation)
    // TWSTA = 1 requests START condition
    // TWEN  = 1 enables the TWI (I2C) hardware
    TWCR = (1<<TWINT) | (1<<TWSTA) | (1<<TWEN);

    // Wait until START condition has been transmitted (TWINT set by hardware)
    while (!(TWCR & (1<<TWINT)));
}

void I2C_stop(void) {
    // Send STOP condition:
    // TWINT = 1 clears flag
    // TWSTO = 1 requests STOP condition
    // TWEN  = 1 enables TWI
    TWCR = (1<<TWINT) | (1<<TWSTO) | (1<<TWEN);

    // Note: Usually we don't wait for TWINT here.
    // STOP is sent and the bus is released automatically.
}

void I2C_write(uint8_t data) {
    TWDR = data;                 // Load data into TWI Data Register (byte to send)

    // Start transmission of the byte:
    // TWINT = 1 clears flag (begins action)
    // TWEN  = 1 keeps TWI enabled
    TWCR = (1<<TWINT) | (1<<TWEN);

    // Wait until byte transmitted and ACK/NACK received (TWINT set)
    while (!(TWCR & (1<<TWINT)));

    // Tip (not included here): normally you'd check TWSR status bits to confirm ACK was received.
}
