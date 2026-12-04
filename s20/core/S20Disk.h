// The S20 floppy drive: the disk image, its file system, and readers for Akai S-series library disks.
// Freestanding C++17 (no libc / STL / exceptions / allocation): include only S20Base.h.
//
// INTERFACE CONTRACT (written first so the machine core and the disk code are built in parallel):
// the machine core (S20.h) calls only what is declared here. The bodies are inline in S20DiskImpl.h (included at the
// bottom). Public signatures must not change without updating S20.h.
//
// ---------------------------------------------------------------------------------------------------------------
// NOTES FOR THE MACHINE CORE (what the disk does, in short)
//  * insert() copies the image into the attach()ed buffer; image() returns that buffer (the live, edited image).
//  * kind(): DK_BLANK for anything that is not a recognisable Akai volume (zeros, garbage, PC floppies, empty S900).
//    DK_S20 only for disks formatted by format() (S20 label). S-series disks are read only for the S20 (SAVE /
//    DELETE / clearAll refuse them: the machine shows noFo).
//  * list() gives everything in display order: ALL files (by number), each followed by its FK_ALL_BANK entries
//    (bank ascending) and its FK_ALL_SEQ entry, then FK_SAMPLE files, then FK_SEQ files (each by number), then the
//    S-series samples in directory order (S9 / S1 / S3 numbered per kind; a -L/-R pair is ONE stereo entry).
//    Virtual entries (FK_ALL_BANK / FK_ALL_SEQ) exist only if the ALL was written with beginWriteAll() and only for
//    slices wholly stored on this disk (a bank that was split across disks has no entry on either disk).
//  * SAVE: check freeBytes() first (0 = FuLL). beginWrite() / beginWriteAll() return false when the disk is absent,
//    write protected, not DK_S20, or has no directory slot / no free block left (i.e. freeBytes() == 0).
//    write() returns fewer bytes than asked when the disk is full; then endWrite(true) closes this part (file number
//    returned), the user swaps disks, the machine calls clearAll() on the new disk ("CLEA") and beginWrite /
//    beginWriteAll(same kind, part + 1, same slice table) and writes the rest. The disk remembers (across eject /
//    insert) the file number and the payload offset reached, so part 2.. carry the same number and the slices of
//    an ALL resolve to the right part. endWrite(false) closes the last part.
//    endWrite returns the file number (> 0) or < 0 if no write was open.
//  * LOAD: beginRead(entry) then read() until it returns 0. FK_ALL reads the whole ALL payload stored in this part,
//    FK_ALL_BANK / FK_ALL_SEQ read just that slice (exactly the bytes the machine wrote at bankOffsets[b] /
//    seqOffset), FK_SAMPLE / FK_SEQ the whole part's payload. DiskEntry.part / continues tell the machine whether
//    more parts follow (continues = 1: ask for the next disk, find the entry of the same kind and number with
//    part + 1). continuedDisk() = the disk holds a part > 1 (a continued disk can't be loaded first: `con`).
//  * S-series samples: akaiInfo() then akaiRead() in chunks (sequential reads are O(1) per frame; the S900
//    compressed format is decoded sequentially, so random seeks backwards restart decoding).
//  * remove(): FK_ALL deletes the whole file (all its virtual entries go with it); FK_ALL_BANK / FK_ALL_SEQ -> false
//    (the machine shows Err). On S20 disks foreign S-series samples can be removed as well (both halves of a pair).
//
// ---------------------------------------------------------------------------------------------------------------
// ON-DISK LAYOUT (all multi-byte values little endian; 1 KB blocks; 2DD 800 blocks = 819,200 B, 2HD 1600 blocks)
//
// S1000 / S20 floppy header (blocks 0..3 on 2DD, 0..4 on 2HD), byte offsets from the start of the image:
//   0x0000  64 directory entries x 24 bytes:
//             +0  name[12]   Akai S1000 charset: 0-9 = 0..9, ' ' = 10, A-Z = 11..36, '#' 37, '+' 38, '-' 39, '.' 40
//             +12 tag[4]     S1000: 0x20 each (no tag); S3000: 0 = free tag
//             +16 type       0 = free entry; S1000 's' 0x73 sample, 'p' program, ...; S3000 = S1000 type | 0x80
//                            (0xF3 sample); S20: 'A' ALL, 'S' sample, 'Q' sequence (S900 uses 'S'/'P' too, but an
//                            S900 disk has no label, see below)
//             +17 size[3]    file size in bytes (24 bit)
//             +20 start[2]   first block
//             +22 osver[2]   OS version (S900: non-zero = compressed sample, value = uncompressed block count)
//           Free entries are written as name "VVVVVVVVVVVV" (Akai code 32), tags 0x20, type 0 (as the S1000 does).
//   0x0600  FAT: one 16-bit word per block (800 or 1600 words): next block of the file, or
//             0x0000 free, 0x4000 system (header / S3000 directory blocks), 0xC000 end of file (S1000/S3000/S20),
//             0x8000 end of file (S900; S900 marks its system blocks 0x0000 = "free").
//   0x0C40 (2DD) / 0x1280 (2HD)  volume label, 64 bytes: name[12] (Akai charset), 2 bytes, osver[2] (S900: 0,
//             S1000 <= 0x0428, S1100 <= 0x091E, S3000 <= 0x1100), 48 bytes volume parameters.
//   File data: the FAT chain from `start`; the file's bytes fill the blocks in chain order.
// S3000 floppy: same header, but directory entry 0 of the header has type 0xFF (flag) and the real directory is 510
//   entries x 24 B in the 12 blocks after the header (blocks 4..15 on 2DD, 5..16 on 2HD), FAT-marked 0x4000.
// S900 / S950 floppy: the same header geometry (directory at 0, FAT at 0x600) with ASCII names (10 chars + 2 zero),
//   no label (all zero, osver 0), system blocks marked 0x0000, files end with 0x8000.
//
// Sample files (header at file offset 0, PCM after it):
//   S900 (60 B):  +0x00 name[10] ASCII, +0x10 slen u32 (samples), +0x14 rate u16 Hz, +0x16 nominal pitch u16
//                 (1/16 semitone, C3 = 960), +0x18 loudness, +0x1A mode 'O' one shot / 'L' loop / 'A' alternating,
//                 +0x1C end u32, +0x20 start u32, +0x24 loop length u32, +0x2B direction 'N'/'R'.
//                 Data, non-compressed (dir osver == 0): 12-bit two's complement, 3 * ceil(slen/2) bytes.
//                 With h = ceil(slen/2): sample i < h = (d[2i+1] << 8) | (d[2i] & 0xF0);
//                 sample h+j = (d[2h+j] << 8) | ((d[2j] & 0x0F) << 4)   (16-bit result, low 4 bits zero).
//                 Compressed (dir osver != 0): a bit stream (MSB first) of 4-bit codes. code 0 = 10 samples, 1..3 =
//                 that many samples, each repeating the running increment; code c >= 4: n = 16 - c bits; then 10
//                 sign bits followed by 10 n-bit magnitudes; for each: inc += (sign ? -m : +m); value += inc.
//                 value and inc start at 0, wrap at 16 bit; output = value << 4.
//   S1000 (150 B): +0 id 3, +2 root key, +3 name[12], +16 loop count, +17 first loop index, +19 play mode (0 loop,
//                 1 loop until release, 2 no loop, 3 play to end), +20 cents (s8), +21 semitones (s8), +26 slen u32,
//                 +30 start u32, +34 end u32, +38 8 loops x 12 B (at u32 = loop END point, fine u16, length u32,
//                 time u16), +138 rate u16. Data: 16-bit signed LE, slen samples.
//   S3000 (192 B): the S1000 header + 42 bytes. Stereo = two mono files named "...-L" / "...-R".
//
// S20 disks: the S1000 2DD/2HD layout above (so an S1000 / akaiutil sees a valid volume) with
//   label name "S20", osver 0x0100, volume parameters byte 1,2 = 1 (S1000 defaults) and at parameter offset
//   0x28: 'S','2','0',0x01 (magic + version), 0x2C flags (bit 0: the disk holds a continued part).
//   Directory names written: "ALL n", "SAMPLE n", "SEQ n"; parts after the first get "#p" ("ALL 3#2"), cut to
//   12 chars (the per-file header below is authoritative, names are informational).
//   Each S20 file starts with a 160-byte header (counted in the directory size), the machine's payload follows:
//     +0 'S','2','0','F'  +4 version 1  +5 kind 'A'/'S'/'Q'  +6 part (1..)  +7 flags (bit0 continues,
//     bit1 has sequence, bit2 slice table valid)  +8 number u16  +10 bank mask u16 (bit b = bank b+1)
//     +12 partOffset u32 (offset of this part's first payload byte within the whole file payload)
//     +16 seqOffset u32  +20 seqBytes u32  +24 bankOffset[16] u32  +88 bankBytes[16] u32
//     +152 payload bytes in this part u32  +156 reserved (0)
//   (slice offsets are relative to the whole payload, i.e. as passed to beginWriteAll).
//   Capacity: 2DD 796 data blocks = 815,104 B, minus the 160 B file header = 814,944 B (>= 768,000 of SPEC 1);
//   2HD 1595 blocks = 1,633,280 B - 160 = 1,633,120 B (>= 1,600,000).
// ---------------------------------------------------------------------------------------------------------------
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
  uint16_t number;      // n in the display code (per-kind numbering, 1-based; virtual entries: their ALL's number)
  uint8_t  bank;        // FK_ALL_BANK: 1..16
  uint8_t  stereo;      // akai samples: a stereo pair (-L/-R) that loads into one bank
  int16_t  dirIndex;    // directory slot of the (first) file (virtual entries: the ALL file's slot)
  int16_t  dirIndexR;   // right channel slot for stereo pairs, else -1
  uint8_t  part;        // continued files: part number on this disk (1 = first)
  uint8_t  continues;   // 1 = more parts follow on another disk
  uint32_t bytes;       // payload size of this part (virtual entries: the slice size; akai: file size)
  char     name[13];    // Akai name, decoded to ASCII, trailing blanks removed (stereo pair: without "-L")
};

