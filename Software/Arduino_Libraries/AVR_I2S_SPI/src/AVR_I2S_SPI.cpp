#include "AVR_I2S_SPI.h"
#include <avr/interrupt.h>
#include <AVR_SD_Stream.h>

AVR_I2S_SPI I2S_SPI;
#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328PB__)
#define USE_TIMER2 1
#define CLK_BIT PB1
#define WS_REG PINB
#define WS_BIT PB3
#define DATA_BIT PB4
#elif defined(__AVR_ATmega32U4__)
#define CLK_BIT PB6
#define WS_REG PINC
#define WS_BIT PC6
#define DATA_BIT PD1
#else
#define CLK_BIT PB5
#define WS_REG PINE
#define WS_BIT PE3
#define DATA_BIT PB6
#endif
#if defined(__AVR_ATmega32U4__)
#define DATA_PORT PORTD
// The RC input pull-ups and RC LED also use PORTD. IRQs and callbacks may
// change its latch during padding; reload once per channel with IRQs masked.
// This adds one IN cycle before the bit loop, not inside it.
#define DATA_REFRESH "in %[shadow], %[port]\n\t"
#else
#define DATA_PORT PORTB
#define DATA_REFRESH ""
#endif
bool AVR_I2S_SPI::begin(uint32_t rate, uint8_t bits) {
  if ((rate != 15625 && rate != 7812) || bits != 16 || running) return false;
  const bool slow = rate == 7812;
  sampleRate = rate;
#if USE_TIMER2
  if (ASSR & _BV(AS2)) return false;
#endif
  PORTB &= ~_BV(PB6); DDRB |= _BV(PB6);
  PORTC &= ~_BV(PC6); DDRC |= _BV(PC6);
#if defined(__AVR_ATmega32U4__)
  TWCR = 0; // Keep TWI disabled: PD1 belongs exclusively to I2S DATA.
#endif
  PORTD &= ~_BV(PD1); DDRD |= _BV(PD1);
  uint8_t s = SREG; cli();
  // On 32U4, leave Timer1 and the shared Timer0/1/3 prescaler alone.
#if defined(__AVR_ATmega32U4__)
  // Timer4 synchronous clock (16 MHz); leave USB PLL frequency untouched.
  TCCR4B = 0; TIMSK4 = 0;
  PLLFRQ &= ~(_BV(PLLTM1) | _BV(PLLTM0));
  TCCR4A = 0; TCCR4C = 0; TCCR4D = 0; TCCR4E = 0;
  TC4H = 0; TCNT4 = 0;
#if AVR_I2S_SPI_PCM16
  // 64 BCLK/frame: twice the bit clock, same LRCLK and work windows.
  TC4H = 0; OCR4C = slow ? 15 : 7;
  TC4H = 0; OCR4B = slow ? 15 : 7;
#else
  TC4H = 0; OCR4C = slow ? 31 : 15;
  TC4H = 0; OCR4B = slow ? 31 : 15;
#endif
  // Normal mode: force OC4B low, then toggle at TOP.
  TCCR4A = _BV(COM4B1) | _BV(FOC4B);
  TCCR4A = _BV(COM4B0);
  TIFR4 = _BV(TOV4) | _BV(OCF4B);
  TIMSK3 = 0; TCCR3A = 0; TCCR3B = 0; TCNT3 = 0;
  OCR3A = slow ? 1023 : 511;
  TCCR3A = _BV(COM3A1); TCCR3C = _BV(FOC3A);
  TCCR3A = _BV(COM3A0);
  // Both timers count at F_CPU. Start BCLK four CPU cycles before WS.
  // WS should change just after a falling BCLK edge, in its low phase.
  asm volatile("sts %[t4], %[v4]\n\t" "nop\n\t" "nop\n\t"
               "sts %[t3], %[v3]\n\t"
    :: [t4] "n" (_SFR_MEM_ADDR(TCCR4B)), [v4] "r" (uint8_t(_BV(CS40))),
       [t3] "n" (_SFR_MEM_ADDR(TCCR3B)), [v3] "r" (uint8_t(_BV(WGM32) | _BV(CS30)))
    : "memory");
#else
  // Own Timer1 and Timer2/3 exclusively. Freeze shared prescalers briefly.
#if USE_TIMER2
  GTCCR = _BV(TSM) | _BV(PSRSYNC) | _BV(PSRASY);
#else
  GTCCR = _BV(TSM) | _BV(PSRSYNC);
#endif
  TIMSK1 = 0; TCCR1A = 0; TCCR1B = 0; TCNT1 = 0; OCR1A = slow ? 31 : 15;
  // Force initial OC latch low in non-PWM mode.
  TCCR1A = _BV(COM1A1); TCCR1C = _BV(FOC1A);
  TCCR1A = _BV(COM1A0); TCCR1B = _BV(WGM12) | _BV(CS10);
#if USE_TIMER2
  TIMSK2 = 0; TCCR2A = 0; TCCR2B = 0; TCNT2 = 0; OCR2A = slow ? 127 : 63;
  TCCR2A = _BV(COM2A1); TCCR2B = _BV(FOC2A);
  TCCR2A = _BV(COM2A0) | _BV(WGM21); TCCR2B = _BV(CS21);
#else
  TIMSK3 = 0; TCCR3A = 0; TCCR3B = 0; TCNT3 = 0; OCR3A = slow ? 1023 : 511;
  TCCR3A = _BV(COM3A1); TCCR3C = _BV(FOC3A);
  TCCR3A = _BV(COM3A0); TCCR3B = _BV(WGM32) | _BV(CS30);
#endif
  GTCCR = 0;
#endif // ATmega32U4 Timer4 clock
  running = true; SREG = s; return true;
}
void AVR_I2S_SPI::end() {
  if (!running) return;
  uint8_t s = SREG; cli();
#if defined(__AVR_ATmega32U4__)
  TCCR4B = 0; TCCR4A = 0;
#else
  TCCR1B = 0; TCCR1A = 0;
#endif
#if USE_TIMER2
  TCCR2B = 0; TCCR2A = 0;
#else
  TCCR3B = 0; TCCR3A = 0;
#endif
  DATA_PORT &= ~_BV(DATA_BIT);
  running = false; SREG = s;
  PORTB &= ~_BV(PB6); PORTC &= ~_BV(PC6);
}
extern "C" {
volatile uint16_t avr_i2s_spi_rc_step __attribute__((used));
void (* volatile avr_i2s_spi_rc_tick)() __attribute__((used));
volatile uint8_t avr_i2s_spi_rc_count __attribute__((used));
volatile uint8_t avr_i2s_spi_rc_reload __attribute__((used));
volatile uint16_t avr_i2s_spi_rc_cutoff __attribute__((used));
volatile uint16_t avr_i2s_spi_rc_late __attribute__((used));
}

