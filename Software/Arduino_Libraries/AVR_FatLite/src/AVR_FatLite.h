#pragma once
#include <stdint.h>
#include <stddef.h>

// Read-only FAT32. One shared sector cache, independent file cursors.
class AVR_FatLite {
public:
  typedef bool (*SectorReader)(void *, uint32_t, uint8_t *);
  enum Error : uint8_t { OK, IO, FORMAT, NOT_FOUND, BAD_PATH, CHAIN, RANGE, WAV_FORMAT, FRAGMENTED };
  struct File {
    uint32_t first, cluster, clusterIndex, size, pos;
    bool valid;
    File(): first(0),cluster(0),clusterIndex(0),size(0),pos(0),valid(false) {}
  };
  struct Entry { char name[13]; uint32_t first, size; uint8_t attr; };
  typedef void (*Visitor)(const Entry &);
  static constexpr uint32_t MAX_MOTOR_SAMPLES = 65535UL;
  static constexpr uint32_t MAX_AUX_SAMPLES = 2400000UL;
  static constexpr uint32_t MAX_ADPCM_BYTES = ((MAX_AUX_SAMPLES+2040UL)/2041UL)*1024UL;
  struct Wav {
    uint32_t rate, dataOffset, dataBytes, samples;
    uint16_t format, channels, bits, blockAlign, samplesPerBlock;
  };
  AVR_FatLite(SectorReader reader, void *ctx): reader_(reader), ctx_(ctx), cached_(false), mounted_(false), err_(OK) {}
  bool mount();
  bool open(const char *path, File &f);
  bool list(const char *path, Visitor visit);
  bool seek(File &f, uint32_t pos);
  // Returns bytes actually read; short read at EOF is OK, inspect error() otherwise.
  uint16_t read(File &f, void *dst, uint16_t count);
  bool wavInfo(File &f, Wav &w);
  // Compact audio profile: mono IMA ADPCM, 8000 Hz, 1024-byte blocks, fact required.
  bool wavIma8k(File &f, Wav &w);
  // Resolve file offset to physical sector; may read FAT, audio OFF only.
  bool sectorAt(File &f, uint32_t pos, uint32_t &lba);
  // Verify the whole file allocation before playback; returns first physical sector.
  bool contiguous(File &f, uint32_t &firstLba);
  Error error() const { return err_; }
  uint8_t fatType() const { return 32; }
  uint8_t sectorsPerCluster() const { return spc_; }
  // Borrow the cache only after ALL FAT mapping, until playback ends.
  uint8_t *borrowCache() { cached_=false; return cache_; }
private:
  SectorReader reader_; void *ctx_;
  uint8_t cache_[512]; uint32_t cacheLba_;
  uint32_t fat_, data_, root_, clusters_, end_;
  uint8_t spc_, spcShift_; bool cached_, mounted_; Error err_;
  bool fail(Error e) { err_=e; return false; }
  bool sector(uint32_t lba);
  bool boot(uint32_t base, uint32_t partitionSize);
  bool validCluster(uint32_t c) const { return c>=2 && c-2<clusters_ && c<0x0ffffff0UL; }
  bool next(uint32_t c, uint32_t &n);
  bool scan(uint32_t dir, const uint8_t *key, Entry *out, Visitor visit);
  bool resolve(const char *path, Entry &out);
  static bool makeKey(const char *s, uint8_t len, uint8_t *key);
  uint32_t clusterLba(uint32_t c) const { return data_+((c-2)<<spcShift_); }
};