// a decoded S-series sample (S900 12-bit is widened to 16-bit)
struct AkaiSample {
  uint32_t frames;
  uint32_t rate;        // Hz as stored
  uint8_t  stereo;
  uint32_t start, end;  // play points (frames), end exclusive, clamped to [0, frames]
  uint32_t loopStart, loopLen;  // first loop; loopLen 0 = no loop (or the sample's mode is a one-shot mode)
  int8_t   pitchSemis;  // stored tuning: S1000/S3000 semitone + cent tune (root key not included); S900: 0
  int8_t   pitchCents;
};

class Disk {
public:
  // the buffer is owned by the machine (from the arena), large enough for a 2HD image (1,638,400 bytes)
  void attach(uint8_t* buffer, uint32_t capacity);

  // drive
  int  insert(const uint8_t* image, uint32_t len, bool writeProtected); // 0 ok, <0 wrong size / no buffer
  void eject();
  bool present() const;
  bool writeProtected() const;
  bool hd() const;                         // 2HD image size
  DiskKind kind() const;                   // identifies the inserted disk (cached on insert / after format)
  bool continuedDisk() const;              // S20 disk holding a continued part (part > 1)
  const uint8_t* image(uint32_t* len) const;
  bool takeDirty();                        // true once after a write completed (endWrite, remove, clearAll, format)

