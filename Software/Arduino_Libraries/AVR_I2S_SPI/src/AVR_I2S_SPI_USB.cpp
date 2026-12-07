#include "AVR_I2S_SPI.h"
#include <avr/interrupt.h>

#if defined(__AVR_ATmega32U4__) && defined(USBCON)
static bool usbResumePending = false;
static uint32_t usbResumeSince = 0;
#endif

void AVR_I2S_SPI::suspendUSB() {
#if defined(__AVR_ATmega32U4__) && defined(USBCON)
  usbResumePending = false;
  uint8_t irqState = SREG; cli();
  UDIEN = 0;
  for (uint8_t i=0; i<7; ++i) { UENUM=i; UEIENX=0; }
  UDCON |= _BV(DETACH);
  USBCON &= ~_BV(USBE);
  SREG=irqState;
#endif
}

void AVR_I2S_SPI::resumeUSB() {
#if defined(__AVR_ATmega32U4__) && defined(USBCON)
  usbResumePending = false;
  sei();
  delay(250);
  USBDevice.attach();
#endif
}

void AVR_I2S_SPI::resumeUSBAsync() {
#if defined(__AVR_ATmega32U4__) && defined(USBCON)
  sei();
  usbResumeSince = millis();
  usbResumePending = true;
#endif
}

bool AVR_I2S_SPI::serviceUSB() {
#if defined(__AVR_ATmega32U4__) && defined(USBCON)
  if (usbResumePending) {
    if ((uint32_t)(millis() - usbResumeSince) < 250UL) return false;
    usbResumePending = false;
    USBDevice.attach();
  }
#endif
  return true;
}
