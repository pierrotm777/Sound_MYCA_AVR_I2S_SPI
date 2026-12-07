#include "RculPWMFastRead.h"
#include <avr/io.h>
#include <avr/interrupt.h>
#include <util/atomic.h>

/* Same Timer0 overflow counter and pending-overflow rule as Arduino micros().
   Assumes the standard Arduino AVR Timer0 time base, prescaler 64.
   The caller must have interrupts masked. */
extern volatile unsigned long timer0_overflow_count;
static const uint8_t TICK_US = 64UL / (F_CPU / 1000000UL);
static_assert(F_CPU >= 1000000UL && F_CPU <= 64000000UL && TICK_US > 0,
              "Unsupported Arduino Timer0 clock");

static inline __attribute__((always_inline)) uint32_t readTicks()
{
  uint32_t overflows = timer0_overflow_count;
  uint8_t ticks = TCNT0;
  if ((TIFR0 & _BV(TOV0)) && ticks < 255) ++overflows;
  return (overflows << 8) | ticks;
}

#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328PB__)
#define EXT_COUNT 2
#else
#define EXT_COUNT 8
#endif
#if defined(__AVR_ATmega328PB__)
#define PC_GROUPS 4
#elif defined(__AVR_ATmega32U4__)
#define PC_GROUPS 1
#else
#define PC_GROUPS 3
#endif

/* One pointer per external interrupt; only PCINT groups need a list. */
static RculPWMFastRead * volatile extOwner[EXT_COUNT] = {};
static RculPWMFastRead * volatile pcHead[PC_GROUPS] = {};
#if defined(__AVR_ATmega32U4__)
static RculPWMFastRead * volatile icpOwner = 0;
static uint16_t icpStart = 0;
#define ICP_ROUTE 16
#endif

static int8_t externalNumber(volatile uint8_t *reg, uint8_t mask)
{
#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328PB__)
  if (reg == &PIND) {
    if (mask == _BV(2)) return 0;
    if (mask == _BV(3)) return 1;
  }
#else
  if (reg == &PIND) {
    for (uint8_t i = 0; i < 4; ++i) if (mask == _BV(i)) return i;
  }
#if defined(__AVR_ATmega32U4__)
  if (reg == &PINE && mask == _BV(6)) return 6;
#else
  if (reg == &PINE) {
    for (uint8_t i = 4; i < 8; ++i) if (mask == _BV(i)) return i;
  }
#endif
#endif
  return -1;
}

/* Use physical AVR port mapping, not Arduino interrupt numbering.
   This also supports MiniCore's additional 328PB pins. */
static int8_t pinChangeNumber(volatile uint8_t *reg, uint8_t mask, uint8_t &pcMask)
{
  pcMask = mask;
  if (reg == &PINB) return 0;
#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328PB__)
  if (reg == &PINC && !(mask & 0x80)) return 1;
  if (reg == &PIND) return 2;
#if defined(__AVR_ATmega328PB__)
  if (reg == &PINE && (mask & 0x0F)) return 3;
#endif
#elif defined(__AVR_ATmega2560__)
  if (reg == &PINE && mask == _BV(0)) return 1;
  if (reg == &PINJ && !(mask & 0x80)) { pcMask = mask << 1; return 1; }
  if (reg == &PINK) return 2;
#endif
  return -1;
}

static volatile uint8_t *pcMaskRegister(uint8_t group)
{
  switch (group) {
    case 0: return &PCMSK0;
#if defined(PCMSK1)
    case 1: return &PCMSK1;
#endif
#if defined(PCMSK2)
    case 2: return &PCMSK2;
#endif
#if defined(PCMSK3)
    case 3: return &PCMSK3;
#endif
    default: return 0;
  }
}

RculPWMFastRead::RculPWMFastRead(uint8_t Inv)
  : _Next(0), _InputReg(0), _Pin(0xFF), _Mask(0), _Inv(!!Inv),
    _Route(0xFF), _PcMask(0), _LastPinState(0), _HaveStart(0),
    _Min_us(600), _Max_us(2400), _StartTicks(0), _LastTicks(0),
    _Width_us(1500), _Available(0)
{
}

