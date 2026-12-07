#include "AVR_SD_SPI.h"
static uint8_t xfer(uint8_t v=0xff) { return SPI.transfer(v); }
void AVR_SD_SPI::release() { digitalWrite(cs_,HIGH); xfer(); }
uint8_t AVR_SD_SPI::command(uint8_t cmd,uint32_t arg) {
  release(); digitalWrite(cs_,LOW);
  uint32_t start=millis();
  while(xfer()!=0xff) if(uint32_t(millis()-start)>=250) return 0xff;
  xfer(0x40|cmd); xfer(arg>>24); xfer(arg>>16); xfer(arg>>8); xfer(arg);
  xfer(cmd==0?0x95:cmd==8?0x87:0x01);
  for(uint8_t i=0;i<10;i++) { uint8_t r=xfer(); if(!(r&0x80)) return r; }
  return 0xff;
}
bool AVR_SD_SPI::begin() {
  ready_=false; highCapacity_=false; error_=OK;
  digitalWrite(cs_,HIGH); pinMode(cs_,OUTPUT); SPI.begin();
  SPI.beginTransaction(SPISettings(250000,MSBFIRST,SPI_MODE0));
  delay(10); for(uint8_t i=0;i<10;i++) xfer();
  uint32_t start=millis(); uint8_t r;
  do { r=command(0,0); } while(r!=1 && uint32_t(millis()-start)<1000);
  if(r!=1) { release(); SPI.endTransaction(); return fail(RESET); }
  r=command(8,0x1aa);
  if(r!=1) { release(); SPI.endTransaction(); return fail(CMD8_ERROR); }
  { uint8_t o[4]; for(uint8_t i=0;i<4;i++) o[i]=xfer(); if((o[2]&0x0f)!=1||o[3]!=0xaa) { release(); SPI.endTransaction(); return fail(CMD8_ERROR); } }
  start=millis();
  do {
    r=command(55,0); if(r>1) break;
    r=command(41,0x40000000UL); if(r==0) break;
    if(r!=1) break;
    delay(1);
  } while(uint32_t(millis()-start)<2000);
  if(r!=0) { release(); SPI.endTransaction(); return fail(INIT); }
  if(command(58,0)!=0) { release(); SPI.endTransaction(); return fail(OCR); }
  uint8_t o[4]; for(uint8_t i=0;i<4;i++) o[i]=xfer();
  if((o[0]&0xc0)!=0xc0 || !(o[1]&0x30)) { release(); SPI.endTransaction(); return fail(OCR); }
  highCapacity_=true;
  release(); SPI.endTransaction(); ready_=true; return true;
}
bool AVR_SD_SPI::readSector(uint32_t lba,uint8_t *dst) {
  error_=OK; if(!ready_) return fail(INIT);
  SPI.beginTransaction(SPISettings(hz_,MSBFIRST,SPI_MODE0));
  if(command(17,lba)!=0) { release(); SPI.endTransaction(); return fail(COMMAND); }
  uint32_t start=millis(); uint8_t token;
  while((token=xfer())==0xff) if(uint32_t(millis()-start)>=250) { release(); SPI.endTransaction(); return fail(TIMEOUT); }
  if(token!=0xfe) { release(); SPI.endTransaction(); return fail(TOKEN); }
  for(uint16_t i=0;i<512;i++) dst[i]=xfer();
  xfer(); xfer(); // SD CRC field: not checked in this initial diagnostic version.
  release(); SPI.endTransaction(); return true;
}
