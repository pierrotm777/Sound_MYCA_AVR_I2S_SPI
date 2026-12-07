#include <Rcul.h>
#include <RcRxSerial.h>
#include <RculPWMFastRead.h>

#if defined(__AVR_ATmega32U4__)
#define RC_MOTOR_PIN 0
#define RCUL_PIN     1
#else
#define RC_MOTOR_PIN 2
#define RCUL_PIN     3
#endif

RculPWMFastRead RcPwmInputMotor;
RculPWMFastRead RcPwmInputRcul;
RcRxSerial MyRcRxSerial(&RcPwmInputRcul, RC_RX_SERIAL_NO_FILTER, 0, 0);

void setup()
{
  Serial.begin(115200);
  if (RcPwmInputMotor.attach(RC_MOTOR_PIN) < 0 ||
      RcPwmInputRcul.attach(RCUL_PIN) < 0) {
    Serial.println(F("RC attach failed"));
    while (1) {}
  }
  Serial.println(F("Ready"));
}

void loop()
{
  static uint8_t RxMsg[6];
  if (RcPwmInputMotor.available()) {
    Serial.print(F("PWM=")); Serial.println(RcPwmInputMotor.width_us());
  }
  uint8_t RxMsgAttr = MyRcRxSerial.msgAvailable((char *)RxMsg, sizeof(RxMsg));
  if (RxMsgAttr && RcRxSerial::msgChecksumIsValid((char *)RxMsg, RxMsgAttr)) {
    Serial.print(F("RCUL: "));
    Serial.println(RxMsg[0], HEX);
  }
}
