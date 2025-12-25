#define F_CPU 8000000UL                 // MCU clock frequency (8 MHz)
#include <stdio.h>                      // sprintf()
#include <avr/io.h>                     // AVR register definitions
#include <util/delay.h>                 // _delay_ms()
#include "i2c_lcd.h"                    // I2C LCD library (external)
#include <stdlib.h>                     // utoa()

// NOTE: You use strlen() later, so normally you'd also include:
// #include <string.h>

#define LCD_PAGE_PIN  3                 // PD3 input pin used to switch LCD pages
#define BAUD 9600UL                     // UART baud rate
#define UBRR_VAL ((F_CPU/(16UL*BAUD))-1)// UBRR value for async normal mode

// ---------------------------------------------------
// Initialize UART transmitter (TX only) for debug printing
void initUART() {
    UBRRH = (uint8_t)(UBRR_VAL >> 8);   // High byte of baud setting
    UBRRL = (uint8_t)UBRR_VAL;          // Low byte of baud setting

    UCSRB = (1<<TXEN);                  // Enable UART transmitter
    UCSRC = (1<<URSEL) | (1<<UCSZ1) | (1<<UCSZ0); // Select UCSRC + 8-bit data, 1 stop, no parity (8N1)
}

//---------------------------------------------------
// Send a single character through UART (blocking until buffer ready)
void sendByte(char x) {
    while ((UCSRA & 0x20) == 0);        // Wait until UDRE (data register empty) is set
    UDR = x;                             // Put byte into UART data register
}

// Send a null-terminated string over UART (uses sendByte)
void sendString(const char *s) {
    unsigned char i = 0;
    while (s[i] != '\0') {
        sendByte(s[i]);
        i++;
    }
}

// --- ADC Initialization ---
// Configure ADC to use AVcc reference and prescaler /64
void ADC_init() {
    ADMUX  = (1 << REFS0);              // Reference = AVcc, input channel bits will be set later
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1); // Enable ADC, prescaler 64
}

// Read ADC value from the given channel (0..7)
uint16_t ADC_read(uint8_t channel) {
    ADMUX = (ADMUX & 0xF0) | (channel & 0x0F);  // Keep upper bits (refs), set channel
    ADCSRA |= (1 << ADSC);                       // Start conversion
    while (ADCSRA & (1 << ADSC));                // Wait until conversion completes
    return ADC;                                  // Return 10-bit ADC result
}

// --- PWM for Servo Motors ---
// Configure Timer1 to generate 50 Hz servo PWM on OC1A (PB1) and OC1B (PB2)
void PWM_init() {
    DDRB |= (1 << PB1) | (1 << PB2);     // Set PB1/PB2 as output (OC1A/OC1B)

    // Fast PWM mode 14: TOP = ICR1, clear OC1A/OC1B on compare match (non-inverting)
    TCCR1A = (1 << COM1A1) | (1 << COM1B1) | (1 << WGM11);
    TCCR1B = (1 << WGM13)  | (1 << WGM12)  | (1 << CS11); // Prescaler = 8

    // With prescaler 8 at 8MHz -> timer tick = 1 us
    // Servo frame period = 20 ms -> 20000 us -> TOP = 20000
    ICR1 = 20000;
}

// Set servo angle (0..180) on channel 0 (OCR1A) or 1 (OCR1B)
// Maps 0..180 deg -> 500..2500 us pulse width (typical servo range)
void Servo_set(uint8_t servo, uint8_t angle) {
    uint16_t pulse = 500 + ((uint16_t)angle * 2000UL / 180);

    if (servo == 0) {
        OCR1A = pulse;                  // Servo 1 pulse width
    } else {
        OCR1B = pulse;                  // Servo 2 pulse width
    }
}

// Clamp an integer between min and max (used to keep angles in [0..180])
int clamp(int value, int min, int max) {
    if (value < min) return min;
    else if (value > max) return max;
    else return value;
}