  // FORMAT (S20 layout). hd must match the image size, else returns false (also: no disk / protected)
  bool format(bool hd);

  // directory as the S20 shows it, in display order (see the notes above). Returns the number of entries written.
  int  list(DiskEntry* out, int max) const;
  uint32_t freeBytes() const;              // payload bytes still writable on an S20 disk (in the open file if any)
  bool hasFiles() const;

  // S20 files: chunked I/O so one file can span disks.
  // write: begin -> write (returns bytes accepted; less than asked = disk full) -> end(continues)
  bool beginWrite(FileKind kind, uint8_t part);        // FK_ALL / FK_SAMPLE / FK_SEQ; false: see notes above
  // ADDED: begin an ALL file part and record where each bank's raw sample and the sequence sit inside the whole ALL
  // payload (offsets/sizes in bytes from the first payload byte of part 1), so list() can offer `An.bb` / `An.SE`
  // and beginRead() of those entries returns exactly that slice. bankMask bit b (0..15) = bank b+1 present;
  // entries for absent banks are ignored. Pass the same table for every part of the same ALL.
  bool beginWriteAll(uint8_t part, uint16_t bankMask, bool hasSeq, const uint32_t bankOffsets[16],
                     const uint32_t bankBytes[16], uint32_t seqOffset, uint32_t seqBytes);
  uint32_t write(const uint8_t* data, uint32_t n);
  int  endWrite(bool continues);                       // returns the new file's number (for the display), <0 error
  bool clearAll();                                     // "CLEA": erase all files, keep format

  // read an S20 file (or an ALL file's embedded bank/seq slice)
  bool beginRead(const DiskEntry& e);
  uint32_t read(uint8_t* dst, uint32_t n);             // returns bytes read; 0 at end of this part
  bool remove(const DiskEntry& e);                     // DELETE (ALL deletes everything in it)