void AVR_I2S_SPI::setRcToneStep(uint16_t step) { avr_i2s_spi_rc_step = step; }

uint16_t AVR_I2S_SPI::rcLateCount() const { return avr_i2s_spi_rc_late; }

// Shared motor decoder state. Only the SD reader uses this state now.
static uint16_t imaGain;
static int16_t imaPredictor;
static uint8_t imaIndex;
static uint8_t imaFraction;
#if AVR_I2S_SPI_PCM16
using AudioSample = uint16_t;
#else
using AudioSample = uint8_t;
#endif
extern "C" {
volatile AudioSample avr_i2s_spi_ima_sample __attribute__((used));
}
#if !AVR_I2S_SPI_MIX_FAST_DECODE
static const int8_t imaIndices[8] PROGMEM = {-1,-1,-1,-1,2,4,6,8};
#endif

// Mixed ADPCM player. Controls are called only in the playback callback.
// Mixed-reader lookup: exact IMA shift-and-add delta for each step/nibble.
// Flash only; the sign is applied separately.
#if AVR_I2S_SPI_MIX_FAST_DECODE
// One Flash lookup supplies both the IMA delta and the clamped next index.
// 89 * 8 * 3 = 2136 bytes; no SRAM allocation.
struct __attribute__((packed)) MixEntry { uint16_t delta; uint8_t nextIndex; };
static const MixEntry mixEntries[89][8] PROGMEM = {
  {{0, 0}, {1, 0}, {3, 0}, {4, 0}, {7, 2}, {8, 4}, {10, 6}, {11, 8}},
  {{1, 0}, {3, 0}, {5, 0}, {7, 0}, {9, 3}, {11, 5}, {13, 7}, {15, 9}},
  {{1, 1}, {3, 1}, {5, 1}, {7, 1}, {10, 4}, {12, 6}, {14, 8}, {16, 10}},
  {{1, 2}, {3, 2}, {6, 2}, {8, 2}, {11, 5}, {13, 7}, {16, 9}, {18, 11}},
  {{1, 3}, {3, 3}, {6, 3}, {8, 3}, {12, 6}, {14, 8}, {17, 10}, {19, 12}},
  {{1, 4}, {4, 4}, {7, 4}, {10, 4}, {13, 7}, {16, 9}, {19, 11}, {22, 13}},
  {{1, 5}, {4, 5}, {7, 5}, {10, 5}, {14, 8}, {17, 10}, {20, 12}, {23, 14}},
  {{1, 6}, {4, 6}, {8, 6}, {11, 6}, {15, 9}, {18, 11}, {22, 13}, {25, 15}},
  {{2, 7}, {6, 7}, {10, 7}, {14, 7}, {18, 10}, {22, 12}, {26, 14}, {30, 16}},
  {{2, 8}, {6, 8}, {10, 8}, {14, 8}, {19, 11}, {23, 13}, {27, 15}, {31, 17}},
  {{2, 9}, {6, 9}, {11, 9}, {15, 9}, {21, 12}, {25, 14}, {30, 16}, {34, 18}},
  {{2, 10}, {7, 10}, {12, 10}, {17, 10}, {23, 13}, {28, 15}, {33, 17}, {38, 19}},
  {{2, 11}, {7, 11}, {13, 11}, {18, 11}, {25, 14}, {30, 16}, {36, 18}, {41, 20}},
  {{3, 12}, {9, 12}, {15, 12}, {21, 12}, {28, 15}, {34, 17}, {40, 19}, {46, 21}},
  {{3, 13}, {10, 13}, {17, 13}, {24, 13}, {31, 16}, {38, 18}, {45, 20}, {52, 22}},
  {{3, 14}, {10, 14}, {18, 14}, {25, 14}, {34, 17}, {41, 19}, {49, 21}, {56, 23}},
  {{4, 15}, {12, 15}, {21, 15}, {29, 15}, {38, 18}, {46, 20}, {55, 22}, {63, 24}},
  {{4, 16}, {13, 16}, {22, 16}, {31, 16}, {41, 19}, {50, 21}, {59, 23}, {68, 25}},
  {{5, 17}, {15, 17}, {25, 17}, {35, 17}, {46, 20}, {56, 22}, {66, 24}, {76, 26}},
  {{5, 18}, {16, 18}, {27, 18}, {38, 18}, {50, 21}, {61, 23}, {72, 25}, {83, 27}},
  {{6, 19}, {18, 19}, {31, 19}, {43, 19}, {56, 22}, {68, 24}, {81, 26}, {93, 28}},
  {{6, 20}, {19, 20}, {33, 20}, {46, 20}, {61, 23}, {74, 25}, {88, 27}, {101, 29}},
  {{7, 21}, {22, 21}, {37, 21}, {52, 21}, {67, 24}, {82, 26}, {97, 28}, {112, 30}},
  {{8, 22}, {24, 22}, {41, 22}, {57, 22}, {74, 25}, {90, 27}, {107, 29}, {123, 31}},
  {{9, 23}, {27, 23}, {45, 23}, {63, 23}, {82, 26}, {100, 28}, {118, 30}, {136, 32}},
  {{10, 24}, {30, 24}, {50, 24}, {70, 24}, {90, 27}, {110, 29}, {130, 31}, {150, 33}},
  {{11, 25}, {33, 25}, {55, 25}, {77, 25}, {99, 28}, {121, 30}, {143, 32}, {165, 34}},
  {{12, 26}, {36, 26}, {60, 26}, {84, 26}, {109, 29}, {133, 31}, {157, 33}, {181, 35}},
  {{13, 27}, {39, 27}, {66, 27}, {92, 27}, {120, 30}, {146, 32}, {173, 34}, {199, 36}},
  {{14, 28}, {43, 28}, {73, 28}, {102, 28}, {132, 31}, {161, 33}, {191, 35}, {220, 37}},
  {{16, 29}, {48, 29}, {81, 29}, {113, 29}, {146, 32}, {178, 34}, {211, 36}, {243, 38}},
  {{17, 30}, {52, 30}, {88, 30}, {123, 30}, {160, 33}, {195, 35}, {231, 37}, {266, 39}},
  {{19, 31}, {58, 31}, {97, 31}, {136, 31}, {176, 34}, {215, 36}, {254, 38}, {293, 40}},
  {{21, 32}, {64, 32}, {107, 32}, {150, 32}, {194, 35}, {237, 37}, {280, 39}, {323, 41}},
  {{23, 33}, {70, 33}, {118, 33}, {165, 33}, {213, 36}, {260, 38}, {308, 40}, {355, 42}},
  {{26, 34}, {78, 34}, {130, 34}, {182, 34}, {235, 37}, {287, 39}, {339, 41}, {391, 43}},
  {{28, 35}, {85, 35}, {143, 35}, {200, 35}, {258, 38}, {315, 40}, {373, 42}, {430, 44}},
  {{31, 36}, {94, 36}, {157, 36}, {220, 36}, {284, 39}, {347, 41}, {410, 43}, {473, 45}},
  {{34, 37}, {103, 37}, {173, 37}, {242, 37}, {313, 40}, {382, 42}, {452, 44}, {521, 46}},
  {{38, 38}, {114, 38}, {191, 38}, {267, 38}, {345, 41}, {421, 43}, {498, 45}, {574, 47}},
  {{42, 39}, {126, 39}, {210, 39}, {294, 39}, {379, 42}, {463, 44}, {547, 46}, {631, 48}},
  {{46, 40}, {138, 40}, {231, 40}, {323, 40}, {417, 43}, {509, 45}, {602, 47}, {694, 49}},
  {{51, 41}, {153, 41}, {255, 41}, {357, 41}, {459, 44}, {561, 46}, {663, 48}, {765, 50}},
  {{56, 42}, {168, 42}, {280, 42}, {392, 42}, {505, 45}, {617, 47}, {729, 49}, {841, 51}},
  {{61, 43}, {184, 43}, {308, 43}, {431, 43}, {555, 46}, {678, 48}, {802, 50}, {925, 52}},
  {{68, 44}, {204, 44}, {340, 44}, {476, 44}, {612, 47}, {748, 49}, {884, 51}, {1020, 53}},
  {{74, 45}, {223, 45}, {373, 45}, {522, 45}, {672, 48}, {821, 50}, {971, 52}, {1120, 54}},
  {{82, 46}, {246, 46}, {411, 46}, {575, 46}, {740, 49}, {904, 51}, {1069, 53}, {1233, 55}},
  {{90, 47}, {271, 47}, {452, 47}, {633, 47}, {814, 50}, {995, 52}, {1176, 54}, {1357, 56}},
  {{99, 48}, {298, 48}, {497, 48}, {696, 48}, {895, 51}, {1094, 53}, {1293, 55}, {1492, 57}},
  {{109, 49}, {328, 49}, {547, 49}, {766, 49}, {985, 52}, {1204, 54}, {1423, 56}, {1642, 58}},
  {{120, 50}, {360, 50}, {601, 50}, {841, 50}, {1083, 53}, {1323, 55}, {1564, 57}, {1804, 59}},
  {{132, 51}, {397, 51}, {662, 51}, {927, 51}, {1192, 54}, {1457, 56}, {1722, 58}, {1987, 60}},
  {{145, 52}, {436, 52}, {728, 52}, {1019, 52}, {1311, 55}, {1602, 57}, {1894, 59}, {2185, 61}},
  {{160, 53}, {480, 53}, {801, 53}, {1121, 53}, {1442, 56}, {1762, 58}, {2083, 60}, {2403, 62}},
  {{176, 54}, {528, 54}, {881, 54}, {1233, 54}, {1587, 57}, {1939, 59}, {2292, 61}, {2644, 63}},
  {{194, 55}, {582, 55}, {970, 55}, {1358, 55}, {1746, 58}, {2134, 60}, {2522, 62}, {2910, 64}},
  {{213, 56}, {639, 56}, {1066, 56}, {1492, 56}, {1920, 59}, {2346, 61}, {2773, 63}, {3199, 65}},
  {{234, 57}, {703, 57}, {1173, 57}, {1642, 57}, {2112, 60}, {2581, 62}, {3051, 64}, {3520, 66}},
  {{258, 58}, {774, 58}, {1291, 58}, {1807, 58}, {2324, 61}, {2840, 63}, {3357, 65}, {3873, 67}},
  {{284, 59}, {852, 59}, {1420, 59}, {1988, 59}, {2556, 62}, {3124, 64}, {3692, 66}, {4260, 68}},
  {{312, 60}, {936, 60}, {1561, 60}, {2185, 60}, {2811, 63}, {3435, 65}, {4060, 67}, {4684, 69}},
  {{343, 61}, {1030, 61}, {1717, 61}, {2404, 61}, {3092, 64}, {3779, 66}, {4466, 68}, {5153, 70}},
  {{378, 62}, {1134, 62}, {1890, 62}, {2646, 62}, {3402, 65}, {4158, 67}, {4914, 69}, {5670, 71}},
  {{415, 63}, {1246, 63}, {2078, 63}, {2909, 63}, {3742, 66}, {4573, 68}, {5405, 70}, {6236, 72}},
  {{457, 64}, {1372, 64}, {2287, 64}, {3202, 64}, {4117, 67}, {5032, 69}, {5947, 71}, {6862, 73}},
  {{503, 65}, {1509, 65}, {2516, 65}, {3522, 65}, {4529, 68}, {5535, 70}, {6542, 72}, {7548, 74}},
  {{553, 66}, {1660, 66}, {2767, 66}, {3874, 66}, {4981, 69}, {6088, 71}, {7195, 73}, {8302, 75}},
  {{608, 67}, {1825, 67}, {3043, 67}, {4260, 67}, {5479, 70}, {6696, 72}, {7914, 74}, {9131, 76}},
  {{669, 68}, {2008, 68}, {3348, 68}, {4687, 68}, {6027, 71}, {7366, 73}, {8706, 75}, {10045, 77}},
  {{736, 69}, {2209, 69}, {3683, 69}, {5156, 69}, {6630, 72}, {8103, 74}, {9577, 76}, {11050, 78}},
  {{810, 70}, {2431, 70}, {4052, 70}, {5673, 70}, {7294, 73}, {8915, 75}, {10536, 77}, {12157, 79}},
  {{891, 71}, {2674, 71}, {4457, 71}, {6240, 71}, {8023, 74}, {9806, 76}, {11589, 78}, {13372, 80}},
  {{980, 72}, {2941, 72}, {4902, 72}, {6863, 72}, {8825, 75}, {10786, 77}, {12747, 79}, {14708, 81}},
  {{1078, 73}, {3235, 73}, {5393, 73}, {7550, 73}, {9708, 76}, {11865, 78}, {14023, 80}, {16180, 82}},
  {{1186, 74}, {3559, 74}, {5932, 74}, {8305, 74}, {10679, 77}, {13052, 79}, {15425, 81}, {17798, 83}},
  {{1305, 75}, {3915, 75}, {6526, 75}, {9136, 75}, {11747, 78}, {14357, 80}, {16968, 82}, {19578, 84}},
  {{1435, 76}, {4306, 76}, {7178, 76}, {10049, 76}, {12922, 79}, {15793, 81}, {18665, 83}, {21536, 85}},
  {{1579, 77}, {4737, 77}, {7896, 77}, {11054, 77}, {14214, 80}, {17372, 82}, {20531, 84}, {23689, 86}},
  {{1737, 78}, {5211, 78}, {8686, 78}, {12160, 78}, {15636, 81}, {19110, 83}, {22585, 85}, {26059, 87}},
  {{1911, 79}, {5733, 79}, {9555, 79}, {13377, 79}, {17200, 82}, {21022, 84}, {24844, 86}, {28666, 88}},
  {{2102, 80}, {6306, 80}, {10511, 80}, {14715, 80}, {18920, 83}, {23124, 85}, {27329, 87}, {31533, 88}},
  {{2312, 81}, {6937, 81}, {11562, 81}, {16187, 81}, {20812, 84}, {25437, 86}, {30062, 88}, {34687, 88}},
  {{2543, 82}, {7630, 82}, {12718, 82}, {17805, 82}, {22893, 85}, {27980, 87}, {33068, 88}, {38155, 88}},
  {{2798, 83}, {8394, 83}, {13990, 83}, {19586, 83}, {25183, 86}, {30779, 88}, {36375, 88}, {41971, 88}},
  {{3077, 84}, {9232, 84}, {15388, 84}, {21543, 84}, {27700, 87}, {33855, 88}, {40011, 88}, {46166, 88}},
  {{3385, 85}, {10156, 85}, {16928, 85}, {23699, 85}, {30471, 88}, {37242, 88}, {44014, 88}, {50785, 88}},
  {{3724, 86}, {11172, 86}, {18621, 86}, {26069, 86}, {33518, 88}, {40966, 88}, {48415, 88}, {55863, 88}},
  {{4095, 87}, {12286, 87}, {20478, 87}, {28669, 87}, {36862, 88}, {45053, 88}, {53245, 88}, {61436, 88}}
};
static inline __attribute__((always_inline)) void mixDecode(uint8_t c, int16_t &predictor, uint8_t &index) {
  const MixEntry *entry = &mixEntries[index][c & 7];
  uint16_t delta;
  uint8_t next;
#if defined(__AVR__)
  // Read the three adjacent bytes using one Z pointer.
  asm volatile("lpm %A0, Z+\n\t" "lpm %B0, Z+\n\t" "lpm %1, Z"
    : "=&r" (delta), "=&r" (next), "+z" (entry));
#else
  delta = pgm_read_word(&entry->delta);
  next = pgm_read_byte(&entry->nextIndex);
#endif
  uint16_t p = uint16_t(predictor) ^ 0x8000U;
#if defined(__AVR__)
  // Unsigned biased saturating arithmetic; carry is the overflow test.
  if (c & 8) {
    asm volatile("sub %A0, %A1\n\t" "sbc %B0, %B1\n\t" "brcc 1f\n\t"
                 "clr %A0\n\t" "clr %B0\n\t" "1:"
      : "+&r" (p) : "r" (delta) : "cc");
  } else {
    asm volatile("add %A0, %A1\n\t" "adc %B0, %B1\n\t" "brcc 1f\n\t"
                 "ldi %A0, 255\n\t" "ldi %B0, 255\n\t" "1:"
      : "+&d" (p) : "r" (delta) : "cc");
  }
#else
  if (c & 8) { p = p < delta ? 0 : p - delta; }
  else { uint16_t sum = p + delta; p = sum < p ? 65535U : sum; }
#endif
  predictor = int16_t(p ^ 0x8000U);
  index = next;
}
#else
static const uint16_t mixDeltas[89][8] PROGMEM = {
  {0, 1, 3, 4, 7, 8, 10, 11},
  {1, 3, 5, 7, 9, 11, 13, 15},
  {1, 3, 5, 7, 10, 12, 14, 16},
  {1, 3, 6, 8, 11, 13, 16, 18},
  {1, 3, 6, 8, 12, 14, 17, 19},
  {1, 4, 7, 10, 13, 16, 19, 22},
  {1, 4, 7, 10, 14, 17, 20, 23},
  {1, 4, 8, 11, 15, 18, 22, 25},
  {2, 6, 10, 14, 18, 22, 26, 30},
  {2, 6, 10, 14, 19, 23, 27, 31},
  {2, 6, 11, 15, 21, 25, 30, 34},
  {2, 7, 12, 17, 23, 28, 33, 38},
  {2, 7, 13, 18, 25, 30, 36, 41},
  {3, 9, 15, 21, 28, 34, 40, 46},
  {3, 10, 17, 24, 31, 38, 45, 52},
  {3, 10, 18, 25, 34, 41, 49, 56},
  {4, 12, 21, 29, 38, 46, 55, 63},
  {4, 13, 22, 31, 41, 50, 59, 68},
  {5, 15, 25, 35, 46, 56, 66, 76},
  {5, 16, 27, 38, 50, 61, 72, 83},
  {6, 18, 31, 43, 56, 68, 81, 93},
  {6, 19, 33, 46, 61, 74, 88, 101},
  {7, 22, 37, 52, 67, 82, 97, 112},
  {8, 24, 41, 57, 74, 90, 107, 123},
  {9, 27, 45, 63, 82, 100, 118, 136},
  {10, 30, 50, 70, 90, 110, 130, 150},
  {11, 33, 55, 77, 99, 121, 143, 165},
  {12, 36, 60, 84, 109, 133, 157, 181},
  {13, 39, 66, 92, 120, 146, 173, 199},
  {14, 43, 73, 102, 132, 161, 191, 220},
  {16, 48, 81, 113, 146, 178, 211, 243},
  {17, 52, 88, 123, 160, 195, 231, 266},
  {19, 58, 97, 136, 176, 215, 254, 293},
  {21, 64, 107, 150, 194, 237, 280, 323},
  {23, 70, 118, 165, 213, 260, 308, 355},
  {26, 78, 130, 182, 235, 287, 339, 391},
  {28, 85, 143, 200, 258, 315, 373, 430},
  {31, 94, 157, 220, 284, 347, 410, 473},
  {34, 103, 173, 242, 313, 382, 452, 521},
  {38, 114, 191, 267, 345, 421, 498, 574},
  {42, 126, 210, 294, 379, 463, 547, 631},
  {46, 138, 231, 323, 417, 509, 602, 694},
  {51, 153, 255, 357, 459, 561, 663, 765},
  {56, 168, 280, 392, 505, 617, 729, 841},
  {61, 184, 308, 431, 555, 678, 802, 925},
  {68, 204, 340, 476, 612, 748, 884, 1020},
  {74, 223, 373, 522, 672, 821, 971, 1120},
  {82, 246, 411, 575, 740, 904, 1069, 1233},
  {90, 271, 452, 633, 814, 995, 1176, 1357},
  {99, 298, 497, 696, 895, 1094, 1293, 1492},
  {109, 328, 547, 766, 985, 1204, 1423, 1642},
  {120, 360, 601, 841, 1083, 1323, 1564, 1804},
  {132, 397, 662, 927, 1192, 1457, 1722, 1987},
  {145, 436, 728, 1019, 1311, 1602, 1894, 2185},
  {160, 480, 801, 1121, 1442, 1762, 2083, 2403},
  {176, 528, 881, 1233, 1587, 1939, 2292, 2644},
  {194, 582, 970, 1358, 1746, 2134, 2522, 2910},
  {213, 639, 1066, 1492, 1920, 2346, 2773, 3199},
  {234, 703, 1173, 1642, 2112, 2581, 3051, 3520},
  {258, 774, 1291, 1807, 2324, 2840, 3357, 3873},
  {284, 852, 1420, 1988, 2556, 3124, 3692, 4260},
  {312, 936, 1561, 2185, 2811, 3435, 4060, 4684},
  {343, 1030, 1717, 2404, 3092, 3779, 4466, 5153},
  {378, 1134, 1890, 2646, 3402, 4158, 4914, 5670},
  {415, 1246, 2078, 2909, 3742, 4573, 5405, 6236},
  {457, 1372, 2287, 3202, 4117, 5032, 5947, 6862},
  {503, 1509, 2516, 3522, 4529, 5535, 6542, 7548},
  {553, 1660, 2767, 3874, 4981, 6088, 7195, 8302},
  {608, 1825, 3043, 4260, 5479, 6696, 7914, 9131},
  {669, 2008, 3348, 4687, 6027, 7366, 8706, 10045},
  {736, 2209, 3683, 5156, 6630, 8103, 9577, 11050},
  {810, 2431, 4052, 5673, 7294, 8915, 10536, 12157},
  {891, 2674, 4457, 6240, 8023, 9806, 11589, 13372},
  {980, 2941, 4902, 6863, 8825, 10786, 12747, 14708},
  {1078, 3235, 5393, 7550, 9708, 11865, 14023, 16180},
  {1186, 3559, 5932, 8305, 10679, 13052, 15425, 17798},
  {1305, 3915, 6526, 9136, 11747, 14357, 16968, 19578},
  {1435, 4306, 7178, 10049, 12922, 15793, 18665, 21536},
  {1579, 4737, 7896, 11054, 14214, 17372, 20531, 23689},
  {1737, 5211, 8686, 12160, 15636, 19110, 22585, 26059},
  {1911, 5733, 9555, 13377, 17200, 21022, 24844, 28666},
  {2102, 6306, 10511, 14715, 18920, 23124, 27329, 31533},
  {2312, 6937, 11562, 16187, 20812, 25437, 30062, 34687},
  {2543, 7630, 12718, 17805, 22893, 27980, 33068, 38155},
  {2798, 8394, 13990, 19586, 25183, 30779, 36375, 41971},
  {3077, 9232, 15388, 21543, 27700, 33855, 40011, 46166},
  {3385, 10156, 16928, 23699, 30471, 37242, 44014, 50785},
  {3724, 11172, 18621, 26069, 33518, 40966, 48415, 55863},
  {4095, 12286, 20478, 28669, 36862, 45053, 53245, 61436}
};
static inline __attribute__((always_inline)) void mixDecode(uint8_t c, int16_t &predictor, uint8_t &index) {
  const uint16_t delta = pgm_read_word(&mixDeltas[index][c & 7]);
  uint16_t p = uint16_t(predictor) ^ 0x8000U;
  if (c & 8) { p = p < delta ? 0 : p - delta; }
  else { uint16_t sum = p + delta; p = sum < p ? 65535U : sum; }
  predictor = int16_t(p ^ 0x8000U);
  int8_t idx = int8_t(index) + int8_t(pgm_read_byte(imaIndices + (c & 7)));
  if (idx < 0) idx = 0;
  if (idx > 88) idx = 88;
  index = idx;
}
#endif
#if AVR_I2S_SPI_PCM16
// Signed PCM16 times Q8 gain, keeping both output bytes. No floating point.
// gain=0..256; unity bypasses multiplication. Arithmetic floor (<1 LSB error).
static inline __attribute__((always_inline)) int16_t scalePcm16(int16_t predictor, uint16_t gain) {
  if (gain == 256U) return predictor;
#if defined(__AVR__)
  const uint8_t low = uint8_t(predictor);
  const int8_t high = int8_t(uint16_t(predictor) >> 8);
  int16_t result;
  // (signed(high)*gain) + high_byte(unsigned(low)*gain).
  // Early clobber: neither output byte may overlap an input.
  asm volatile("mul %1, %3\n\t"
               "mov %A0, r1\n\t"
               "mulsu %2, %3\n\t"
               "add %A0, r0\n\t"
               "mov %B0, r1\n\t"
               "clr r0\n\t"
               "adc %B0, r0\n\t"
               "clr r1"
    : "=&r" (result) : "r" (low), "a" (high), "a" (uint8_t(gain)) : "r0", "r1", "cc");
  return result;
#else
  return int16_t((int32_t(predictor) * gain) >> 8);
#endif
}
#else
// Signed high byte times Q8 gain; 256 is exactly unity.
static inline __attribute__((always_inline)) int8_t mixScale(int16_t predictor, uint16_t gain) {
  const int8_t high = int8_t(uint16_t(predictor) >> 8);
#if AVR_I2S_SPI_MIX_FAST_DECODE && defined(__AVR__)
  if (gain == 256U) return high;
  int8_t result;
  asm volatile("mulsu %1, %2\n\t" "mov %0, r1\n\t" "clr r1"
    : "=r" (result) : "a" (high), "a" (uint8_t(gain)) : "r0", "r1", "cc");
  return result;
#else
  return int8_t((int16_t(high) * int16_t(gain)) >> 8);
#endif
}
// Preserve both predictor bytes when applying an attenuating motor gain.
// Output remains signed 8-bit; round to nearest (ties toward +infinity).
// Unity gain retains the original high byte, avoiding overflow at +32767.
// Auxiliary gain, ADPCM decoding and the I2S serializer are unchanged.
#if AVR_I2S_SPI_MOTOR_PRECISE_GAIN
static inline __attribute__((always_inline)) int8_t mixMotorScale(int16_t predictor, uint16_t gain) {
  const int8_t high = int8_t(uint16_t(predictor) >> 8);
  if (gain == 256U) return high;
#if defined(__AVR__)
  const uint8_t low = uint8_t(predictor);
  int8_t result;
  // P = signed(high)*gain + high_byte(unsigned(low)*gain).
  // Round P/256, restoring the AVR zero register before returning.
  // Early clobber: result is also scratch, and must not alias an input.
  asm volatile("mul %2, %3\n\t"
               "mov %0, r1\n\t"
               "mulsu %1, %3\n\t"
               "add r0, %0\n\t"
               "clr %0\n\t"
               "adc r1, %0\n\t"
               "sbrc r0, 7\n\t"
               "inc r1\n\t"
               "mov %0, r1\n\t"
               "clr r1"
    : "=&r" (result) : "a" (high), "r" (low), "a" (uint8_t(gain)) : "r0", "r1", "cc");
  return result;
#else
  return int8_t((int32_t(predictor) * gain + 32768L) >> 16);
#endif
}
#endif
#endif // legacy 8-bit gain
static inline __attribute__((always_inline)) void mixMotorOutput() {
#if AVR_I2S_SPI_PCM16
  avr_i2s_spi_ima_sample = uint16_t(scalePcm16(imaPredictor, imaGain));
#elif AVR_I2S_SPI_MOTOR_PRECISE_GAIN
  avr_i2s_spi_ima_sample = uint8_t(mixMotorScale(imaPredictor, imaGain));
#else
  avr_i2s_spi_ima_sample = uint8_t(mixScale(imaPredictor, imaGain));
#endif
}
// Keep the motor controls used by the SD sketch. The auxiliary API is a
// placeholder until the SD mixer is implemented.
static bool mixMotorRequested, mixMotorRunning;
bool AVR_I2S_SPI::adpcmMotorBusy() const { return mixMotorRequested || mixMotorRunning; }
bool AVR_I2S_SPI::adpcmAuxBusy() const { return false; }
extern "C" { volatile uint8_t avr_i2s_spi_mix_exit __attribute__((used)); }
void AVR_I2S_SPI::requestMixedExit() { avr_i2s_spi_mix_exit = 1; }
void AVR_I2S_SPI::setAdpcmMotorEnabled(bool enabled) { mixMotorRequested = enabled; }