int8_t RculPWMFastRead::attach(uint8_t Pin, uint16_t PulseMin_us, uint16_t PulseMax_us)
{
  if (Pin >= NUM_DIGITAL_PINS || PulseMin_us > PulseMax_us) return -1;
  const uint8_t port = digitalPinToPort(Pin);
  if (port == NOT_A_PIN) return -1;
  volatile uint8_t *reg = portInputRegister(port);
  const uint8_t mask = digitalPinToBitMask(Pin);
  if (!reg || !mask) return -1;
#if defined(__AVR_ATmega32U4__)
  const bool icp = (F_CPU == 16000000UL || F_CPU == 8000000UL) &&
                   reg == &PIND && mask == _BV(PD4);
#else
  const bool icp = false;
#endif
  const int8_t ext = externalNumber(reg, mask);
  uint8_t pcMask = 0;
  const int8_t group = ext < 0 ? pinChangeNumber(reg, mask, pcMask) : -1;
  if (!icp && ext < 0 && (group < 0 || !pcMaskRegister(group))) return -1;

  int8_t ret = -1;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    /* Reject a second reader on the same physical pin, including aliases. */
    bool occupied = false;
#if defined(__AVR_ATmega32U4__)
    if (icp) occupied = icpOwner && icpOwner != this;
    else
#endif
    if (ext >= 0) {
      occupied = extOwner[ext] && extOwner[ext] != this;
    } else {
      for (RculPWMFastRead *p = pcHead[group]; p; p = p->_Next) {
        if (p != this && p->_PcMask == pcMask) { occupied = true; break; }
      }
    }
    if (!occupied) {
      detach();
      _Pin = Pin;
      _InputReg = reg;
      _Mask = mask;
      _Min_us = PulseMin_us;
      _Max_us = PulseMax_us;
      _Available = 0;
      _HaveStart = 0;
      _StartTicks = 0;
      _LastTicks = readTicks();
      _Width_us = 1500;
      /* INPUT_PULLUP via registers; no Arduino GPIO functions. */
      *portModeRegister(port) &= ~mask;
      *portOutputRegister(port) |= mask;
      _LastPinState = *reg & mask;
#if defined(__AVR_ATmega32U4__)
      if (icp) {
        _Route = ICP_ROUTE;
        TIMSK1 = 0; TCCR1A = 0; TCCR1B = 0; TCCR1C = 0; TCNT1 = 0;
        // Force capture source to ICP1, not the analog comparator.
        ACSR = (ACSR & ~(_BV(ACIC) | _BV(ACI)));
        DIDR2 &= ~_BV(ADC8D); // Enable the digital input buffer on PD4.
        // Wait for the leading edge (rising for normal, falling for inverted).
        TCCR1B = _BV(CS11) | (_Inv ? 0 : _BV(ICES1));
        icpOwner = this;
        TIFR1 = _BV(ICF1);
        TIMSK1 = _BV(ICIE1);
      } else
#endif
      if (ext >= 0) {
        _Route = ext;
        EIMSK &= ~_BV(ext);
        if (ext < 4) {
          const uint8_t shift = 2 * ext;
          EICRA = (EICRA & ~(3U << shift)) | (1U << shift); // CHANGE
        }
#if defined(EICRB)
        else {
          const uint8_t shift = 2 * (ext - 4);
          EICRB = (EICRB & ~(3U << shift)) | (1U << shift);
        }
#endif
        extOwner[ext] = this;
        EIFR = _BV(ext); // write one to clear only this flag
        EIMSK |= _BV(ext);
      } else {
        _Route = 8 + group;
        _PcMask = pcMask;
        volatile uint8_t *msk = pcMaskRegister(group);
        if (!pcHead[group]) PCIFR = _BV(group);
        _Next = pcHead[group];
        pcHead[group] = this;
        *msk |= pcMask;
        PCICR |= _BV(group);
      }
      ret = 1;
    }
  }
  return ret;
}

