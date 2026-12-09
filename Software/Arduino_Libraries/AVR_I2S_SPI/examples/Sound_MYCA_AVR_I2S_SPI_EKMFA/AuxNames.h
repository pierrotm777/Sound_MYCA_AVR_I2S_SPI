#pragma once
#include <stdint.h>
#include <string.h>
// Native FAT 8.3 name, exactly 9_ or 10_..16_ followed by a nonempty label and .WAV.
static inline uint8_t auxFileBit(const char *n,uint8_t attr) {
  if(attr&0x10) return 0;
  uint8_t i;
  if(n[0]=='9' && n[1]=='_') { i=0; n+=2; }
  else if(n[0]=='1' && n[1]>='0' && n[1]<='6' && n[2]=='_') { i=n[1]-'0'+1; n+=3; }
  else return 0;
  const char *dot=strchr(n,'.');
  if(!dot || dot==n || strcmp(dot,".WAV")) return 0;
  return uint8_t(1U<<i);
}