#if defined(__AVR_ATmega32U4__)
// Precomputed gain avoids division in the time-critical trigger callback.
static const uint8_t mixGains[100] PROGMEM = {
  0, 3, 5, 8, 10, 13, 15, 18, 20, 23,
  26, 28, 31, 33, 36, 38, 41, 44, 46, 49,
  51, 54, 56, 59, 61, 64, 67, 69, 72, 74,
  77, 79, 82, 84, 87, 90, 92, 95, 97, 100,
  102, 105, 108, 110, 113, 115, 118, 120, 123, 125,
  128, 131, 133, 136, 138, 141, 143, 146, 148, 151,
  154, 156, 159, 161, 164, 166, 169, 172, 174, 177,
  179, 182, 184, 187, 189, 192, 195, 197, 200, 202,
  205, 207, 210, 212, 215, 218, 220, 223, 225, 228,
  230, 233, 236, 238, 241, 243, 246, 248, 251, 253
};
void AVR_I2S_SPI::setAdpcmMixedVolumes(uint8_t motor, uint8_t aux) {
  imaGain = motor >= 100 ? 256U : pgm_read_byte(mixGains + motor);
  (void)aux; // retained API for the future SD auxiliary mixer
}
#endif // ATmega32U4 gain table


#if defined(__AVR_ATmega32U4__)
  #if AVR_I2S_SPI_TIMING_DEBUG
    #define MIX_WORK_HIGH "sbi %[dbgport], 6\n\t"
    #define MIX_WORK_LOW  "cbi %[dbgport], 6\n\t"
  #else
    // SBI/CBI and two NOPs have identical instruction-cycle cost.
    #define MIX_WORK_HIGH "nop\n\t" "nop\n\t"
    #define MIX_WORK_LOW  "nop\n\t" "nop\n\t"
  #endif