// Print an unsigned 16-bit value on LCD at (row,col)
// width param is passed but not actually used to pad/clear old digits yet
static void lcd_print_u16_field(uint8_t row, uint8_t col, uint16_t v, uint8_t width) {
    char buf[6];                         // 0..65535 + '\0'
    utoa(v, buf, 10);                    // Convert number to string

    // NOTE: strlen() needs <string.h> included in most toolchains
    uint8_t len = (uint8_t)strlen(buf);  // Currently unused (could be used for padding)
    (void)len;                           // Avoid unused warning if enabled

    lcd_set_cursor(row, col);            // Move cursor
    lcd_printf(buf);                     // Print value
}

// Draw the static labels for each LCD page
static void lcd_draw_page(uint8_t page) {
    if (page == 0) {
        // Page 0 shows sensor readings
        // 0123456789012345
        // S1:____ S2:____
        // S3:____ S4:____
        lcd_set_cursor(0,0); lcd_printf("S1:     S2:     ");
        lcd_set_cursor(1,0); lcd_printf("S3:     S4:     ");
    } else {
        // Page 1 shows angles and PWM pulse widths
        // Az:___ El:___
        // M1:____ M2:____
        lcd_set_cursor(0,0); lcd_printf("Az:     El:     ");
        lcd_set_cursor(1,0); lcd_printf("M1:     M2:     ");
    }
}

// Print a string at a specific LCD position (simple helper)
void lcd_print_at(uint8_t row, uint8_t col, const char *str) {
    lcd_set_cursor(row, col);
    lcd_printf(str);
}

// Movement helper functions for servo angles.
// NOTE: The condition "elevation - step > 1" is a bit odd when step can be negative.

uint8_t moveUp(uint8_t elevation, int8_t step) {
    if (elevation - step > 1) elevation -= step; // "Up" reduces elevation (depending on your mechanics)
    return elevation;
}

uint8_t moveDown(uint8_t elevation, int8_t step) {
    if (elevation - step > 1) elevation += step;
    return elevation;
}

uint8_t moveLeft(uint8_t azimuth, int8_t step) {
    if (azimuth - step > 1) azimuth -= step;
    return azimuth;
}

uint8_t moveRight(uint8_t azimuth, int8_t step) {
    if (azimuth - step > 1) azimuth += step;
    return azimuth;
}

