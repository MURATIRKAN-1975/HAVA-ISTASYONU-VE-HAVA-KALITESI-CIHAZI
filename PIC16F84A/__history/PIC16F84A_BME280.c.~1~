#include <16F84A.h>
#FUSES XT, NOWDT, NOPROTECT
#use delay(clock=4000000)

#use i2c(master, sda=PIN_A0, scl=PIN_A1, slow)

#define BME_W 0xEC   // 0x76 << 1 (use 0xEE for 0x77)
#define BME_R 0xED

static unsigned int8 bme_rd8(unsigned int8 reg) {
   unsigned int8 v;
   i2c_start();
   i2c_write(BME_W);
   i2c_write(reg);
   i2c_start();
   i2c_write(BME_R);
   v = i2c_read(0);
   i2c_stop();
   return v;
}

static void bme_wr8(unsigned int8 reg, unsigned int8 val) {
   i2c_start();
   i2c_write(BME_W);
   i2c_write(reg);
   i2c_write(val);
   i2c_stop();
}

void main(void) {
   unsigned int8 id, t_msb, t_lsb, t_xlsb;

   delay_ms(10);
   id = bme_rd8(0xD0); // Expect 0x60 for BME280

   // ctrl_hum (0xF2) = osrs_h x1, then ctrl_meas (0xF4) = osrs_t/p x1 + normal mode
   bme_wr8(0xF2, 0x01);
   bme_wr8(0xF4, 0x27);

   while (TRUE) {
      t_msb  = bme_rd8(0xFA);
      t_lsb  = bme_rd8(0xFB);
      t_xlsb = bme_rd8(0xFC);
      (void)id; (void)t_msb; (void)t_lsb; (void)t_xlsb;
      delay_ms(1000);
   }
}
