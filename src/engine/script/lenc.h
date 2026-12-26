// The PC build's encrypted scripts (.lenc): Telltale's Blowfish, ECB over whole 8-byte blocks
// (a shorter tail stays as it is). Key schedule and encryption are standard Blowfish; decryption
// uses the subkeys in a changed order: 17, 16 ... 5, then 2, 1, 4, 3 and 0 (PC 0x5ac6a0).
// The key (55 bytes, every chapter has its own; PC 0x846810 in chapter 1) and the tables (P 0x8478c8,
// S 0x8468c8) are read from the user's own MonkeyIsland101.exe ... 105.exe (2011 builds) - nothing
// of them is stored in this project. The tables are found by their first bytes, so that every
// chapter's exe will do; the key stands 0xb8 before them.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace tt {
namespace lenc {

// Reads key and tables from the exe; false (and why in *err) if it is not one of these.
bool init_from_exe(const char *exe_path, std::string *err);
// The same with the MonkeyIsland10<chapter>.exe in the data folder or the one above it (where it is in the PC install:
// <game>/MonkeyIsland101.exe, <game>/Pack/*.ttarch). The chapter's number; 0: none there, or not one of these (*err).
int init_from_data(std::string *err);
bool ready();
// Decrypts in place (whole 8-byte blocks).
void decrypt(uint8_t *data, size_t size);

}  // namespace lenc
}  // namespace tt
