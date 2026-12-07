#include <AVR_FatLite.h>
#include <AVR_SD_SPI.h>

#define SD_CS 9
#define FRAM_CS 8
#define SD_SPI_HZ 8000000UL
#define MOTOR_FILE "/ENGINES/VAPEUR/IDL.WAV"
#define AUX_FILE   "/AUXILIAR/TEST.WAV"

AVR_SD_SPI card(SD_CS,SD_SPI_HZ);
AVR_FatLite fat(AVR_SD_SPI::readCallback,&card);
AVR_FatLite::File motor, aux;
AVR_FatLite::Wav wm, wa;
uint8_t buf[64];

struct Stats { uint32_t hash, bytes, worst; Stats():hash(2166136261UL),bytes(0),worst(0) {} };

// Explicit declarations avoid Arduino automatic prototype issues.
bool step(AVR_FatLite::File &f,const AVR_FatLite::Wav &w,Stats &s);
void stats(const __FlashStringHelper *label,const Stats &s);

void entry(const AVR_FatLite::Entry &e) {
  Serial.print(e.name); if(e.attr&0x10) Serial.println(F("/"));
  else { Serial.print(F("  ")); Serial.println(e.size); }
}
void error() {
  Serial.print(F("FAT error=")); Serial.print((int)fat.error());
  Serial.print(F(" SD error=")); Serial.println((int)card.error());
}
void wav(const AVR_FatLite::Wav &w) {
  Serial.print(F("format=0x")); Serial.print(w.format,HEX);
  Serial.print(F(" Hz=")); Serial.print(w.rate);
  Serial.print(F(" channels=")); Serial.print(w.channels);
  Serial.print(F(" bits=")); Serial.print(w.bits);
  Serial.print(F(" block=")); Serial.print(w.blockAlign);
  Serial.print(F(" samples/block=")); Serial.print(w.samplesPerBlock);
  Serial.print(F(" data=")); Serial.print(w.dataBytes);
  Serial.print(F(" samples=")); Serial.println(w.samples);
}
// Test all audio data, not RIFF padding or headers.
bool step(AVR_FatLite::File &f,const AVR_FatLite::Wav &w,Stats &s) {
  uint32_t left=w.dataBytes-s.bytes; if(!left) return true;
  uint16_t n=left>sizeof(buf)?sizeof(buf):left;
  uint32_t t=micros(); uint16_t got=fat.read(f,buf,n); t=micros()-t;
  if(t>s.worst) s.worst=t;
  if(got!=n) { error(); return false; }
  for(uint16_t i=0;i<n;i++) { s.hash^=buf[i]; s.hash*=16777619UL; }
  s.bytes+=n; return true;
}
void stats(const __FlashStringHelper *label,const Stats &s) {
  Serial.print(label); Serial.print(F(" bytes=")); Serial.print(s.bytes);
  Serial.print(F(" FNV1a=")); Serial.print(s.hash,HEX);
  Serial.print(F(" max read64 us=")); Serial.println(s.worst);
}
bool test() {
  if(!card.begin()) { error(); return false; }
  Serial.print(F("SD OK, block addressing=")); Serial.println(card.highCapacity());
  if(!fat.mount()) { error(); return false; }
  Serial.print(F("FAT")); Serial.print(fat.fatType());
  Serial.print(F(" sectors/cluster=")); Serial.println(fat.sectorsPerCluster());
  Serial.println(F("ROOT:")); if(!fat.list("/",entry)) { error(); return false; }
  Serial.println(F("VAPEUR:")); if(!fat.list("/ENGINES/VAPEUR",entry)) { error(); return false; }
  Serial.println(F("AUXILIAR:")); if(!fat.list("/AUXILIAR",entry)) { error(); return false; }
  Serial.print(F("Motor: ")); Serial.println(MOTOR_FILE);
  if(!fat.open(MOTOR_FILE,motor)||!fat.wavInfo(motor,wm)) { error(); return false; } wav(wm);
  Serial.print(F("Aux: ")); Serial.println(AUX_FILE);
  if(!fat.open(AUX_FILE,aux)||!fat.wavInfo(aux,wa)) { error(); return false; } wav(wa);
  uint32_t firstLba;
  Serial.print(F("Motor contiguous: ")); Serial.println(fat.contiguous(motor,firstLba));
  Serial.print(F("Aux contiguous: ")); Serial.println(fat.contiguous(aux,firstLba));
  Stats m1,a1,m2,a2;
  while(m1.bytes<wm.dataBytes) if(!step(motor,wm,m1)) return false;
  while(a1.bytes<wa.dataBytes) if(!step(aux,wa,a1)) return false;
  stats(F("MOTOR sequential"),m1); stats(F("AUX sequential"),a1);
  if(!fat.seek(motor,wm.dataOffset)||!fat.seek(aux,wa.dataOffset)) { error(); return false; }
  uint32_t start=millis();
  while(m2.bytes<wm.dataBytes || a2.bytes<wa.dataBytes) {
    if(!step(motor,wm,m2)||!step(aux,wa,a2)) return false;
  }
  stats(F("MOTOR alternating"),m2); stats(F("AUX alternating"),a2);
  Serial.print(F("Alternating ms=")); Serial.println(millis()-start);
  bool ok=m1.hash==m2.hash&&a1.hash==a2.hash&&m1.bytes==m2.bytes&&a1.bytes==a2.bytes;
  Serial.println(ok?F("DUAL FILE PASS"):F("DUAL FILE FAIL")); return ok;
}
void setup() {
  // D8 reserved: prevent a future FRAM from driving MISO during SD tests.
  digitalWrite(FRAM_CS,HIGH); pinMode(FRAM_CS,OUTPUT);
  Serial.begin(115200); while(!Serial) delay(10);
  Serial.println(F("AVR_FatLite 0.1.12 / SD test / no I2S"));
  Serial.println(F("Send t to repeat (power off before rewiring)."));
  test();
}
void loop() { if(Serial.available() && Serial.read()=='t') test(); }
