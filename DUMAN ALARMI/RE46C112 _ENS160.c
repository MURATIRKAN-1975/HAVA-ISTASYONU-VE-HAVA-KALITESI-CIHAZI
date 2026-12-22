//  MURAT IRKAN 2026-12 HF-2A
#include <18F452.h>
#device ADC=10
#fuses  NOWDT, NOPROTECT, NOLVP, NODEBUG, NOBROWNOUT
#use delay(clock=8000000)
#use i2c(Master, sda=PIN_B0, scl=PIN_B1, FAST=100000)

// 0: 16x2 Karakter LCD kullan, 1: ST7735 128x160 TFT kullan
#define USE_ST7735         0

#if !USE_ST7735
   #include <lcd.c>
#endif

// ENS160 I2C (0x53: ADDR=HIGH, 0x52: ADDR=LOW) ve kayıt adresleri
#define ENS160_ADDR        0x53
#define REG_OPMODE         0x10
#define REG_STATUS         0x20
#define REG_DATA_AQI       0x21
#define REG_DATA_TVOC      0x22
#define REG_DATA_ECO2      0x24

// RE46C112 ve alarm pinleri
#define RE46_SELECT        PIN_C0
#define ALARM_OUT          PIN_C1
#define RESET_BTN_PIN      PIN_B5

// 10-bit ADC (0..1023) duman eşikleri ve onay sayıları
#define SMOKE_ON_ADC       620
#define SMOKE_OFF_ADC      560
#define ALARM_CONFIRM_CNT  3
#define CLEAR_CONFIRM_CNT  3
#define LATCH_ALARM_MODE   0        // 0: otomatik sönme, 1: RESET_BTN_PIN ile sıfırlama

#if USE_ST7735
   #define TFT_CS     PIN_C2
   #define TFT_DC     PIN_C6
   #define TFT_RST    PIN_B2
   #define TFT_SCK    PIN_B3
   #define TFT_SDA    PIN_B4

   #define COLOR_BLACK  0x0000
   #define COLOR_WHITE  0xFFFF
   #define COLOR_GREEN  0x07E0
   #define COLOR_YELLOW 0xFFE0
   #define COLOR_RED    0xF800
   #define COLOR_CYAN   0x07FF
#endif

int1 alarm_aktif = 0;

// --- ENS160 I2C Fonksiyonlari ---
void ens160_write_reg(int8 reg, int8 val) {
   i2c_start();
   i2c_write((ENS160_ADDR << 1) | 0);
   i2c_write(reg);
   i2c_write(val);
   i2c_stop();
}

int8 ens160_read_byte(int8 reg) {
   int8 d;
   i2c_start();
   i2c_write((ENS160_ADDR << 1) | 0);
   i2c_write(reg);
   i2c_start();
   i2c_write((ENS160_ADDR << 1) | 1);
   d = i2c_read(0);
   i2c_stop();
   return d;
}

int16 ens160_read_u16(int8 reg_lsb) {
   int8 lsb, msb;
   i2c_start();
   i2c_write((ENS160_ADDR << 1) | 0);
   i2c_write(reg_lsb);
   i2c_start();
   i2c_write((ENS160_ADDR << 1) | 1);
   lsb = i2c_read(1);
   msb = i2c_read(0);
   i2c_stop();
   return ((int16)msb << 8) | lsb;
}

// --- RE46C112 ADC ve Alarm Fonksiyonlari ---
int16 read_re46c112_adc(void) {
   int32 sum = 0;
   int8 i;

   output_high(RE46_SELECT);
   delay_ms(5);
   set_adc_channel(0);       // AN0
   delay_us(60);

   for(i = 0; i < 16; i++) {
      sum += read_adc();
      delay_ms(2);
   }

   output_low(RE46_SELECT);
   return (int16)(sum / 16);
}

void update_smoke_alarm(int16 smoke_adc) {
   static int8 on_sayaci = 0;
   static int8 off_sayaci = 0;

#if LATCH_ALARM_MODE
   if(alarm_aktif && (input(RESET_BTN_PIN) == 0)) {
      delay_ms(25);
      if(input(RESET_BTN_PIN) == 0) {
         alarm_aktif = 0;
         on_sayaci = 0;
         off_sayaci = 0;
      }
   }
#endif

   if(!alarm_aktif) {
      if(smoke_adc >= SMOKE_ON_ADC) {
         if(on_sayaci < 255) on_sayaci++;
         off_sayaci = 0;
         if(on_sayaci >= ALARM_CONFIRM_CNT) {
            alarm_aktif = 1;
            on_sayaci = 0;
         }
      } else {
         on_sayaci = 0;
      }
   } else {
#if !LATCH_ALARM_MODE
      if(smoke_adc <= SMOKE_OFF_ADC) {
         if(off_sayaci < 255) off_sayaci++;
         on_sayaci = 0;
         if(off_sayaci >= CLEAR_CONFIRM_CNT) {
            alarm_aktif = 0;
            off_sayaci = 0;
         }
      } else {
         off_sayaci = 0;
      }
#endif
   }

   if(alarm_aktif) output_high(ALARM_OUT);
   else            output_low(ALARM_OUT);
}

