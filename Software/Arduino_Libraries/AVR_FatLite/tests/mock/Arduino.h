#pragma once
#include <stdint.h>
#define _BV(n) (1U<<(n))
#define PB5 5
extern uint8_t PORTB;
uint32_t millis();
#define HIGH 1
#define LOW 0
#define OUTPUT 1
void digitalWrite(uint8_t,uint8_t);
void pinMode(uint8_t,uint8_t);
void delay(uint32_t);
