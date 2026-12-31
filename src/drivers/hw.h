/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define REG(a) (*(volatile uint32_t *)(a))

#define CRM_CTRL    REG(0x40021000)
#define CRM_CFG     REG(0x40021004)
#define CRM_APB1RST REG(0x40021010)
#define CRM_APB2EN  REG(0x40021018)
#define CRM_APB1EN  REG(0x4002101C)
#define CRM_CTRLSTS REG(0x40021024)
#define CRM_MISC2   REG(0x40021054)
#define IOMUX_REMAP REG(0x40010004)

#define GPIOA 0x40010800u
#define GPIOB 0x40010C00u
#define GPIOC 0x40011000u
#define GPIOD 0x40011400u
#define GPIOE 0x40011800u
#define GPIO_IDT(p) REG((p) + 0x08)
#define GPIO_ODT(p) REG((p) + 0x0C)
#define GPIO_SCR(p) REG((p) + 0x10)
#define GPIO_CLR(p) REG((p) + 0x14)

/* A pin is its port address with the number in the low 4 bits (ports are 1 KB apart). */
typedef uint32_t pin_t;
#define PIN(port, n) ((port) | (n))
#define PIN_PORT(p)  ((p) & ~0xFu)
#define PIN_BIT(p)   (1u << ((p) & 0xFu))

enum pin_mode { M_OUT = 0x2, M_OUT_FAST = 0x3, M_OUT_OD = 0x6, M_AF = 0xB, M_FLOAT = 0x4, M_PULLUP = 0x8, M_ANALOG = 0x0 };

static inline void pin_hi(pin_t p) { GPIO_SCR(PIN_PORT(p)) = PIN_BIT(p); }
static inline void pin_lo(pin_t p) { GPIO_CLR(PIN_PORT(p)) = PIN_BIT(p); }
static inline void pin_wr(pin_t p, bool v) { if (v) pin_hi(p); else pin_lo(p); }
static inline bool pin_rd(pin_t p) { return GPIO_IDT(PIN_PORT(p)) & PIN_BIT(p); }
void pin_mode(pin_t p, enum pin_mode m);
static inline void pin_out(pin_t p, bool v) { pin_wr(p, v); pin_mode(p, M_OUT); }

/* Board (pins from the Ferrite project's published pin map of the RT-950 Pro) */
#define P_POWER_HOLD PIN(GPIOA, 11)
#define P_POWER_SW   PIN(GPIOE, 0)   /* low = switched on */
#define P_LED_RED    PIN(GPIOC, 13)
#define P_LED_GREEN  PIN(GPIOC, 14)
#define P_BACKLIGHT  PIN(GPIOC, 6)
#define P_KEYLIGHT   PIN(GPIOB, 3)
#define P_KNOB_A     PIN(GPIOB, 4)
#define P_KNOB_B     PIN(GPIOB, 5)
#define P_LCD_WR     PIN(GPIOD, 0)
#define P_LCD_CS     PIN(GPIOD, 1)
#define P_LCD_RST    PIN(GPIOD, 2)
#define P_LCD_DC     PIN(GPIOD, 3)
#define P_FLASH_CS   PIN(GPIOB, 12)
#define P_BK_SCK     PIN(GPIOE, 10)
#define P_BK_SDA     PIN(GPIOE, 11)
#define P_BK_CS0     PIN(GPIOE, 8)
#define P_BK_CS1     PIN(GPIOE, 15)
#define P_VHF_RX     PIN(GPIOB, 0)   /* antenna to the VHF receiver (chip 0) */
#define P_UHF_RX     PIN(GPIOE, 12)  /* ... to the UHF receiver (chip 1) */

/* hw.c */
extern uint32_t SystemCoreClock;
#define CPU_MHZ 240                  /* the core and the DWT counter; the timers run at 120 MHz, the APBs at 60 */
#define TIMER_HZ (SystemCoreClock == CPU_MHZ * 1000000u ? 120000000u : SystemCoreClock)
void board_early(void);            /* safe state + watchdog; called before RAM is set up: no statics */
void board_init(void);
void wdt_feed(void);
void delay_us(uint32_t us);
_Noreturn void sys_reset(void);
_Noreturn void power_off(void);
_Noreturn void ram_run(uint32_t n, uint32_t crc);   /* startup/ramrun.c */