void RculPWMFastRead::detach(void)
{
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
#if defined(__AVR_ATmega32U4__)
    if (_Route == ICP_ROUTE) {
      TIMSK1 &= ~_BV(ICIE1); TCCR1B = 0; TIFR1 = _BV(ICF1); icpOwner = 0;
    } else
#endif
    if (_Route < EXT_COUNT) {
      EIMSK &= ~_BV(_Route);
      EIFR = _BV(_Route);
      extOwner[_Route] = 0;
    } else if (_Route >= 8 && _Route < 8 + PC_GROUPS) {
      const uint8_t group = _Route - 8;
      volatile uint8_t *msk = pcMaskRegister(group);
      *msk &= ~_PcMask;
      if (pcHead[group] == this) pcHead[group] = _Next;
      else {
        for (RculPWMFastRead *p = pcHead[group]; p; p = p->_Next) {
          if (p->_Next == this) { p->_Next = _Next; break; }
        }
      }
      if (!pcHead[group]) { PCICR &= ~_BV(group); PCIFR = _BV(group); }
    }
    _Next = 0;
    _InputReg = 0;
    _Pin = _Route = 0xFF;
    _Available = _HaveStart = 0;
  }
}

/* One atomic snapshot, no retry loop, and SREG is restored even if the caller
   already had interrupts disabled (AVR_I2S critical windows). */
uint8_t RculPWMFastRead::isSynchro(uint8_t ClientIdx)
{
  if (ClientIdx > 7) return 0;
  const uint8_t mask = RCUL_CLIENT_MASK(ClientIdx);
  uint8_t ret;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    ret = _Available & mask;
    _Available &= ~mask;
  }
  return !!ret;
}

uint8_t RculPWMFastRead::available(uint8_t ClientIdx)
{
  if (ClientIdx > 7) return 0;
  const uint8_t mask = RCUL_CLIENT_MASK(ClientIdx);
  uint8_t ready;
  uint16_t width = 0;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    ready = _Available & mask;
    if (ready) { _Available &= ~mask; width = _Width_us; }
  }
  return ready && width >= _Min_us && width <= _Max_us;
}

uint16_t RculPWMFastRead::width_us(void)
{
  uint16_t width;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { width = _Width_us; }
  return width;
}

uint32_t RculPWMFastRead::start_us(void)
{
  uint32_t ticks;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { ticks = _StartTicks; }
  return ticks * TICK_US;
}

uint8_t RculPWMFastRead::timeout(uint8_t TimeoutMs, uint8_t *State)
{
  if (!_InputReg) return 0;
  uint32_t now, last;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = readTicks(); last = _LastTicks; }
  const uint32_t limit = ((uint32_t)TimeoutMs * 1000UL + TICK_US - 1) / TICK_US;
  if ((uint32_t)(now - last) < limit) return 0;
  if (State) *State = !!(*_InputReg & _Mask);
  return 1;
}

/* Critical path: no GPIO API, no micros(), no millis(), no list for INTn.
   The 16-bit subtraction and multiplication preserve the original uint16_t
   pulse-width wrap semantics. The full timestamp is retained for start_us(). */
inline __attribute__((always_inline)) void RculPWMFastRead::capture(uint8_t state, uint32_t ticks)
{
  if (state == _LastPinState) return;
  _LastPinState = state;
  if ((!!state) ^ _Inv) {
    _StartTicks = ticks;
    _HaveStart = 1;
  } else if (_HaveStart) {
    const uint16_t elapsed = (uint16_t)ticks - (uint16_t)_StartTicks;
    _Width_us = (uint16_t)(elapsed * TICK_US);
    _LastTicks = ticks;
    _HaveStart = 0;
    _Available = 0xFF;
  }
}