#if USE_ST7735
// --- ST7735 TFT Fonksiyonlari ---
static void tft_spi_write(int8 b) {
   int8 i;
   output_low(TFT_SCK);
   for(i = 0; i < 8; i++) {
      if((b & 0x80) != 0) output_high(TFT_SDA);
      else                output_low(TFT_SDA);
      output_high(TFT_SCK);
      delay_cycles(1);
      output_low(TFT_SCK);
      b <<= 1;
   }
}

static void tft_cmd(int8 c) {
   output_low(TFT_CS);
   output_low(TFT_DC);
   tft_spi_write(c);
   output_high(TFT_CS);
}

static void tft_data(int8 d) {
   output_low(TFT_CS);
   output_high(TFT_DC);
   tft_spi_write(d);
   output_high(TFT_CS);
}

static void tft_data16(int16 d16) {
   tft_data((int8)(d16 >> 8));
   tft_data((int8)(d16 & 0xFF));
}

static void tft_set_addr(int8 x0, int8 y0, int8 x1, int8 y1) {
   tft_cmd(0x2A);
   tft_data16((int16)x0);
   tft_data16((int16)x1);
   tft_cmd(0x2B);
   tft_data16((int16)y0);
   tft_data16((int16)y1);
   tft_cmd(0x2C);
}

void tft_fill_rect(int8 x, int8 y, int8 w, int8 h, int16 color) {
   int16 total, i;
   if(x >= 128 || y >= 160) return;
   if((int16)x + w > 128) w = 128 - x;
   if((int16)y + h > 160) h = 160 - y;
   tft_set_addr(x, y, x + w - 1, y + h - 1);
   total = (int16)w * h;
   output_low(TFT_CS);
   output_high(TFT_DC);
   for(i = 0; i < total; i++) {
      tft_spi_write((int8)(color >> 8));
      tft_spi_write((int8)(color & 0xFF));
   }
   output_high(TFT_CS);
}

void tft_init(void) {
   output_high(TFT_CS);
   output_high(TFT_SCK);
   output_low(TFT_RST);
   delay_ms(20);
   output_high(TFT_RST);
   delay_ms(120);

   tft_cmd(0x11);
   delay_ms(120);
   tft_cmd(0x3A);
   tft_data(0x05);
   tft_cmd(0x36);
   tft_data(0x00);
   tft_cmd(0x29);
   delay_ms(20);
   tft_fill_rect(0, 0, 128, 160, COLOR_BLACK);
}