int main(void) {
    // --- Peripherals init ---
    initUART();                          // UART TX for debug
    ADC_init();                          // ADC for LDR sensors
    PWM_init();                          // Timer1 servo PWM
    lcd_init();                          // I2C LCD init
    _delay_ms(50);

    // Port D config (your code sets whole DDRD to 1 = only PD0 output)
    // DDRD = 1   => PD0 output, PD1..PD7 input
    // PORTD = 9  => sets PD0 and PD3 pull-up/high (0b00001001)
    DDRD  = 1;
    PORTD = 9;

    char buf[64];                        // UART print buffer

    // --- Control parameters ---
    uint8_t thres = 50;                  // Error threshold (dead-zone) for tracking
    int8_t  motorStep = 1;               // Step size per update (degrees)
    uint8_t azimuth = 90;                // Start at center
    uint8_t elevation = 90;              // Start at center
    int8_t  azimuth_state = 1;           // Not really used (you set it then comment PORTD line)

   
    //  sensor values
    uint16_t s1, s2, s3, s4;

    // Averaged sensor var
    uint16_t av_up, av_down, av_left, av_right;

    int16_t errUD, errLR;

    uint8_t i = 0;                       // loop counter used for update rate for lcd

    // Center servos at start
    Servo_set(0, 90);
    Servo_set(1, 90);
    _delay_ms(1000);

    while (1) {
        azimuth_state = 0;

        // --- Read 4 LDR sensors via ADC channels 0..3 ---
        s1 = ADC_read(0);
        s2 = ADC_read(1);
        s3 = ADC_read(2);
        s4 = ADC_read(3);

        // --- Compute averages for up/down/left/right ---
        // Your mapping:
        //   up    = average(s1, s2)
        //   down  = average(s3, s4)
        //   left  = average(s3, s2)
        //   right = average(s1, s4)
        av_up    = (s1 + s2) / 2;
        av_down  = (s3 + s4) / 2;
        av_left  = (s3 + s2) / 2;
        av_right = (s1 + s4) / 2;

        // --- Error signals ---
        // +errUD means bottom (down) is brighter -> move down
        // +errLR means right is brighter -> move right
        errUD = (int16_t)av_down  - (int16_t)av_up;
        errLR = (int16_t)av_right - (int16_t)av_left;

        // --- Simple bang-bang control with threshold ---
        if (errUD > thres)       elevation = moveDown(elevation, motorStep);
        else if (errUD < -thres) elevation = moveUp(elevation, motorStep);

        if (errLR > thres)       azimuth = moveRight(azimuth, motorStep);
        else if (errLR < -thres) azimuth = moveLeft(azimuth, motorStep);

        // Enforce servo angle bounds
        azimuth   = clamp(azimuth,   0, 180);
        elevation = clamp(elevation, 0, 180);

        // Apply updated angles to servos
        Servo_set(0, azimuth);
        Servo_set(1, elevation);

        // ---------- LCD PAGE HANDLING ----------
        // Note: static inside loop keeps value between iterations.
        static uint8_t lastPage = 255;

        // If PD3 is HIGH -> page 0, else page 1
        // (Because you used: (PIND & (1<<LCD_PAGE_PIN)) ? 0 : 1)
        uint8_t page = (PIND & (1 << LCD_PAGE_PIN)) ? 0 : 1;

        // Redraw labels only when page changes (reduces flicker)
        if (page != lastPage) {
            lcd_draw_page(page);
            lastPage = page;
        }

        // Update LCD/UART values only every 5 loops (slower refresh)
        if (i % 5 == 0) {

            if (page == 0) {
                // Show sensor readings on LCD
                lcd_print_u16_field(0,  3, s1, 4);   // after "S1:"
                lcd_print_u16_field(0, 11, s2, 4);   // after "S2:"
                lcd_print_u16_field(1,  3, s3, 4);
                lcd_print_u16_field(1, 11, s4, 4);
            } else {
                // Show angles and PWM pulse widths
                lcd_print_u16_field(0,  3,  azimuth,   3);
                lcd_print_u16_field(0, 11, elevation, 3);

                // OCR1A/OCR1B are pulse widths in microseconds (approx 500..2500)
                lcd_print_u16_field(1,  3,  OCR1A, 4);
                lcd_print_u16_field(1, 11,  OCR1B, 4);
            }

            // ---------- UART DEBUG OUTPUT ----------
            // Print sensors and servo info to serial monitor
            sprintf(buf, "S1 - %4u\r\n", s1); sendString(buf);
            sprintf(buf, "S2 - %4u\r\n", s2); sendString(buf);
            sprintf(buf, "S3 - %4u\r\n", s3); sendString(buf);
            sprintf(buf, "S4 - %4u\r\n", s4); sendString(buf);

            // Note: Your labels are a bit confusing:
            // "Az" prints OCR1A (pulse width), and "E1" prints OCR1B (pulse width)
            sprintf(buf, "Az - %4u\r\n", OCR1A); sendString(buf);
            sprintf(buf, "E1 - %4u\r\n", OCR1B); sendString(buf);

            // "M1/M2" prints angles
            sprintf(buf, "M1 - %4u\r\n", azimuth);   sendString(buf);
            sprintf(buf, "M2 - %4u\r\n", elevation); sendString(buf);
        }

        // Loop delay (also affects servo tracking speed)
        _delay_ms(500);
        i++;
    }

    return 0;
}
