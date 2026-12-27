#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/wdt.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <LUFA/Drivers/USB/USB.h>
#include <LUFA/Platform/Platform.h>

#define DEBOUNCE_MS            25U
#define REPORT_INTERVAL_MS     1000U
#define LED_MIN_EDGE_GAP_MS    50U
#define LED_STALE_TIMEOUT_MS   90000U
#define LED_FAST_PERIOD_MS     2500U

#define TX_RING_SIZE           1024U
#define TX_RING_MASK           (TX_RING_SIZE - 1U)
#define CDC_TX_CHUNK_MAX       64U

typedef enum {
    STATE_NORMAL = 0,
    STATE_ALARM,
    STATE_FAULT_NO_LED_PULSE,
    STATE_FAULT_ABNORMAL_CADENCE
} system_state_t;

USB_ClassInfo_CDC_Device_t VirtualSerial_CDC_Interface = {
    .Config = {
        .ControlInterfaceNumber         = 0,
        .DataINEndpoint                 = { .Address = 1, .Size = 16, .Banks = 1 },
        .DataOUTEndpoint                = { .Address = 2, .Size = 16, .Banks = 1 },
        .NotificationEndpoint           = { .Address = 3, .Size = 8,  .Banks = 1 },
    },
};

/* Saved early in .init3 before MCUSR is cleared or WDT is disabled */
static uint8_t g_reset_mcusr = 0U;

static volatile uint8_t  tx_ring[TX_RING_SIZE];
static volatile uint16_t tx_head = 0U;
static volatile uint16_t tx_tail = 0U;
static volatile uint32_t tx_dropped_frames = 0U;

static volatile uint32_t g_ms_ticks = 0U;
static volatile uint32_t g_last_led_edge_ms = 0U;
static volatile uint32_t g_led_period_ms = 0U;
static volatile bool     g_led_edge_seen = false;

static bool     io_stable_high = false;
static uint32_t last_io_change_ms = 0U;
static uint32_t last_report_ms = 0U;
static bool     boot_banner_queued = false;

/* Capture MCUSR and clear WDRF early so watchdog resets cannot loop in init */
void wdt_init_early(void) __attribute__((naked, section(".init3")));
void wdt_init_early(void) {
    uint8_t mcusr_copy = MCUSR;
    MCUSR = 0U;
    WDTCSR |= (1U << WDCE) | (1U << WDE);
    WDTCSR = 0U;
    g_reset_mcusr = mcusr_copy;
}

static void wdt_enable_safe_2s(void) {
    uint8_t sreg = SREG;
    cli();
    wdt_reset();
    /* Timed sequence: enter change enable, then set 2.0 s timeout (WDP3=0, WDP2=1, WDP1=1, WDP0=1) */
    WDTCSR |= (1U << WDCE) | (1U << WDE);
    WDTCSR = (1U << WDE) | (1U << WDP2) | (1U << WDP1) | (1U << WDP0);
    SREG = sreg;
}

static void format_reset_cause(uint8_t mcusr, char *out, size_t len) {
    out[0] = '\0';
    const char *parts[4];
    uint8_t n = 0U;

    if (mcusr & (1U << WDRF))  { parts[n++] = "WDT"; }
    if (mcusr & (1U << BORF))  { parts[n++] = "BOR"; }
    if (mcusr & (1U << EXTRF)) { parts[n++] = "EXT"; }
    if (mcusr & (1U << PORF))  { parts[n++] = "POR"; }

    if (n == 0U) {
        snprintf(out, len, "NONE(0x%02X)", mcusr);
        return;
    }

    size_t pos = 0U;
    for (uint8_t i = 0U; i < n; i++) {
        int written = snprintf(out + pos, len - pos, "%s%s", (i > 0U) ? "|" : "", parts[i]);
        if (written < 0 || (size_t)written >= (len - pos)) {
            break;
        }
        pos += (size_t)written;
    }
}

static uint16_t tx_used_unlocked(void) {
    return (uint16_t)((tx_head - tx_tail) & TX_RING_MASK);
}