#define P_BT_POWER   PIN(GPIOB, 9)
#define P_GPS_OFF    PIN(GPIOA, 8)

/* gpsuart.c */
void gps_power(bool on);
bool gps_powered(void);
int gps_read(void);                                           /* the next byte; -1: none */
int gps_last(uint32_t back);                                  /* one of those that came, 0 the last; -1: no more */

/* uart.c: the programming cable (UART4) and the Bluetooth module (USART1) */
enum { UART_CABLE, UART_BT };
void uart_init(int port, uint32_t baud);
void uart_set_baud(int port, uint32_t baud);
void uart_set_pace(int port, uint8_t burst, uint8_t gap_ms);
size_t uart_read(int port, uint8_t *buf, size_t n, uint32_t wait_ms);
void uart_write(int port, const void *buf, size_t n);
void uart_flush(int port);
extern volatile uint32_t uart_rx_lost[2];
struct uart_stat { uint32_t rx, tx, bad; uint8_t last[32]; };   /* bad: framing or noise; last: a ring of rx bytes */
extern struct uart_stat uart_stat[2];

/* spiflash.c: only the codeplug and the state, src/codeplug, are written */
void spiflash_init(void);
uint32_t spiflash_jedec(void);
void spiflash_read(uint32_t addr, void *buf, size_t n);
#define SPI_OURS      0x010000u                              /* the codeplug's part; res_place() has the rest that is ever written */
#define SPI_OURS_SIZE 0x050000u
bool spiflash_erase(uint32_t a);
bool spiflash_erase_64k(uint32_t a);
bool spiflash_program(uint32_t a, const void *buf, size_t n);

/* bk4829.c: receive only. No function here, and no register the console may write, can start a transmission. */
/* RAW: the discriminator, unfiltered, for the DSP: through DMR's channel filter, or narrow or wide FM's. */
enum bk_mode { BK_FM_WIDE, BK_FM_NARROW, BK_RAW, BK_RAW_NARROW, BK_RAW_WIDE, BK_AM, BK_LINEAR, BK_MODES };
#define BK_DBM0(chip) ((chip) ? 167 : 177)                     /* dBm = register 0x67 / 2 - this */
struct bk_signal { int16_t dbm; uint8_t noise, glitch; bool locked; };
void bk_init(void);
uint16_t bk_read(int chip, uint8_t reg);
uint32_t bk_stream(int chip, uint8_t reg, uint8_t *to, int n, uint32_t low, uint32_t each);
bool bk_write_safe(int chip, uint8_t reg, uint16_t v);        /* false: that register could transmit */
void bk_rx(int chip, uint32_t hz, enum bk_mode m, bool audio);
void bk_retune(int chip, uint32_t hz);                        /* receiving already, only the frequency changes */
void bk_audio(int chip, bool on, int level);                  /* RAW: its output on or silent, 0 (20 dB less) to 4 */
void bk_off(int chip);
void bk_raw_soft(int chip, int gain);                        /* BK_RAW, but softer, until the next bk_rx() or bk_audio() */
int16_t bk_dbm(int chip);
void bk_linear(int chip, bool am);                           /* its sound on again: I of the baseband, or AM */
void bk_speech(int chip, bool on);                           /* a chip that does not receive as the amplifier of what DAC1 plays (PC12) */
void bk_mic(int chip);
struct bk_signal bk_signal(int chip);

/* size.c: the discriminator's size, from a register, without the speaker's wire */
#define SIZE_RING 2048
#define SIZE_NONE 255                                        /* no value: the bus was busy */
extern uint8_t size_ring[SIZE_RING];
extern volatile uint32_t size_count, size_late;               /* reads since the start; interrupts missed */
extern int32_t size_trim;
void size_start(int chip);
void size_stop(void);
void size_pause(bool on);

