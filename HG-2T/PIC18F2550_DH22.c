#include <18F2550.h>
#fuses HS, NOWDT, NOPROTECT, NOLVP
#use delay(clock=20000000) // Adjust to your crystal frequency

// Custom LCD Pin Definitions (Required for 28-pin PIC18F2550)
#define LCD_ENABLE_PIN  PIN_B4
#define LCD_RS_PIN      PIN_B2
#define LCD_RW_PIN      PIN_B3
#define LCD_DATA4       PIN_B5
#define LCD_DATA5       PIN_B6
#define LCD_DATA6       PIN_B7
#define LCD_DATA7       PIN_C0
#include <lcd.c>

// DHT22 Pin Definition
#define DHT22_PIN PIN_B0

unsigned int8 dht_data[5];

// Start signal to DHT22
void dht22_start() {
   output_drive(DHT22_PIN);
   output_low(DHT22_PIN);
   delay_ms(2);           // Hold low for at least 1-2ms
   output_high(DHT22_PIN);
   delay_us(30);          // Pull high for 20-40us
   output_float(DHT22_PIN); // Switch to input mode
}

// Check sensor response
int1 dht22_check_response() {
   delay_us(40);
   if (!input(DHT22_PIN)) {
      delay_us(80);
      if (input(DHT22_PIN)) {
         delay_us(40);
         return 1; // Response OK
      }
   }
   return 0; // No response
}

// Read 1 byte (8 bits) from DHT22
unsigned int8 dht22_read_byte() {
   unsigned int8 i, byte_val = 0;
   for (i = 0; i < 8; i++) {
      while (!input(DHT22_PIN)); // Wait for pin to go HIGH
      delay_us(35);              // Wait 35us to distinguish '0' (~26us) from '1' (~70us)
      if (input(DHT22_PIN)) {
         byte_val |= (1 << (7 - i));
         while (input(DHT22_PIN)); // Wait for pin to go LOW
      }
   }
   return byte_val;
}

void main() {
   unsigned int16 raw_hum, raw_temp;
   float humidity, temperature;
   unsigned int8 checksum;

   lcd_init();
   lcd_putc("\fInitializing...");
   delay_ms(2000); // DHT22 needs 2s stabilization on power-up

   while (TRUE) {
      dht22_start();
      if (dht22_check_response()) {
         dht_data[0] = dht22_read_byte(); // Humidity High
         dht_data[1] = dht22_read_byte(); // Humidity Low
         dht_data[2] = dht22_read_byte(); // Temp High
         dht_data[3] = dht22_read_byte(); // Temp Low
         dht_data[4] = dht22_read_byte(); // Checksum

         checksum = dht_data[0] + dht_data[1] + dht_data[2] + dht_data[3];

         if (checksum == dht_data[4]) {
            raw_hum = make16(dht_data[0], dht_data[1]);
            humidity = (float)raw_hum / 10.0;

            raw_temp = make16(dht_data[2] & 0x7F, dht_data[3]);
            temperature = (float)raw_temp / 10.0;
            if (dht_data[2] & 0x80) { // Check negative temperature bit
               temperature = -temperature;
            }

            printf(lcd_putc, "\fTemp: %2.1f C", temperature);
            printf(lcd_putc, "\nHum : %2.1f %%", humidity);
         } else {
            lcd_putc("\fChecksum Error");
         }
      } else {
         lcd_putc("\fSensor Not Found");
      }

      delay_ms(2000); // Minimum 2-second sampling period for DHT22
   }
}
