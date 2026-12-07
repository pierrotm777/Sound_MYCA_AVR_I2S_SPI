#ifndef RculPWMFastRead_H
#define RculPWMFastRead_H

/* RculPWMFastRead: AVR-only non-blocking RC pulse reader.
   Application API compatible with RculPWMRead and Rcul (RC Navy).
   Native external interrupts and pin-change interrupts; no TinyPinChange.
   The Arduino Timer0 time base is read, never reconfigured.
   On ATmega32U4, PD4/ICP1 additionally owns Timer1 in normal mode. */
#include <Arduino.h>
#include <Rcul.h>
#include <stdint.h>

#if !defined(__AVR_ATmega328P__) && !defined(__AVR_ATmega328PB__) && !defined(__AVR_ATmega2560__) && !defined(__AVR_ATmega32U4__)
#error RculPWMFastRead supports ATmega328P, ATmega328PB, ATmega2560 and ATmega32U4 only
#endif

#define RculPWMFastRead_IN_VERSION   1
#define RculPWMFastRead_IN_REVISION  1
#define RculPWMFastRead_IN_PATCH     0

class RculPWMFastRead : public Rcul
{
  public:
    RculPWMFastRead(uint8_t Inv = 0);
    int8_t   attach(uint8_t Pin, uint16_t PulseMin_us = 600, uint16_t PulseMax_us = 2400);
    void     detach(void);
    uint8_t  available(uint8_t ClientIdx = 7);
    uint8_t  isSynchro(uint8_t ClientIdx = 7);
    uint8_t  timeout(uint8_t TimeoutMs, uint8_t *State);
    uint16_t width_us(void);
    uint32_t start_us(void);
    /* Rcul support */
    virtual uint8_t  RculIsSynchro(uint8_t ClientIdx = RCUL_DEFAULT_CLIENT_IDX);
    virtual uint16_t RculGetWidth_us(uint8_t Ch);
    virtual void     RculSetWidth_us(uint16_t Width_us, uint8_t Ch = RCUL_NO_CH);

    /* Internal vector entry points, not application calls. */
#if defined(__AVR_ATmega32U4__)
    static inline __attribute__((always_inline)) void inputCaptureISR();
#endif
    static inline __attribute__((always_inline)) void externalISR(uint8_t irq);
    static inline __attribute__((always_inline)) void pinChangeISR(uint8_t group);

  private:
    inline __attribute__((always_inline)) void capture(uint8_t state, uint32_t ticks);
    RculPWMFastRead(const RculPWMFastRead&) = delete;
    RculPWMFastRead& operator=(const RculPWMFastRead&) = delete;
    RculPWMFastRead *_Next;
    volatile uint8_t *_InputReg;
    uint8_t _Pin;
    uint8_t _Mask;
    uint8_t _Inv;
    uint8_t _Route;   // 0..7 = INTn; 8..11 = PCINT group
    uint8_t _PcMask;
    uint8_t _LastPinState;
    uint8_t _HaveStart;
    uint16_t _Min_us;
    uint16_t _Max_us;
    volatile uint32_t _StartTicks;
    volatile uint32_t _LastTicks;
    volatile uint16_t _Width_us;
    volatile uint8_t _Available;
};

/* French API aliases, as in RculPWMRead. */
#define attache     attach
#define disponible  available
#define largeur_us  width_us

#endif
