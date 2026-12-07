#include "Arduino.h"
#include <RculRxSerialFast.h>
/*
 Original RcRxSerial: by RC Navy (2012)
 RculRxSerialFast V1.0.1: separate portable adaptation, optimized pulse classification and ATmega state.
 English: by RC Navy (2012)
 =======
 <RculRxSerialFast>: a library to build an unidirectionnal serial port through RC Transmitter/Receiver.
 http://p.loussouarn.free.fr
 V1.0: (07/11/2022) initial release
 
 Francais: code original par RC Navy (2012)
 ========
 <RculRxSerialFast>: une bibliotheque pour construire un port serie unidirectionnel a travers un Emetteur/Recepteur RC.
 http://p.loussouarn.free.fr
 V1.0: (07/11/2022) release initiale
*/

/*
NIBBLE_WIDTH_US
  <--->
 996                                                                     2004
  |-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|-+-|
    0   1   2   3   4   5   6   7   8   9   A   B   C   D   E   F   R   I
    <--->
    |   |                                                               |
  1024 1080                                                           1976
INTER_NIBBLE
*/
enum {NIBBLE_0=0, NIBBLE_1, NIBBLE_2, NIBBLE_3, NIBBLE_4, NIBBLE_5, NIBBLE_6, NIBBLE_7, NIBBLE_8, NIBBLE_9, NIBBLE_A, NIBBLE_B, NIBBLE_C, NIBBLE_D, NIBBLE_E, NIBBLE_F, NIBBLE_R, NIBBLE_I, NIBBLE_NB};

#define NEUTRAL_WIDTH_US          1500
#define NIBBLE_WIDTH_US           56
#define FULL_EXCURSION_US         (NIBBLE_WIDTH_US * NIBBLE_NB)
#define PULSE_MIN_US              (NEUTRAL_WIDTH_US - (FULL_EXCURSION_US / 2))
#define PULSE_MAX_US              (NEUTRAL_WIDTH_US + (FULL_EXCURSION_US / 2))

#define PULSE_MIN(NibbleIdx)      (PULSE_MIN_US + ((NibbleIdx) * NIBBLE_WIDTH_US))
#define PULSE_MAX(NibbleIdx)      (PULSE_MIN((NibbleIdx)) + NIBBLE_WIDTH_US)
#define PULSE_MIN_MAX(NibbleIdx)  {PULSE_MIN(NibbleIdx), PULSE_MAX(NibbleIdx)}

typedef struct {
  boolean Available;
  boolean Nibble;
  char    Char;
}RcMsgRxSt_t;

#if RCUL_RX_SERIAL_FAST_ATMEGA
static inline __attribute__((always_inline)) int8_t PulseWithToNibbleIdx(uint16_t PulseWidth);
#else
static int8_t PulseWithToNibbleIdx(uint16_t PulseWidth);
#endif

/*************************************************************************
                              GLOBAL VARIABLES
*************************************************************************/
/* Constructor */
RculRxSerialFast::RculRxSerialFast(Rcul *Rcul, uint8_t Filter, uint8_t Ch /*= RCUL_NO_CH*/, uint8_t ClientIdx /*= RCUL_DEFAULT_CLIENT_IDX*/)
{
#if RCUL_RX_SERIAL_FAST_ATMEGA
  _Nibble.Filter = Filter & 3;
#else
  _Nibble.Filter = Filter;
#endif
  reassignRculSrc(Rcul, Ch, ClientIdx);
}

void RculRxSerialFast::reassignRculSrc(Rcul *Rcul, uint8_t Ch /*= RCUL_NO_CH*/, uint8_t ClientIdx /*= RCUL_DEFAULT_CLIENT_IDX*/)
{
  _Rcul = Rcul;
  _rcSrc.Ch = Ch;
  _rcSrc.ClientIdx = ClientIdx;
  _available = 0;
  _Nibble.Phase = 0;
  _Nibble.MsnPending = 0;
  _Nibble.PrevIdx = NIBBLE_NB;
  _Nibble.PrevValid = NIBBLE_I;
  _Nibble.Available = 0;
  _Char = 0;
  _MsgLen = 0;
}

void RculRxSerialFast::setFilter(uint8_t Filter)
{
#if RCUL_RX_SERIAL_FAST_ATMEGA
  _Nibble.Filter = Filter & 3;
#else
  _Nibble.Filter = Filter;
#endif
}