static uint16_t tx_free_unlocked(void) {
    return (uint16_t)((TX_RING_SIZE - 1U) - tx_used_unlocked());
}

static bool cdc_tx_enqueue(const char *data, uint16_t len) {
    if ((data == NULL) || (len == 0U) || (len >= TX_RING_SIZE)) {
        return false;
    }

    uint8_t sreg = SREG;
    cli();
    if (tx_free_unlocked() < len) {
        tx_dropped_frames++;
        SREG = sreg;
        return false;
    }

    uint16_t head = tx_head;
    for (uint16_t i = 0U; i < len; i++) {
        tx_ring[head] = (uint8_t)data[i];
        head = (uint16_t)((head + 1U) & TX_RING_MASK);
    }
    tx_head = head;
    SREG = sreg;
    return true;
}

static void cdc_tx_flush(void) {
    if (USB_DeviceState != DEVICE_STATE_Configured) {
        return;
    }

    while (tx_tail != tx_head) {
        uint8_t chunk[CDC_TX_CHUNK_MAX];
        uint16_t count = 0U;

        uint8_t sreg = SREG;
        cli();
        uint16_t tail = tx_tail;
        uint16_t head = tx_head;
        while ((tail != head) && (count < CDC_TX_CHUNK_MAX)) {
            chunk[count++] = tx_ring[tail];
            tail = (uint16_t)((tail + 1U) & TX_RING_MASK);
        }
        SREG = sreg;

        if (count == 0U) {
            break;
        }

        if (CDC_Device_SendData(&VirtualSerial_CDC_Interface, (const char *)chunk, count) != ENDPOINT_RWSTREAM_NoError) {
            break;
        }

        sreg = SREG;
        cli();
        tx_tail = (uint16_t)((tx_tail + count) & TX_RING_MASK);
        SREG = sreg;

        CDC_Device_USBTask(&VirtualSerial_CDC_Interface);
    }
}

static void timer1_1khz_init(void) {
    TCCR1A = 0U;
    TCCR1B = (1U << WGM12);
#if (F_CPU == 16000000UL)
    OCR1A = 249U;
    TCCR1B |= (1U << CS11) | (1U << CS10);
#elif (F_CPU == 8000000UL)
    OCR1A = 124U;
    TCCR1B |= (1U << CS11) | (1U << CS10);
#else
    #error "Set F_CPU to 16000000UL or 8000000UL"
#endif
    TIMSK1 = (1U << OCIE1A);
}

static uint32_t ticks_now(void) {
    uint32_t t;
    uint8_t sreg = SREG;
    cli();
    t = g_ms_ticks;
    SREG = sreg;
    return t;
}

static void io_sense_init(void) {
    DDRD &= ~((1U << PD0) | (1U << PD1));
    PORTD &= ~((1U << PD0) | (1U << PD1));
    EICRA |= (1U << ISC11) | (1U << ISC10);
    EIMSK |= (1U << INT1);
}

ISR(TIMER1_COMPA_vect) {
    g_ms_ticks++;
}

ISR(INT1_vect) {
    uint32_t now = g_ms_ticks;
    if (g_last_led_edge_ms != 0U) {
        uint32_t dt = now - g_last_led_edge_ms;
        if (dt > LED_MIN_EDGE_GAP_MS) {
            g_led_period_ms = dt;
        }
    }
    g_last_led_edge_ms = now;
    g_led_edge_seen = true;
}

static const char *state_to_str(system_state_t s) {
    switch (s) {
        case STATE_ALARM:                  return "ALARM";
        case STATE_FAULT_NO_LED_PULSE:     return "FAULT_NO_LED_PULSE";
        case STATE_FAULT_ABNORMAL_CADENCE: return "FAULT_ABNORMAL_CADENCE";
        case STATE_NORMAL:
        default:                           return "NORMAL";
    }
}