#if defined(__AVR_ATmega32U4__)
inline __attribute__((always_inline)) void RculPWMFastRead::inputCaptureISR()
{
  const uint16_t captured = ICR1; // Hardware timestamp, independent of ISR delay.
  const bool rising = TCCR1B & _BV(ICES1);
  TCCR1B ^= _BV(ICES1); // Select the next edge immediately.
  TIFR1 = _BV(ICF1);   // Datasheet: clear flag after changing edge selection.
  RculPWMFastRead *p = icpOwner;
  if (!p) return;
  // Timer0 timestamp for the public API/timeout; pulse width uses ONLY ICR1.
  const uint16_t delayTicks = (uint16_t)(TCNT1 - captured);
  const uint32_t ticks = readTicks() - (delayTicks >> 3); // Timer1 /8, Timer0 /64
  if (rising != bool(p->_Inv)) {
    icpStart = captured;
    p->_StartTicks = ticks;
    p->_HaveStart = 1;
  } else if (p->_HaveStart) {
    p->_HaveStart = 0;
    // Reject a stuck signal/missed edge across a Timer1 wrap.
    if ((uint32_t)(ticks - p->_StartTicks) > (uint32_t)p->_Max_us / TICK_US + 2) return;
    const uint16_t elapsed = (uint16_t)(captured - icpStart);
    p->_Width_us = F_CPU == 16000000UL ? (elapsed + 1U) >> 1 : elapsed;
    p->_LastTicks = ticks;
    p->_Available = 0xFF;
  }
}
ISR(TIMER1_CAPT_vect) { RculPWMFastRead::inputCaptureISR(); }
#endif

inline __attribute__((always_inline)) void RculPWMFastRead::externalISR(uint8_t irq)
{
  RculPWMFastRead *p = extOwner[irq];
  if (p) {
    const uint8_t state = *p->_InputReg & p->_Mask;
    p->capture(state, readTicks());
  }
}

inline __attribute__((always_inline)) void RculPWMFastRead::pinChangeISR(uint8_t group)
{
  const uint32_t ticks = readTicks();
  /* A shared hardware PCINT vector cannot identify a pin on its own.
     Only the readers of this group are visited, and only changed pins decoded. */
  for (RculPWMFastRead *p = pcHead[group]; p; p = p->_Next) {
    p->capture(*p->_InputReg & p->_Mask, ticks);
  }
}

uint8_t RculPWMFastRead::RculIsSynchro(uint8_t ClientIdx) { return available(ClientIdx); }
uint16_t RculPWMFastRead::RculGetWidth_us(uint8_t Ch) { (void)Ch; return width_us(); }
void RculPWMFastRead::RculSetWidth_us(uint16_t Width_us, uint8_t Ch) { (void)Width_us; (void)Ch; }

/* Native vectors: do not link another external/PCINT vector owner.
   No Arduino attachInterrupt() dispatch layer. */
ISR(INT0_vect) { RculPWMFastRead::externalISR(0); }
ISR(INT1_vect) { RculPWMFastRead::externalISR(1); }
#if defined(INT2_vect)
ISR(INT2_vect) { RculPWMFastRead::externalISR(2); }
#endif
#if defined(INT3_vect)
ISR(INT3_vect) { RculPWMFastRead::externalISR(3); }
#endif
#if defined(INT4_vect)
ISR(INT4_vect) { RculPWMFastRead::externalISR(4); }
#endif
#if defined(INT5_vect)
ISR(INT5_vect) { RculPWMFastRead::externalISR(5); }
#endif
#if defined(INT6_vect)
ISR(INT6_vect) { RculPWMFastRead::externalISR(6); }
#endif
#if defined(INT7_vect)
ISR(INT7_vect) { RculPWMFastRead::externalISR(7); }
#endif
ISR(PCINT0_vect) { RculPWMFastRead::pinChangeISR(0); }
#if defined(PCINT1_vect)
ISR(PCINT1_vect) { RculPWMFastRead::pinChangeISR(1); }
#endif
#if defined(PCINT2_vect)
ISR(PCINT2_vect) { RculPWMFastRead::pinChangeISR(2); }
#endif
#if defined(PCINT3_vect)
ISR(PCINT3_vect) { RculPWMFastRead::pinChangeISR(3); }
#endif