  // S-series samples
  bool akaiInfo(const DiskEntry& e, AkaiSample& out) const;
  // decode frames [from, from+n) to 16-bit (interleaved when stereo); returns frames written
  uint32_t akaiRead(const DiskEntry& e, uint32_t from, int16_t* dst, uint32_t n) const;

  // host helper behind s20_disk_put_sample: write a single-sample file with these PCM frames.
  // The payload format of a sample file belongs to the machine, so the machine builds it and calls beginWrite/write.

  static constexpr uint32_t BLOCK = 1024;
  static constexpr uint32_t DD_BYTES = 819200, HD_BYTES = 1638400;
  static constexpr uint32_t FILE_HDR = 160;            // S20 per-file header

private:
  uint8_t* buf_ = nullptr;
  uint32_t cap_ = 0, len_ = 0;
  bool present_ = false, protect_ = false, dirty_ = false;
  DiskKind kind_ = DK_NONE;

  // volume geometry (set by identify())
  uint32_t blocks_ = 0;        // 800 / 1600
  uint32_t sys_ = 0;           // reserved blocks at the start (header [+ S3000 directory])
  uint32_t dirOff_ = 0;        // byte offset of the directory
  uint32_t dirMax_ = 0;        // directory entries (64 / 510)
  uint32_t labelOff_ = 0;      // byte offset of the volume label
  bool s900_ = false;

  // open write
  bool wOpen_ = false;
  uint8_t wKind_ = 0, wPart_ = 0;
  int wSlot_ = -1;
  uint16_t wNumber_ = 0;
  uint32_t wFirst_ = 0, wBlock_ = 0, wInBlock_ = 0, wBytes_ = 0, wPartOffset_ = 0;
  // continuation memory (kept across eject / insert)
  uint8_t contKind_ = 0;
  uint16_t contNumber_ = 0;
  uint32_t contOffset_ = 0;

  // open read
  bool rOpen_ = false;
  uint32_t rStart_ = 0, rIdx_ = 0, rBlk_ = 0, rPos_ = 0, rEnd_ = 0;   // file byte positions

  // random-access chain cursors (two: left / right channel), and the S900 decoder state
  struct ChainCache { uint32_t start, idx, blk; bool valid; };
  mutable ChainCache cc_[2] = {{0, 0, 0, false}, {0, 0, 0, false}};
  struct S900Dec {
    bool valid; int slot; uint32_t pos;         // next output frame
    uint32_t bitpos, bitsTotal, gbase, n, rem, gi;
    uint16_t val, inc; uint8_t mode;            // 0 need code, 1 repeat, 2 group, 3 exhausted
  };
  mutable S900Dec dec_ = {false, -1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

  // helpers
  struct Hdr;                   // decoded S20 file header
  struct SInfo;                 // decoded sample file facts
  void resetCursors();
  void identify();
  uint32_t fat(uint32_t b) const;
  void setFat(uint32_t b, uint32_t v);
  uint8_t* ent(uint32_t i) const;
  uint32_t entSize(uint32_t i) const;
  uint32_t entStart(uint32_t i) const;
  bool dataBlock(uint32_t b) const;
  uint32_t nextBlock(uint32_t b) const;      // next block in a chain, or 0xFFFFFFFF
  uint32_t chainLen(uint32_t start, uint32_t maxBlocks) const;
  int32_t chainBlock(int which, uint32_t start, uint32_t idx) const;
  int fileByte(int which, uint32_t start, uint32_t off, uint32_t size) const;
  bool readHdr(uint32_t slot, Hdr& h) const;
  bool sampleFacts(uint32_t slot, SInfo& s) const;
  int  sampleKind(uint32_t slot) const;      // FK_S900/FK_S1000/FK_S3000 or 0
  void entName(uint32_t slot, char* out) const;
  uint32_t freeBlocks() const;
  int  freeSlot() const;
  uint32_t allocBlock();
  void freeChain(uint32_t start);
  void clearEntry(uint32_t slot);
  void writeEmptyVolume();
  bool s20NumberUsed(uint8_t type, uint16_t num) const;
  uint16_t s20NextNumber(uint8_t type) const;
  void updateContinuedFlag();
  bool beginWriteImpl(FileKind kind, uint8_t part, uint16_t bankMask, bool hasSeq, const uint32_t* bankOffsets,
                      const uint32_t* bankBytes, uint32_t seqOffset, uint32_t seqBytes);
  bool akaiResolve(const DiskEntry& e, SInfo& l, SInfo& r) const;
  int16_t s900Next(const SInfo& s) const;
};

} // namespace s20

#include "S20DiskImpl.h"
