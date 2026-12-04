// The S20 floppy drive: the disk image, its file system, and readers for Akai S-series library disks.
// Freestanding C++17 (no libc / STL / exceptions / allocation): include only S20Base.h.
//
// INTERFACE CONTRACT (written first so the machine core and the disk code are built in parallel):
// the machine core (S20.h) calls only what is declared here. The disk author fills in the bodies (inline, in this
// header or in S20DiskImpl.h included at the bottom) and may add private helpers, but must not change these
// signatures without updating S20.h.
//
// Disk layout: Akai S1000-style volume (2DD 819,200 B = 800 blocks of 1 KB; 2HD 1,638,400 B = 1600 blocks):
// a directory of file entries (12-char Akai-charset name, type byte, size, first block) and a block map (FAT),
// as on S1000 floppies, so S1000/S3000 library disks list and load with the same code. S900 disks (2DD, S900 layout)
// are recognised and read. S20 disks are the same layout with an S20 volume label and S20 file type bytes:
//   ALL file    'A' payload = whole user area (machine-defined bytes, opaque here)
//   sample file 'S' payload = one bank (machine-defined bytes)
//   sequence    'Q' payload = the song (machine-defined bytes)
// A file that doesn't fit is split across disks ("continued"): each part is a file on its own disk with a part number
// and a continued flag; the disk's volume is marked continued (SPEC 7).
#pragma once
#include "S20Base.h"

namespace s20 {

enum DiskKind : uint8_t {
  DK_NONE = 0,      // no disk in the drive
  DK_BLANK,         // not formatted (or unreadable)
  DK_S20,           // S20 formatted
  DK_S900,          // S900/S950 library disk (read only for the S20)
  DK_S1000,         // S1000/S1100 library disk
  DK_S3000          // S2800/S3000/S3200 library disk
};

enum FileKind : uint8_t {
  FK_ALL = 1,       // "AL n"
  FK_ALL_BANK,      // "An.bb" raw sample of a bank inside an ALL file (virtual entry)
  FK_ALL_SEQ,       // "An.SE" sequence inside an ALL file (virtual entry)
  FK_SAMPLE,        // "S  n"
  FK_SEQ,           // "SE n"
  FK_S900,          // "S9 n"
  FK_S1000,         // "S1 n"
  FK_S3000          // "S3 n"
};

struct DiskEntry {
  FileKind kind;
  uint16_t number;      // n in the display code (per-kind numbering, 1-based)
  uint8_t  bank;        // FK_ALL_BANK: 1..16
  uint8_t  stereo;      // akai samples: a stereo pair (-L/-R) that loads into one bank
  int16_t  dirIndex;    // directory slot of the (first) file
  int16_t  dirIndexR;   // right channel slot for stereo pairs, else -1
  uint8_t  part;        // continued files: part number on this disk (1 = first)
  uint8_t  continues;   // 1 = more parts follow on another disk
  uint32_t bytes;       // payload size of this part
  char     name[13];    // Akai name, decoded to ASCII
};

// a decoded S-series sample (S900 12-bit is widened to 16-bit)
struct AkaiSample {
  uint32_t frames;
  uint32_t rate;        // Hz as stored
  uint8_t  stereo;
  uint32_t start, end;  // play points (frames)
  uint32_t loopStart, loopLen;  // first loop; loopLen 0 = no loop
  int8_t   pitchSemis;  // stored tuning, if any (semitones / cents)
  int8_t   pitchCents;
};

class Disk {
public:
  // the buffer is owned by the machine (from the arena), large enough for a 2HD image
  void attach(uint8_t* buffer, uint32_t capacity);

  // drive
  int  insert(const uint8_t* image, uint32_t len, bool writeProtected); // 0 ok, <0 wrong size
  void eject();
  bool present() const;
  bool writeProtected() const;
  bool hd() const;                         // 2HD image size
  DiskKind kind() const;                   // identifies the inserted disk (cached on insert / after format)
  bool continuedDisk() const;              // S20 disk holding a continued part
  const uint8_t* image(uint32_t* len) const;
  bool takeDirty();                        // true once after a write completed

  // FORMAT (S20 layout). hd must match the image size, else returns false
  bool format(bool hd);

  // directory as the S20 shows it, in display order (ALL files first, each followed by its virtual bank/seq entries
  // only for banks that hold samples — the machine passes a callback-free list: entries describe themselves)
  int  list(DiskEntry* out, int max) const;
  uint32_t freeBytes() const;              // payload bytes still writable on an S20 disk
  bool hasFiles() const;

  // S20 files: chunked I/O so one file can span disks.
  // write: begin -> write (returns bytes accepted; less than asked = disk full) -> end(continues)
  bool beginWrite(FileKind kind, uint8_t part);        // FK_ALL / FK_SAMPLE / FK_SEQ; false: protected / not S20
  uint32_t write(const uint8_t* data, uint32_t n);
  int  endWrite(bool continues);                       // returns the new file's number (for the display), <0 error
  bool clearAll();                                     // "CLEA": erase all files, keep format

  // read an S20 file (or an ALL file's embedded bank/seq: the machine reads the ALL payload and picks it apart)
  bool beginRead(const DiskEntry& e);
  uint32_t read(uint8_t* dst, uint32_t n);             // returns bytes read; 0 at end of this part
  bool remove(const DiskEntry& e);                     // DELETE (ALL deletes everything in it)

  // S-series samples
  bool akaiInfo(const DiskEntry& e, AkaiSample& out) const;
  // decode frames [from, from+n) to 16-bit (interleaved when stereo); returns frames written
  uint32_t akaiRead(const DiskEntry& e, uint32_t from, int16_t* dst, uint32_t n) const;

  // host helper behind s20_disk_put_sample: write a single-sample file with these PCM frames.
  // The payload format of a sample file belongs to the machine, so the machine builds it and calls beginWrite/write.

private:
  uint8_t* buf_ = nullptr;
  uint32_t cap_ = 0, len_ = 0;
  bool present_ = false, protect_ = false, dirty_ = false;
  DiskKind kind_ = DK_NONE;
  // the disk author adds the rest here (open-file cursors, cached directory, ...)
};

} // namespace s20

#include "S20DiskImpl.h"