static void enqueue_boot_banner(uint8_t mcusr) {
    char cause[32];
    format_reset_cause(mcusr, cause, sizeof(cause));

    char line[96];
    int n = snprintf(line, sizeof(line), "EVT=BOOT,RST=%s,MCUSR=0x%02X\r\n", cause, mcusr);
    if (n > 0) {
        cdc_tx_enqueue(line, (uint16_t)n);
    }
}

int main(void) {
    io_sense_init();
    timer1_1khz_init();
    USB_Init();
    GlobalInterruptEnable();
    wdt_enable_safe_2s();

    uint32_t now = ticks_now();
    io_stable_high = ((PIND & (1U << PD0)) != 0U);
    last_io_change_ms = now;
    last_report_ms = now;

    for (;;) {
        now = ticks_now();

        /* Queue boot cause once USB reaches Configured so host sees it */
        if (!boot_banner_queued && (USB_DeviceState == DEVICE_STATE_Configured)) {
            enqueue_boot_banner(g_reset_mcusr);
            boot_banner_queued = true;
        }

        /* 1. Debounce IO alarm line on PD0 */
        bool io_raw = ((PIND & (1U << PD0)) != 0U);
        if (io_raw != io_stable_high) {
            if ((now - last_io_change_ms) >= DEBOUNCE_MS) {
                io_stable_high = io_raw;
                last_io_change_ms = now;
                char evt[64];
                int n = snprintf(evt, sizeof(evt), "EVT=IO_CHANGE,IO=%u,T=%lu\r\n",
                                 io_stable_high ? 1U : 0U, (unsigned long)now);
                if (n > 0) {
                    cdc_tx_enqueue(evt, (uint16_t)n);
                }
            }
        } else {
            last_io_change_ms = now;
        }

        /* 2. Atomic snapshot of LED cadence */
        uint32_t last_edge, period_ms;
        bool edge_seen;
        uint8_t sreg = SREG;
        cli();
        last_edge = g_last_led_edge_ms;
        period_ms = g_led_period_ms;
        edge_seen = g_led_edge_seen;
        SREG = sreg;

        /* 3. Classify state */
        system_state_t state = STATE_NORMAL;
        uint32_t led_age = edge_seen ? (now - last_edge) : 0U;

        if (io_stable_high) {
            state = STATE_ALARM;
        } else if (!edge_seen || ((now - last_edge) > LED_STALE_TIMEOUT_MS)) {
            state = STATE_FAULT_NO_LED_PULSE;
        } else if ((period_ms > 0U) && (period_ms < LED_FAST_PERIOD_MS)) {
            state = STATE_FAULT_ABNORMAL_CADENCE;
        }

        /* 4. Periodic telemetry frame */
        if ((now - last_report_ms) >= REPORT_INTERVAL_MS) {
            last_report_ms = now;

            sreg = SREG;
            cli();
            uint32_t drops = tx_dropped_frames;
            SREG = sreg;

            char cause[32];
            format_reset_cause(g_reset_mcusr, cause, sizeof(cause));

            char buf[144];
            int n = snprintf(buf, sizeof(buf),
                             "STATE=%s,IO=%u,LED_PERIOD_MS=%lu,LED_AGE_MS=%lu,DROP=%lu,RST=%s\r\n",
                             state_to_str(state),
                             io_stable_high ? 1U : 0U,
                             (unsigned long)period_ms,
                             (unsigned long)led_age,
                             (unsigned long)drops,
                             cause);
            if (n > 0) {
                cdc_tx_enqueue(buf, (uint16_t)n);
            }
        }

        cdc_tx_flush();
        CDC_Device_USBTask(&VirtualSerial_CDC_Interface);
        USB_USBTask();

        /* Refresh WDT only after forward-progress tasks run */
        wdt_reset();
    }
}

void EVENT_USB_Device_ConfigurationChanged(void) {
    CDC_Device_ConfigureEndpoints(&VirtualSerial_CDC_Interface);
}

void EVENT_USB_Device_ControlRequest(void) {
    CDC_Device_ProcessControlRequest(&VirtualSerial_CDC_Interface);
}