#endif

#if defined(__AVR_ATmega32U4__)
// SD-only IMA ADPCM source.
static AVR_SD_Stream *sdSource;
static uint16_t sdBlocksLeft, sdBlockLeft, sdLastBlockSamples;
static uint8_t sdCode, sdHigh;
static AVR_SD_Stream::Clip sdClip;
// Clip changes are rare. Keep the extra work out of both inlined decode paths.
static void __attribute__((noinline)) sdNextClip() {
  sdClip=sdSource->nextClip(sdClip);
  sdBlocksLeft=sdSource->blocks(sdClip);
  sdLastBlockSamples=sdSource->lastBlockSamples(sdClip); sdBlockLeft=0;
}
static inline __attribute__((always_inline)) bool sdAdvance() {
  if (!sdBlockLeft) {
    if (!sdBlocksLeft) {
      if(sdClip==AVR_SD_Stream::STP) return true; // final sample already decoded
      sdNextClip();
    }
    if (sdSource->available()<4) return false;
    uint8_t lo=sdSource->pop(), hi=sdSource->pop();
    imaPredictor=int16_t(uint16_t(lo)|(uint16_t(hi)<<8));
    imaIndex=sdSource->pop(); (void)sdSource->pop();
    if (imaIndex>88) { sdSource->underrun(); return false; }
    sdBlockLeft=(--sdBlocksLeft) ? 2041U : sdLastBlockSamples;
    sdHigh=0;
  } else {
    if (!sdHigh) {
      if (!sdSource->available()) return false;
      sdCode=sdSource->pop();
      mixDecode(sdCode&15,imaPredictor,imaIndex);
      sdHigh=1;
    } else { mixDecode(sdCode>>4,imaPredictor,imaIndex); sdHigh=0; }
  }
  --sdBlockLeft; return true;
}
extern "C" void avr_i2s_spi_sd_fill() __attribute__((used,noinline));
extern "C" void avr_i2s_spi_sd_fill() { sdSource->pump(); }
extern "C" void avr_i2s_spi_sd_next() __attribute__((used,noinline));
extern "C" void avr_i2s_spi_sd_next() {
  if (sdSource->error()!=AVR_SD_Stream::OK || !mixMotorRequested) {
    mixMotorRunning=false; avr_i2s_spi_mix_exit=1; avr_i2s_spi_ima_sample=0; return;
  }
  if(!sdBlockLeft && !sdBlocksLeft && sdClip==AVR_SD_Stream::STP) {
    mixMotorRunning=false; avr_i2s_spi_mix_exit=1; avr_i2s_spi_ima_sample=0; return;
  }
  const uint16_t phase=uint16_t(imaFraction)+(sdClip==AVR_SD_Stream::IDL?avr_i2s_spi_rc_step:262U);
  imaFraction=uint8_t(phase);
  if (!sdAdvance() || (phase>=512 && !sdAdvance())) {
    sdSource->underrun(); mixMotorRunning=false; avr_i2s_spi_mix_exit=1; avr_i2s_spi_ima_sample=0; return;
  }
  mixMotorOutput();
}
uint8_t AVR_I2S_SPI::motorClip() const { return uint8_t(sdClip); }
void AVR_I2S_SPI::playAdpcmSd(AVR_SD_Stream &source, uint8_t volume, void (*tick)()) {
  if(!running || sampleRate!=7812 || !tick || source.error()!=AVR_SD_Stream::OK || volume>100) return;
  sdSource=&source; sdClip=source.firstClip(); sdBlocksLeft=source.blocks(sdClip); sdLastBlockSamples=source.lastBlockSamples(sdClip);
  sdBlockLeft=0; sdHigh=0;
  mixMotorRequested=mixMotorRunning=true;
  avr_i2s_spi_mix_exit=0;
  imaGain=(uint16_t(volume)*256U+50U)/100U;
  imaFraction=0; avr_i2s_spi_rc_step=262; // 8 kHz source / 7812.5 Hz I2S
  if(!sdAdvance()) { source.underrun(); mixMotorRequested=mixMotorRunning=false; return; }
  mixMotorOutput();
  uint8_t saved=SREG; cli();
  uint8_t shadow=DATA_PORT&~_BV(DATA_BIT); DATA_PORT=shadow;
  AudioSample sample=avr_i2s_spi_ima_sample;
  uint8_t work, stop;
  avr_i2s_spi_rc_tick=tick; avr_i2s_spi_rc_reload=avr_i2s_spi_rc_count=8;
  avr_i2s_spi_rc_late=0; avr_i2s_spi_rc_cutoff=720;
  initTimingDebug();
  asm volatile(
    "1: sbis %[ws], %[wbit]\n\t" "rjmp 1b\n\t"
    "2: sbic %[ws], %[wbit]\n\t" "rjmp 2b\n\t"
    "3: sbic %[pin], %[clk]\n\t" "rjmp 3b\n\t"
    "8:\n\t"
#if AVR_I2S_SPI_PCM16
    "mov %[work], %B[sample]\n\t"
#else
    "mov %[work], %[sample]\n\t"
#endif
    DATA_REFRESH
    ".rept 8\n\t"
    "4: sbis %[pin], %[clk]\n\t" "rjmp 4b\n\t"
    "5: sbic %[pin], %[clk]\n\t" "rjmp 5b\n\t"
    "bst %[work], 7\n\t" "bld %[shadow], %[data]\n\t"
    "out %[port], %[shadow]\n\t" "lsl %[work]\n\t"
    ".endr\n\t"
#if AVR_I2S_SPI_PCM16
    "mov %[work], %A[sample]\n\t"
    ".rept 8\n\t"
    "4: sbis %[pin], %[clk]\n\t" "rjmp 4b\n\t"
    "5: sbic %[pin], %[clk]\n\t" "rjmp 5b\n\t"
    "bst %[work], 7\n\t" "bld %[shadow], %[data]\n\t"
    "out %[port], %[shadow]\n\t" "lsl %[work]\n\t"
    ".endr\n\t"
#endif
    "6: sbis %[pin], %[clk]\n\t" "rjmp 6b\n\t"
    "7: sbic %[pin], %[clk]\n\t" "rjmp 7b\n\t"
    "cbi %[port], %[data]\n\t"
    // DATA is zero for padding. Service one pending IRQ; then re-lock to WS.
    "in %[work], %[ws]\n\t"
    "lds r30, avr_i2s_spi_rc_count\n\t"
    "dec r30\n\t"
    "sts avr_i2s_spi_rc_count, r30\n\t"
    "breq 11f\n\t"
    "sei\n\t" "nop\n\t" "cli\n\t"
    // The IRQ may consume the entire padding. Do not start SPI after WS flips.
    "in %[stop], %[ws]\n\t" "eor %[stop], %[work]\n\t"
    "sbrc %[stop], %[wbit]\n\t" "rjmp 12f\n\t"
    "lds r30, %[counter]\n\t" "lds r31, %[counter]+1\n\t"
    "cpi r30, lo8(650)\n\t" "sbci r31, hi8(650)\n\t"
    "brlo 25f\n\t" "rjmp 12f\n\t"
    "25: ldi %[stop], 1\n\t" "rjmp 26f\n\t"
    "11:\n\t"
    // A pending IRQ wins over the optional foreground callback.
    "in r30, %[tifr0]\n\t"
    "sbrc r30, %[tov0]\n\t" "rjmp 13f\n\t"
    // D4 uses Timer1 input capture. A pending edge must be serviced before
    // any foreground callback, just like Timer0 and the external interrupts.
    "in r30, %[tifr1]\n\t"
    "sbrc r30, %[icf1]\n\t" "rjmp 13f\n\t"
    "in r30, %[eifr]\n\t"
    "in r31, %[eimsk]\n\t" "and r30, r31\n\t" "brne 13f\n\t"
    // TCNT is measured from the start of the current half-frame.
#if USE_TIMER2
    "lds r30, %[counter]\n\t" "lds r31, avr_i2s_spi_rc_cutoff\n\t" "cp r30, r31\n\t" "brsh 13f\n\t"
#else
    "lds r30, %[counter]\n\t" "lds r31, %[counter]+1\n\t"
    "lds %[stop], avr_i2s_spi_rc_cutoff\n\t" "cp r30, %[stop]\n\t"
    "lds %[stop], avr_i2s_spi_rc_cutoff+1\n\t" "cpc r31, %[stop]\n\t" "brsh 13f\n\t"
#endif
    // Use a long jump around the unrolled save/call/restore sequence.
    "rjmp 14f\n\t"
    "13: ldi r30, 1\n\t" "sts avr_i2s_spi_rc_count, r30\n\t"
    "sei\n\t" "nop\n\t" "cli\n\t"
    "rjmp 12f\n\t"
    "14: lds r30, avr_i2s_spi_rc_reload\n\t"
    "sts avr_i2s_spi_rc_count, r30\n\t"
    "clr %[stop]\n\t"
    "26:\n\t"
#if defined(__AVR_ATmega32U4__)
    MIX_WORK_HIGH
#endif
    "push r0\n\t"
    "push r18\n\t"
    "push r19\n\t"
    "push r20\n\t"
    "push r21\n\t"
    "push r22\n\t"
    "push r23\n\t"
    "push r24\n\t"
    "push r25\n\t"
    "push r26\n\t"
    "push r27\n\t"
    "push r30\n\t"
    "push r31\n\t"
    "tst %[stop]\n\t" "breq 27f\n\t"
    "call avr_i2s_spi_sd_fill\n\t" "rjmp 28f\n\t"
    "27: lds r30, avr_i2s_spi_rc_tick\n\t"
    "lds r31, avr_i2s_spi_rc_tick+1\n\t" "icall\n\t"
    "28:\n\t"
    "pop r31\n\t"
    "pop r30\n\t"
    "pop r27\n\t"
    "pop r26\n\t"
    "pop r25\n\t"
    "pop r24\n\t"
    "pop r23\n\t"
    "pop r22\n\t"
    "pop r21\n\t"
    "pop r20\n\t"
    "pop r19\n\t"
    "pop r18\n\t"
    "pop r0\n\t"
#if defined(__AVR_ATmega32U4__)
    MIX_WORK_LOW
#endif
    "12:\n\t"
    // Count work that has already crossed WS (not an exact lost-frame count).
    "in %[stop], %[ws]\n\t" "eor %[stop], %[work]\n\t"
    "sbrs %[stop], %[wbit]\n\t" "rjmp 9f\n\t"
    "lds r30, avr_i2s_spi_rc_late\n\t" "lds r31, avr_i2s_spi_rc_late+1\n\t"
    "adiw r30, 1\n\t" "sts avr_i2s_spi_rc_late, r30\n\t" "sts avr_i2s_spi_rc_late+1, r31\n\t"
    "rjmp 29f\n\t"
    "9: in %[stop], %[ws]\n\t"
    "eor %[stop], %[work]\n\t"
    "sbrs %[stop], %[wbit]\n\t" "rjmp 9b\n\t"
    "29:\n\t"
#if AVR_I2S_SPI_PCM16
    "mov %[work], %B[sample]\n\t"
#else
    "mov %[work], %[sample]\n\t"
#endif
    DATA_REFRESH
    ".rept 8\n\t"
    "4: sbis %[pin], %[clk]\n\t" "rjmp 4b\n\t"
    "5: sbic %[pin], %[clk]\n\t" "rjmp 5b\n\t"
    "bst %[work], 7\n\t" "bld %[shadow], %[data]\n\t"
    "out %[port], %[shadow]\n\t" "lsl %[work]\n\t"
    ".endr\n\t"
#if AVR_I2S_SPI_PCM16
    "mov %[work], %A[sample]\n\t"
    ".rept 8\n\t"
    "4: sbis %[pin], %[clk]\n\t" "rjmp 4b\n\t"
    "5: sbic %[pin], %[clk]\n\t" "rjmp 5b\n\t"
    "bst %[work], 7\n\t" "bld %[shadow], %[data]\n\t"
    "out %[port], %[shadow]\n\t" "lsl %[work]\n\t"
    ".endr\n\t"
#endif
    "6: sbis %[pin], %[clk]\n\t" "rjmp 6b\n\t"
    "7: sbic %[pin], %[clk]\n\t" "rjmp 7b\n\t"
    "cbi %[port], %[data]\n\t"
    // Right padding: decode one or two motor samples. No auxiliary in this trial.
    "in %[work], %[ws]\n\t"
    "push r0\n\t"
    "push r18\n\t"
    "push r19\n\t"
    "push r20\n\t"
    "push r21\n\t"
    "push r22\n\t"
    "push r23\n\t"
    "push r24\n\t"
    "push r25\n\t"
    "push r26\n\t"
    "push r27\n\t"
    "push r30\n\t"
    "push r31\n\t"
    #if defined(__AVR_ATmega32U4__)
    MIX_WORK_HIGH
#endif
    "call avr_i2s_spi_sd_next\n\t"
#if defined(__AVR_ATmega32U4__)
    MIX_WORK_LOW
#endif
    "pop r31\n\t"
    "pop r30\n\t"
    "pop r27\n\t"
    "pop r26\n\t"
    "pop r25\n\t"
    "pop r24\n\t"
    "pop r23\n\t"
    "pop r22\n\t"
    "pop r21\n\t"
    "pop r20\n\t"
    "pop r19\n\t"
    "pop r18\n\t"
    "pop r0\n\t"
#if AVR_I2S_SPI_PCM16
    "lds %A[sample], avr_i2s_spi_ima_sample\n\t"
    "lds %B[sample], avr_i2s_spi_ima_sample+1\n\t"
#else
    "lds %[sample], avr_i2s_spi_ima_sample\n\t"
#endif
    "lds %[stop], avr_i2s_spi_mix_exit\n\t"
    "tst %[stop]\n\t" "brne 15f\n\t"
    // Count work that has already crossed WS (not an exact lost-frame count).
    "in %[stop], %[ws]\n\t" "eor %[stop], %[work]\n\t"
    "sbrs %[stop], %[wbit]\n\t" "rjmp 9f\n\t"
    "lds r30, avr_i2s_spi_rc_late\n\t" "lds r31, avr_i2s_spi_rc_late+1\n\t"
    "adiw r30, 1\n\t" "sts avr_i2s_spi_rc_late, r30\n\t" "sts avr_i2s_spi_rc_late+1, r31\n\t"
    "rjmp 29f\n\t"
    "9: in %[stop], %[ws]\n\t"
    "eor %[stop], %[work]\n\t"
    "sbrs %[stop], %[wbit]\n\t" "rjmp 9b\n\t"
    "29:\n\t"
    "nop\n\t" "nop\n\t" "nop\n\t" "rjmp 8b\n\t"
    "15:\n\t"
    : [shadow] "+&r" (shadow),
      [sample] "+&r" (sample), [work] "=&r" (work), [stop] "=&d" (stop)
    : [tifr0] "I" (_SFR_IO_ADDR(TIFR0)), [tov0] "I" (TOV0),
      [tifr1] "I" (_SFR_IO_ADDR(TIFR1)), [icf1] "I" (ICF1),
      [eifr] "I" (_SFR_IO_ADDR(EIFR)), [eimsk] "I" (_SFR_IO_ADDR(EIMSK)),
#if USE_TIMER2
      [counter] "n" (_SFR_MEM_ADDR(TCNT2)),
#else
      [counter] "n" (_SFR_MEM_ADDR(TCNT3)),
#endif
#if defined(__AVR_ATmega32U4__) && AVR_I2S_SPI_TIMING_DEBUG
      [dbgport] "I" (_SFR_IO_ADDR(PORTE)),
#endif
      [ws] "I" (_SFR_IO_ADDR(WS_REG)), [wbit] "I" (WS_BIT),
      [pin] "I" (_SFR_IO_ADDR(PINB)), [clk] "I" (CLK_BIT),
      [port] "I" (_SFR_IO_ADDR(DATA_PORT)), [data] "I" (DATA_BIT)
    : "r30", "r31", "cc", "memory");
  mixMotorRequested=mixMotorRunning=false;
  DATA_PORT &= ~_BV(DATA_BIT); SREG=saved;
}
#endif
