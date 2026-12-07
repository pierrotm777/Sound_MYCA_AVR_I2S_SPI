#include <AVR_FatLite.h>
#include <AVR_SD_SPI.h>
#include "WavCheck.h"

AVR_SD_SPI card(9,8000000UL);
AVR_FatLite fat(AVR_SD_SPI::readCallback,&card);
void result(const char *path,WavCheck::Reason r,uint32_t detail);
WavCheck checker(fat,result);

void result(const char *path,WavCheck::Reason r,uint32_t detail) {
  Serial.print(path); Serial.print(F(" : "));
  switch(r) {
    case WavCheck::PASS: Serial.print(F("OK samples=")); Serial.println(detail); return;
    case WavCheck::OPEN_ERROR: Serial.print(F("ERR open FAT=")); break;
    case WavCheck::READ_ERROR: Serial.print(F("ERR read offset/code=")); break;
    case WavCheck::RIFF_ERROR: Serial.println(F("ERR invalid RIFF/WAVE")); return;
    case WavCheck::CHUNK_ERROR: Serial.println(F("ERR missing/truncated WAV chunk")); return;
    case WavCheck::CODEC_ERROR: Serial.print(F("ERR codec (need 17)=")); break;
    case WavCheck::CHANNEL_ERROR: Serial.print(F("ERR channels (need 1)=")); break;
    case WavCheck::RATE_ERROR: Serial.print(F("ERR Hz (need 8000)=")); break;
    case WavCheck::BITS_ERROR: Serial.print(F("ERR bits (need 4)=")); break;
    case WavCheck::BLOCK_ERROR: Serial.print(F("ERR ADPCM block (need 1024/2041): ")); break;
    case WavCheck::FACT_ERROR: Serial.println(F("ERR missing/invalid fact")); return;
    case WavCheck::TOO_LONG: Serial.print(F("ERR too long; max samples=")); Serial.println(!strncmp(path,"/ENGINES/",9)?AVR_FatLite::MAX_MOTOR_SAMPLES:AVR_FatLite::MAX_AUX_SAMPLES); return;
    case WavCheck::DATA_ERROR: Serial.println(F("ERR invalid ADPCM data length/fact")); return;
    case WavCheck::FRAGMENTED: Serial.println(F("ERR fragmented file")); return;
    case WavCheck::FAT_ERROR: Serial.print(F("ERR FAT chain=")); break;
    case WavCheck::INDEX_ERROR: Serial.print(F("ERR ADPCM index at block=")); break;
    case WavCheck::AUX_NAME: Serial.println(F("ERR AUX name: use 9_ to 16_ (8.3)")); return;
    case WavCheck::DUPLICATE: Serial.print(F("ERR duplicate SW")); break;
    case WavCheck::MOTOR_NAME: Serial.println(F("ERR motor directory name")); return;
    case WavCheck::MISSING: Serial.println(F("ERR missing mandatory phase")); return;
    case WavCheck::DIRECTORY_ERROR: Serial.print(F("ERR directory FAT=")); break;
    case WavCheck::UNUSED: Serial.println(F("WARN not used by audio firmware")); return;
  }
  Serial.println(detail);
}
void checkCard() {
  if(!card.begin()) {Serial.print(F("SDHC init ERR="));Serial.println((uint8_t)card.error());return;}
  if(!fat.mount()) {Serial.print(F("FAT32 mount ERR="));Serial.println((uint8_t)fat.error());return;}
  checker.run();
  Serial.print(F("[CHECK] WAV data OK="));Serial.print(checker.good);
  Serial.print(F(" ERR="));Serial.print(checker.bad);Serial.print(F(" WARN="));Serial.println(checker.warnings);
  Serial.println(F("t: repeat"));
}
void setup() {
  digitalWrite(8,HIGH); pinMode(8,OUTPUT);
  Serial.begin(115200); while(!Serial) delay(10);
  Serial.println(F("AVR_FatLite / SD WAV Check / no I2S"));
  checkCard();
}
void loop() {if(Serial.available() && Serial.read()=='t') checkCard();}
