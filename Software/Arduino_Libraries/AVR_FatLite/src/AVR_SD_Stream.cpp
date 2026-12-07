#include "AVR_SD_Stream.h"
#if defined(__AVR_ATmega32U4__) || defined(AVR_SD_STREAM_HOST_TEST)
bool AVR_SD_Stream::prepare(AVR_FatLite &fat, AVR_FatLite::File &file,const AVR_FatLite::Wav &w,AVR_SD_SPI &card, Clip clip) {
  error_=BAD_WAV;
  if(clip==STA || clip==AUX) { for(uint8_t i=0;i<3;++i) clips_[i].blocks=0; }
  const bool single=clip==AUX;
  if(single) clip=STP;
  prepared_=false;
  if(w.format!=0x11 || w.channels!=1 || w.bits!=4 || w.rate!=8000 || !w.samples || w.samplesPerBlock!=2041 || w.blockAlign!=1024) return false;
  if(w.samples>(single?AVR_FatLite::MAX_AUX_SAMPLES:AVR_FatLite::MAX_MOTOR_SAMPLES)) { error_=TOO_LONG; return false; }
  // The parser validated full blocks. Derive the last block length without division.
  if(!w.dataBytes || w.dataBytes>AVR_FatLite::MAX_ADPCM_BYTES || (w.dataBytes&1023)) return false;
  const uint16_t full=uint16_t((w.dataBytes>>10)-1);
  const uint32_t lower=uint32_t(full)*2041UL;
  if(w.samples<=lower || w.samples-lower>2041UL) return false;
  const uint16_t rem=uint16_t(w.samples-lower);
  const uint32_t used=(uint32_t(full)<<10)+4+rem/2;
  if(used>w.dataBytes || w.dataOffset>file.size || used>file.size-w.dataOffset) return false;
  const uint32_t end=w.dataOffset+used;
  const uint32_t first=w.dataOffset>>9;
  const uint32_t count=((end-1)>>9)-first+1;
  if(count>65535UL) { error_=TOO_LONG; return false; }
  if(!card.highCapacity()) { error_=CARD; return false; }
  uint32_t base;
  if(!fat.contiguous(file,base)) { error_=fat.error()==AVR_FatLite::FRAGMENTED?FRAGMENTED:MAP; return false; }
  ClipInfo &c=clips_[clip];
  c.firstLba=base+first; c.sectorCount=uint16_t(count);
  c.firstOffset=w.dataOffset&511;
  c.lastLimit=uint16_t(((end-1)&511)+1);
  c.blocks=full+1; c.lastSamples=rem;
  prepared_=single || clips_[IDL].blocks!=0; error_=OK; return true;
}
bool AVR_SD_Stream::start(bool resumeIdl) {
  if(!prepared_) return false;
  error_=OK; head_=tail_=0;
#if defined(AVR_SD_STREAM_HOST_TEST)
  minFill_=255; sectorsRead_=0;
#endif
  firstClip_=!clips_[IDL].blocks ? STP : (resumeIdl || !clips_[STA].blocks ? IDL : STA);
  stopRequested_=stopQueued_=false; producer_=nextProducer_=firstClip();
  lba_=clips_[producer_].firstLba; remaining_=clips_[producer_].sectorCount;
  state_=SELECT; waits_=0; offset_=0; active_=true;
  SPI.beginTransaction(SPISettings(8000000UL,MSBFIRST,SPI_MODE0));
  PORTB|=_BV(PB5); xfer();
  uint32_t t=millis();
  while(available()<240 && state_!=DONE && error_==OK && uint32_t(millis()-t)<1000) pump();
  if((available()<240 && !(state_==DONE && available())) || error_!=OK) { if(error_==OK) error_=TIMEOUT; stop(); return false; }
  return true;
}
void AVR_SD_Stream::stop() {
  if(!active_) return;
  // Complete an already received data block with clocks stopped, then deselect.
  // If waiting for a token/response, abort by deselecting.
  if(state_==DATA) { while(offset_<512) { xfer(); ++offset_; } xfer(); xfer(); }
  else if(state_==CRC1) { xfer(); xfer(); }
  else if(state_==CRC2) xfer();
  PORTB|=_BV(PB5); xfer(); SPI.endTransaction(); active_=false;
}
void AVR_SD_Stream::nextByte() {
  switch(state_) {
    case SELECT: {
      uint32_t a=lba_;
      cmd_[0]=0x51; cmd_[1]=a>>24; cmd_[2]=a>>16; cmd_[3]=a>>8; cmd_[4]=a; cmd_[5]=1;
      offset_=0; skip_=firstSector()?clips_[producer_].firstOffset:0;
      lastSector_=lastSector();
      limit_=lastSector_?clips_[producer_].lastLimit:512;
      commandIndex_=0; waits_=0; PORTB&=~_BV(PB5); state_=COMMAND; break;
    }
    case COMMAND: xfer(cmd_[commandIndex_++]); if(commandIndex_==6) state_=R1; break;
    case R1: { uint8_t v=xfer(); if(v==0) { waits_=0; state_=WAIT_TOKEN; } else if(!(v&0x80)||++waits_>=10) error_=RESPONSE; break; }
    case WAIT_TOKEN: { uint8_t v=xfer(); if(v==0xfe) state_=DATA; else if(v!=0xff) error_=TOKEN; else if(++waits_>=4096) error_=TIMEOUT; break; }
    case DATA: {
      // Do not clock out bytes that cannot yet be stored. SCK pauses between bytes.
      if(offset_>=skip_ && offset_<limit_) {
        uint8_t n=head_+1; if(n==tail_) return;
        ring_[head_]=xfer(); head_=n;
      } else xfer();
      ++offset_;
      if(offset_==limit_ && lastSector_) chooseNext();
      if(offset_==512) state_=CRC1;
      break;
    }
    case CRC1: xfer(); state_=CRC2; break;
    case CRC2: xfer(); state_=RELEASE; break;
    case RELEASE:
      PORTB|=_BV(PB5); xfer();
#if defined(AVR_SD_STREAM_HOST_TEST)
      ++sectorsRead_;
#endif
      state_=NEXT; break;
    case NEXT:
      if(lastSector_) {
        if(producer_==STP) { state_=DONE; break; }
        producer_=nextProducer_; lba_=clips_[producer_].firstLba; remaining_=clips_[producer_].sectorCount;
      } else { ++lba_; --remaining_; }
      state_=SELECT; break;
    case DONE: break;
  }
}
void AVR_SD_Stream::chooseNext() {
  if(producer_==STA) nextProducer_=IDL;
  else if(producer_==IDL) {
    nextProducer_=IDL;
    if(stopRequested_ && clips_[STP].blocks) { nextProducer_=STP; stopQueued_=true; stopAt_=head_; }
  }
}
void AVR_SD_Stream::pump() {
  if(error_!=OK || !active_) return;
  // Fast DATA path. No division, no 32-bit file cursor, no FAT access.
  if(state_==DATA && offset_>=skip_ && offset_+1<limit_ && available()<253) {
    ring_[head_++]=xfer(); ring_[head_++]=xfer(); offset_+=2;
    if(offset_==limit_ && lastSector_) chooseNext();
    if(offset_==512) state_=CRC1;
    return;
  }
  // Drain unused header/tail bytes two at a time; never cross payload/sector boundaries.
  if(state_==DATA && (offset_+1<skip_ || (offset_>=limit_ && offset_<511))) {
    xfer(); xfer(); offset_+=2;
    if(offset_==512) state_=CRC1;
    return;
  }
  // Boundary and command work is split into single steps.
  nextByte();
}
#endif