/* adc.c: the BK4829s' audio on PA2, 12 bits at 48 kHz */
#define ADC_HZ    48000
#define ADC_BLOCK 512
void adc_start(void);
void adc_shared(const uint32_t *mic, const uint32_t *wire, const uint16_t at[4]);
void adc_each(uint32_t hz);                                   /* ADC1_2_IRQHandler for each value */
bool adc_wait(const volatile uint32_t *blocks, uint32_t n);   /* until there are more than n */
int adc_battery(void);                                        /* mV, 0: failed; only the UI's task may ask */
bool adc_part(uint32_t n, uint16_t *to, int m);
void adc_stop(void);
bool adc_block(uint32_t n, uint16_t *to);                     /* the n-th since the start; false: too late, or no ADC */

/* dac.c: speech to the speaker's amplifier */
#define DAC_RING  960                                         /* 20 ms at 48 kHz */
extern uint16_t dac_ring[DAC_RING];
void dac_queue(uint32_t rate, uint32_t gather, uint32_t halves);               /* 8000 or 9600 a second; the sound starts once so many samples are there */
void dac_queue_noise(uint32_t seed, int32_t size);
void dac_refill(uint32_t half);                               /* wire.c has played that half */
void dac_start(uint32_t rate, uint32_t gather, uint32_t halves);     /* ... and plays by itself, without wire.c */
void dac_stop(void);
void dac_tone(uint32_t hz, uint32_t size);                    /* a multiple of 50 Hz, on until dac_stop(); size: of 2047 */
void dac_chop(uint32_t hz);
void dac_noise(uint32_t seed, int32_t size);
void dac_put(const int16_t *x, int n);                        /* what doesn't fit is dropped */
uint32_t dac_queued(void);
uint32_t dac_gone(void);
void dac_beep(uint32_t wait_ms, uint32_t ms);                 /* 1 kHz over what plays */
void speaker(bool on);
void speaker_cut(bool cut);
extern volatile uint32_t dac_starved, dac_least;

/* wire.c: the DAC keeps the receiver's raw signal off the amplifier */
enum { WIRE_OPEN, WIRE_LOOP,                                  /* the ring to the wire, the raw signal beside it; or taken off */
       SHARE_MIC, SHARE_WIRE, SHARE_LOOP };                   /* DAC1 shared: the ring to the idle chip alone, to the wire alone (to learn the ways); at work */
void wire_start(int how);
extern uint16_t wire_time[4];
void wire_stop(void);
bool wire_block(uint32_t n, int16_t *heard, int16_t *played); /* ADC_BLOCK each */
uint32_t wire_next(void);
uint32_t wire_slot(void);
#define WIRE_MEMORY 8192
void *wire_memory(void);
#define RX_ONLY __attribute__((section(".bss.rx_only")))      /* startup/linker.ld: these two share their memory */
#define DMR_ONLY __attribute__((section(".bss.dmr_only")))    /* ... as do DMR's receiver and the other digital modes' */
#define TX_ONLY __attribute__((section(".bss.tx_only")))
uint32_t adc_count(void);                                    /* blocks so far */
extern volatile uint32_t wire_clipped, wire_resets;
extern float wire_law[16];                                    /* the controller, for trying others */

/* light.c: thousandths of full, the screen's and the keys' */
void light_set(uint32_t screen, uint32_t keys);

/* lcd.c: ST7789, 240 x 320; how it is drawn on: ui/gfx.h */
void lcd_init(void);

/* crash.c */
struct crash { uint32_t magic, kind, pc, lr, cfsr, count; char what[40]; };
enum { CRASH_NONE, CRASH_FAULT, CRASH_ASSERT, CRASH_STACK, CRASH_MALLOC };
extern struct crash last_crash;    /* the one before this start, kind 0 if none */
extern uint32_t reset_cause;
void crash_init(void);
_Noreturn void crash_now(uint32_t kind, uint32_t pc, uint32_t lr, const char *what);