#define RX_SERIAL_IDLE_NIBBLE_AVAILABLE  (1 << 0)
#define RX_SERIAL_CHAR_AVAILABLE         (1 << 1)

uint8_t RculRxSerialFast::somethingAvailable(void)
{
  uint8_t Ret = 0;
  int8_t NibbleIdx; /* Shall be signed */

  if(_Rcul) /* In case _Rcul is NULL */
  {
    if(_Rcul->RculIsSynchro(_rcSrc.ClientIdx))
    {
      _LastWidth_us = _Rcul->RculGetWidth_us(_rcSrc.Ch);
      _Nibble.Available = 1;
      NibbleIdx = PulseWithToNibbleIdx(_LastWidth_us);
      if(NibbleIdx >= 0)
      {
        if(NibbleIdx != _Nibble.PrevIdx)
        {
          _Nibble.PrevIdx = NibbleIdx;
          _Nibble.SameCnt = 0;
        }
#if RCUL_RX_SERIAL_FAST_ATMEGA
        // Preserve the original 3-bit counter wrap (including long repeated symbols).
        _Nibble.SameCnt = (_Nibble.SameCnt + 1) & 7;
#else
        _Nibble.SameCnt++;
#endif
        if(_Nibble.SameCnt == (_Nibble.Filter + 1)) /* == and not >= to avoid repeating the redundant character */
        {
          /* OK, Nibble valid */
#if RCUL_RX_SERIAL_FAST_ATMEGA
          uint8_t Itself = (NibbleIdx == NIBBLE_R) ? _Nibble.PrevValid : (uint8_t)NibbleIdx;
          _Nibble.Itself = Itself;
          _Nibble.PrevValid = Itself;
          if(Itself == NIBBLE_I)
          {
            Ret = RX_SERIAL_IDLE_NIBBLE_AVAILABLE;
            _Nibble.Phase = 0; /* Idle -> Re-Synch */
          }
          else
          {
            if(!_Nibble.Phase)
            {
              _Char = (Itself << 4);  /* MSN first */
              _Nibble.MsnPending = 1;
              _Nibble.Phase = 1;
            }
            else
            {
              _Char |= Itself;  /* LSN */
              _Nibble.MsnPending = 0;
              Ret = RX_SERIAL_CHAR_AVAILABLE;
              _available = 1;
              _Nibble.Phase = 0;
            }
          }
#else
          if(NibbleIdx == NIBBLE_R)
          {
            _Nibble.Itself = _Nibble.PrevValid; /* Previous nibble is repeated */
          }
          else
          {
            _Nibble.Itself = NibbleIdx;
          }
          _Nibble.PrevValid = _Nibble.Itself;
          if(_Nibble.Itself == NIBBLE_I)
          {
            Ret = RX_SERIAL_IDLE_NIBBLE_AVAILABLE;
            _Nibble.Phase = 0; /* Idle -> Re-Synch */
          }
          else
          {
            if(!_Nibble.Phase)
            {
              _Char = (_Nibble.Itself << 4);  /* MSN first */
              _Nibble.MsnPending = 1;
            }
            else
            {
              _Char |= _Nibble.Itself;  /* LSN */
              _Nibble.MsnPending = 0;
              Ret = RX_SERIAL_CHAR_AVAILABLE;
              _available = 1;
            }
            _Nibble.Phase = !_Nibble.Phase;
          }
#endif
        }
      }
    }
  }
  return(Ret);
}

uint8_t RculRxSerialFast::available()
{
  somethingAvailable();
  return(_available);
}

uint8_t RculRxSerialFast::msgAvailable(char *RxBuf, uint8_t RxBufMaxLen)
{
  uint8_t Ret = 0;

  switch(somethingAvailable())
  {
    case RX_SERIAL_IDLE_NIBBLE_AVAILABLE:
    if(_Nibble.MsnPending)
    {
        if(_MsgLen < RxBufMaxLen)
        {
            RxBuf[_MsgLen] = _Char; /* Store the_Char containing the Most Significant Nibble */
            Ret = RC_RX_SERIAL_PENDING_NIBBLE_INDICATOR | _MsgLen; /* End of Message: Most Significant Nibble indicator armed */
        }
        _MsgLen = 0;   /* Re-init */
        _Nibble.MsnPending = 0;
    }
    else
    {
        if(_MsgLen)
        {
            Ret = _MsgLen; /* End of Message */
            _MsgLen = 0;   /* Re-init */
        }
    }
    break;
    
    case RX_SERIAL_CHAR_AVAILABLE:
    if(_MsgLen < RxBufMaxLen)
    {
      RxBuf[_MsgLen++] = _Char;
    }
    else
    {
      Ret = 0; /* Message too long! */
      _MsgLen = 0;
    }
    break;
  }
  return(Ret);
}