static int8 get_font5x7_col(char ch, int8 col) {
   if(ch >= '0' && ch <= '9') {
      const int8 digits[10][5] = {
         {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
         {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
         {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
         {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
         {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}
      };
      return digits[ch - '0'][col];
   }
   switch(ch) {
      case 'A': { const int8 g[5]={0x7E,0x11,0x11,0x11,0x7E}; return g[col]; }
      case 'C': { const int8 g[5]={0x3E,0x41,0x41,0x41,0x22}; return g[col]; }
      case 'E': { const int8 g[5]={0x7F,0x49,0x49,0x49,0x41}; return g[col]; }
      case 'K': { const int8 g[5]={0x7F,0x08,0x14,0x22,0x41}; return g[col]; }
      case 'L': { const int8 g[5]={0x7F,0x40,0x40,0x40,0x40}; return g[col]; }
      case 'M': { const int8 g[5]={0x7F,0x02,0x0C,0x02,0x7F}; return g[col]; }
      case 'O': { const int8 g[5]={0x3E,0x41,0x41,0x41,0x3E}; return g[col]; }
      case 'P': { const int8 g[5]={0x7F,0x09,0x09,0x09,0x06}; return g[col]; }
      case 'Q': { const int8 g[5]={0x3E,0x41,0x51,0x21,0x5E}; return g[col]; }
      case 'R': { const int8 g[5]={0x7F,0x09,0x19,0x29,0x46}; return g[col]; }
      case 'S': { const int8 g[5]={0x46,0x49,0x49,0x49,0x31}; return g[col]; }
      case 'T': { const int8 g[5]={0x01,0x01,0x7F,0x01,0x01}; return g[col]; }
      case 'V': { const int8 g[5]={0x1F,0x20,0x40,0x20,0x1F}; return g[col]; }
      case ':': { const int8 g[5]={0x00,0x36,0x36,0x00,0x00}; return g[col]; }
      default:  { const int8 g[5]={0x00,0x00,0x00,0x00,0x00}; return g[col]; }
   }
}

void tft_draw_char(int8 x, int8 y, char ch, int16 fg, int16 bg, int8 scale) {
   int8 c, r, bits;
   for(c = 0; c < 5; c++) {
      bits = get_font5x7_col(ch, c);
      for(r = 0; r < 7; r++) {
         tft_fill_rect(x + c * scale, y + r * scale, scale, scale,
                       ((bits >> r) & 0x01) ? fg : bg);
      }
   }
   tft_fill_rect(x + 5 * scale, y, scale, 7 * scale, bg);
}

void tft_draw_text(int8 x, int8 y, char *str, int16 fg, int16 bg, int8 scale) {
   int8 cur_x = x;
   while(*str != '\0') {
      tft_draw_char(cur_x, y, *str, fg, bg, scale);
      cur_x += (6 * scale);
      str++;
   }
}

void st7735_ekran_yazdir(int8 aqi, int16 tvoc, int16 eco2, int16 smoke_adc) {
   char buf[24];
   int16 aqi_renk = COLOR_GREEN;

   if(aqi >= 4) aqi_renk = COLOR_RED;
   else if(aqi == 3) aqi_renk = COLOR_YELLOW;

   tft_draw_text(6, 8,  "ENS160+RE46C112", COLOR_CYAN, COLOR_BLACK, 1);

   sprintf(buf, "AQI:%u", aqi);
   tft_draw_text(6, 26, buf, aqi_renk, COLOR_BLACK, 2);

   sprintf(buf, "TVOC:%Luppb", tvoc);
   tft_draw_text(6, 52, buf, COLOR_WHITE, COLOR_BLACK, 1);

   sprintf(buf, "ECO2:%LUPPM", eco2);
   tft_draw_text(6, 68, buf, COLOR_WHITE, COLOR_BLACK, 1);

   sprintf(buf, "SMK ADC:%04Lu", smoke_adc);
   tft_draw_text(6, 92, buf, COLOR_YELLOW, COLOR_BLACK, 1);

   if(alarm_aktif) {
      tft_draw_text(6, 116, "ALARM!", COLOR_WHITE, COLOR_RED, 2);
   } else {
      tft_draw_text(6, 116, "NORMAL", COLOR_GREEN, COLOR_BLACK, 2);
   }
}
#else
void lcd_ekran_yazdir(int8 aqi, int16 tvoc, int16 eco2, int16 smoke_adc) {
   printf(lcd_putc, "\fA:%u S:%04Lu %s", aqi, smoke_adc, alarm_aktif ? "ALM" : "OK ");
   lcd_gotoxy(1, 2);
   printf(lcd_putc, "V:%04Lu C:%04Lu", tvoc, eco2);
}
#endif

void main(void) {
   int8 status, aqi = 0;
   int16 tvoc = 0, eco2 = 0, smoke_adc = 0;

   setup_adc_ports(AN0);
   setup_adc(ADC_CLOCK_DIV_16);

   output_low(RE46_SELECT);
   output_low(ALARM_OUT);
   alarm_aktif = 0;

#if USE_ST7735
   tft_init();
#else
   lcd_init();
#endif

   delay_ms(50);
   ens160_write_reg(REG_OPMODE, 0x01); // IDLE
   delay_ms(10);
   ens160_write_reg(REG_OPMODE, 0x02); // Standard Gas Sensing Mode

   while(TRUE) {
      // 1. ENS160 yeni veri kontrolu ve okuma
      status = ens160_read_byte(REG_STATUS);
      if((status & 0x02) != 0) {
         aqi  = ens160_read_byte(REG_DATA_AQI);
         tvoc = ens160_read_u16(REG_DATA_TVOC);
         eco2 = ens160_read_u16(REG_DATA_ECO2);
      }

      // 2. RE46C112 VOUT ADC okuma ve alarm durum guncellemesi
      smoke_adc = read_re46c112_adc();
      update_smoke_alarm(smoke_adc);

      // 3. Secili ekranin guncellenmesi
#if USE_ST7735
      st7735_ekran_yazdir(aqi, tvoc, eco2, smoke_adc);
#else
      lcd_ekran_yazdir(aqi, tvoc, eco2, smoke_adc);
#endif

      delay_ms(1000);
   }
}