uint8_t RculRxSerialFast::read()
{
   _available = 0;
   return(_Char);
}

uint8_t RculRxSerialFast::nibbleAvailable() /* Only for calibration purpose */
{
  return(_Nibble.Available);
}

uint16_t RculRxSerialFast::lastWidth_us() /* Only for calibration purpose */
{
  _Nibble.Available = 0;
  return(_LastWidth_us);
}

uint8_t RculRxSerialFast::msgChecksumIsValid(char *Msg, uint8_t MsgAttr)
{
  uint8_t RxMsgByteLen, RxMsgNibbleLen, Idx, RxMsgChecksum, ComputedChecksum = 0;

  RxMsgByteLen   = (MsgAttr & ~RC_RX_SERIAL_PENDING_NIBBLE_INDICATOR);
  RxMsgNibbleLen = (RxMsgByteLen * 2);
  if(MsgAttr & RC_RX_SERIAL_PENDING_NIBBLE_INDICATOR)
  {
    RxMsgNibbleLen ++;
  }
#if 0
Serial.print(F("RxMsgByteLen="));Serial.print(RxMsgByteLen);Serial.print(F(" RxMsgNibbleLen="));Serial.println(RxMsgNibbleLen);
for(uint8_t Idx = 0; Idx < ((RxMsgNibbleLen + 1) /  2); Idx++)
{
  Serial.println((uint8_t)Msg[Idx], HEX);
}
#endif
  /* Extract received checksum */
  if(RxMsgNibbleLen & 1)
  {
    RxMsgChecksum = ( ((Msg[RxMsgByteLen - 1] & 0x0F) << 4) | ((Msg[RxMsgByteLen] & 0xF0) >> 4) );
  }
  else
  {
    RxMsgChecksum = Msg[RxMsgByteLen - 1];
  }
  /* Compute checksum */
  for(Idx = 0; Idx < (RxMsgByteLen - 1); Idx++)
  {
    ComputedChecksum ^= Msg[Idx];
  }
  if(RxMsgNibbleLen & 1)
  {
    ComputedChecksum ^= (Msg[Idx] & 0xF0);
  }
  ComputedChecksum ^= 0x55;
  
  return(RxMsgChecksum == ComputedChecksum);
}

//========================================================================================================================
// PRIVATE FUNCTIONS
//========================================================================================================================
#if RCUL_RX_SERIAL_FAST_ATMEGA
static inline __attribute__((always_inline)) int8_t PulseWithToNibbleIdx(uint16_t PulseWidth)
#else
static int8_t PulseWithToNibbleIdx(uint16_t PulseWidth)
#endif
{
  // Original table uses inclusive endpoints: shared boundary belongs to lower symbol.
  if(PulseWidth < PULSE_MIN_US || PulseWidth > PULSE_MAX_US) return -1;
  if(PulseWidth > PULSE_MAX(NIBBLE_F))
    return (PulseWidth <= PULSE_MAX(NIBBLE_R)) ? NIBBLE_R : NIBBLE_I;
  if(PulseWidth <= PULSE_MAX(NIBBLE_0)) return NIBBLE_0;

  PulseWidth -= (PULSE_MIN_US + 1);
  uint8_t Idx = 0;
  if(PulseWidth >= 8 * NIBBLE_WIDTH_US) { PulseWidth -= 8 * NIBBLE_WIDTH_US; Idx += 8; }
  if(PulseWidth >= 4 * NIBBLE_WIDTH_US) { PulseWidth -= 4 * NIBBLE_WIDTH_US; Idx += 4; }
  if(PulseWidth >= 2 * NIBBLE_WIDTH_US) { PulseWidth -= 2 * NIBBLE_WIDTH_US; Idx += 2; }
  if(PulseWidth >= NIBBLE_WIDTH_US)     { Idx += 1; }
  return Idx;
}
