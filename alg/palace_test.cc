#include <string>

#include <catch2/catch_test_macros.hpp>

#include "alg/palace.h"
#include "nes/cartridge.h"
#include "nes/mapper.h"
#include "proto/rominfo.pb.h"
#include "util/config.h"

namespace {

// A mapper which only needs the base-class PRG reads; the emulated CPU
// address space is never used by PalaceLayout.
class ReadOnlyMapper : public Mapper {
  public:
    using Mapper::Mapper;
    uint8_t Read(uint16_t addr) override { return 0; }
    void Write(uint16_t addr, uint8_t val) override {}
};

// Builds an in-memory iNES image with 8 16KB PRG banks of zeros.
std::string MakeRom() {
    std::string rom;
    rom += "NES\x1a";
    rom += static_cast<char>(8);   // PRG banks.
    rom += static_cast<char>(0);   // CHR banks.
    rom += static_cast<char>(0);   // Flags.
    rom += static_cast<char>(0);   // Flags / mapper.
    rom.append(8, '\0');
    rom.append(8 * 16384, '\0');
    return rom;
}

// Correspond to the overworld connector tables in content/maps.textpb:
//   west_hyrule   bank 1, 0x861f
//   east_hyrule   bank 2, 0x861f
//   maze_island   bank 2, 0xa0fc
constexpr int kWestBase = 0x4000 + 0x061f;
constexpr int kEastBase = 0x8000 + 0x061f;
constexpr int kMazeBase = 0x8000 + 0x20fc;

// Writes the connector entry for one location slot.  y must be nonzero for
// the slot to be considered used.
void SetSlot(Cartridge* cart, int base, int slot, uint8_t z, uint8_t w) {
    cart->WritePrg(base + slot, 0x01);
    cart->WritePrg(base + slot + 0x3f, 0x00);
    cart->WritePrg(base + slot + 0x7e, z);
    cart->WritePrg(base + slot + 0xbd, w);
}

const char kConfig[] = R"(
map {
    name: "west_hyrule overworld"
    type: OVERWORLD
    connector: { bank: 1 address: 0x861f }
    overworld: 0
    subworld: 0
}
map {
    name: "east_hyrule overworld"
    type: OVERWORLD
    connector: { bank: 2 address: 0x861f }
    overworld: 2
    subworld: 0
}
map {
    name: "maze_island overworld"
    type: OVERWORLD
    connector: { bank: 2 address: 0xa0fc }
    overworld: 2
    subworld: 1
}
)";

void SetVanillaSlots(Cartridge* cart) {
    // Mirrors the vanilla zelda2-test.nes connector data.
    SetSlot(cart, kWestBase, 52, 0x00, 0x0c);   // W3 map 0,  dov 0.
    SetSlot(cart, kWestBase, 53, 0x0e, 0x0c);   // W3 map 14, dov 0.
    SetSlot(cart, kWestBase, 54, 0x00, 0x10);   // W4 map 0,  dov 0.
    SetSlot(cart, kEastBase, 52, 0x21, 0x0e);   // W3 map 33, dov 2.
    SetSlot(cart, kEastBase, 53, 0x22, 0x12);   // W4 map 34, dov 2.
    SetSlot(cart, kEastBase, 54, 0x00, 0x16);   // W5 map 0,  dov 2.
    SetSlot(cart, kMazeBase, 52, 0x0b, 0x13);   // W4 map 11, dov 3.
}

struct PalaceFixture {
    PalaceFixture() {
        ConfigLoader<z2util::RomInfo>::MutableConfig()->Clear();
        ConfigLoader<z2util::RomInfo>::Get()->Parse(kConfig);
        cart.LoadRom(MakeRom());
    }

    ~PalaceFixture() { ConfigLoader<z2util::RomInfo>::MutableConfig()->Clear(); }

    Cartridge cart;
    ReadOnlyMapper mapper{&cart};
};

}  // namespace

TEST_CASE_METHOD(PalaceFixture, "Vanilla palace connectors identify room ranges",
                 "[z2edit][rom][palace]") {
    SetVanillaSlots(&cart);
    z2util::PalaceLayout layout(&mapper);

    // ---- World 3: entrance maps {0, 14, 33} -> palaces {1, 2, 5}. ----
    CHECK(layout.PalaceNumber(3, 0) == 1);
    CHECK(layout.PalaceNumber(3, 13) == 1);
    CHECK(layout.PalaceNumber(3, 14) == 2);
    CHECK(layout.PalaceNumber(3, 32) == 2);
    CHECK(layout.PalaceNumber(3, 33) == 5);
    CHECK(layout.PalaceNumber(3, 63) == 5);

    // ---- World 4: entrance maps {0, 11, 34} -> palaces {3, 4, 6}. ----
    CHECK(layout.PalaceNumber(4, 0) == 3);
    CHECK(layout.PalaceNumber(4, 10) == 3);
    CHECK(layout.PalaceNumber(4, 11) == 4);
    CHECK(layout.PalaceNumber(4, 33) == 4);
    CHECK(layout.PalaceNumber(4, 34) == 6);
    CHECK(layout.PalaceNumber(4, 63) == 6);

    // ---- World 5 (Great Palace) is always palace 7. ----
    CHECK(layout.PalaceNumber(5, 0) == 7);
    CHECK(layout.PalaceNumber(5, 57) == 7);

    // ---- Non-palace worlds return 0. ----
    CHECK(layout.PalaceNumber(0, 5) == 0);
    CHECK(layout.PalaceNumber(1, 5) == 0);
    CHECK(layout.PalaceNumber(2, 5) == 0);
    CHECK(layout.PalaceNumber(6, 5) == 0);
}

TEST_CASE_METHOD(PalaceFixture, "Vanilla palace connectors identify regions and entrance slots",
                 "[z2edit][rom][palace]") {
    SetVanillaSlots(&cart);
    z2util::PalaceLayout layout(&mapper);

    // ---- Regions come from the entrance's destination overworld. ----
    CHECK(layout.Region(3, 5) == 0);
    CHECK(layout.Region(3, 20) == 0);
    CHECK(layout.Region(3, 40) == 2);
    CHECK(layout.Region(4, 5) == 0);
    CHECK(layout.Region(4, 20) == 3);
    CHECK(layout.Region(4, 40) == 2);
    CHECK(layout.Region(5, 0) == 2);
    CHECK(layout.Region(0, 5) == 0);

    // ---- Location ids (connector slots) of each palace entrance. ----
    CHECK(layout.LocationID(3, 5) == 52);
    CHECK(layout.LocationID(3, 20) == 53);
    CHECK(layout.LocationID(3, 40) == 52);
    CHECK(layout.LocationID(4, 5) == 54);
    CHECK(layout.LocationID(4, 20) == 52);
    CHECK(layout.LocationID(4, 40) == 53);
    CHECK(layout.LocationID(5, 0) == 54);
    CHECK(layout.LocationID(0, 5) == 0);
}

TEST_CASE_METHOD(PalaceFixture, "Palace lookup helpers read the connector tables",
                 "[z2edit][rom][palace]") {
    SetVanillaSlots(&cart);

    CHECK(z2util::PalaceNumber(&mapper, 3, 20) == 2);
    CHECK(z2util::PalaceNumber(&mapper, 4, 20) == 4);
    CHECK(z2util::PalaceRegion(&mapper, 4, 20) == 3);
    CHECK(z2util::PalaceRegion(&mapper, 3, 40) == 2);
    CHECK(z2util::PalaceNumber(&mapper, 2, 20) == 0);
    CHECK(z2util::PalaceLocationID(&mapper, 3, 20) == 53);
    CHECK(z2util::PalaceLocationID(&mapper, 5, 0) == 54);
}

TEST_CASE_METHOD(PalaceFixture, "Palace lookup follows rearranged connector entries",
                 "[z2edit][rom][palace]") {
    // Rearrange the connector tables so palace identities and area bounds
    // change; the layout must track the new data.
    SetSlot(&cart, kWestBase, 52, 0x04, 0x0c);   // W3 map 4,  dov 0.
    SetSlot(&cart, kWestBase, 53, 0x10, 0x0c);   // W3 map 16, dov 0.
    SetSlot(&cart, kWestBase, 54, 0x02, 0x10);   // W4 map 2,  dov 0.
    SetSlot(&cart, kEastBase, 52, 0x28, 0x0e);   // W3 map 40, dov 2.
    SetSlot(&cart, kEastBase, 53, 0x30, 0x12);   // W4 map 48, dov 2.
    SetSlot(&cart, kEastBase, 54, 0x00, 0x16);   // W5 map 0,  dov 2.
    SetSlot(&cart, kMazeBase, 52, 0x0f, 0x13);   // W4 map 15, dov 3.
    z2util::PalaceLayout layout(&mapper);

    CHECK(layout.PalaceNumber(3, 3) == 0);
    CHECK(layout.PalaceNumber(3, 5) == 1);
    CHECK(layout.PalaceNumber(3, 16) == 2);
    CHECK(layout.PalaceNumber(3, 39) == 2);
    CHECK(layout.PalaceNumber(3, 40) == 5);
    CHECK(layout.PalaceNumber(4, 1) == 0);
    CHECK(layout.PalaceNumber(4, 14) == 3);
    CHECK(layout.PalaceNumber(4, 15) == 4);
    CHECK(layout.PalaceNumber(4, 47) == 4);
    CHECK(layout.PalaceNumber(4, 48) == 6);
    CHECK(layout.Region(3, 20) == 0);
    CHECK(layout.Region(3, 50) == 2);
    CHECK(layout.Region(4, 30) == 3);
    CHECK(layout.Region(4, 60) == 2);
    CHECK(layout.Region(5, 1) == 2);
    CHECK(layout.LocationID(3, 5) == 52);
    CHECK(layout.LocationID(3, 20) == 53);
    CHECK(layout.LocationID(3, 40) == 52);
    CHECK(layout.LocationID(4, 15) == 52);
    CHECK(layout.LocationID(4, 48) == 53);
    CHECK(layout.LocationID(5, 1) == 54);
}

TEST_CASE_METHOD(PalaceFixture, "Empty connector tables preserve the Great Palace fallback",
                 "[z2edit][rom][palace]") {
    z2util::PalaceLayout layout(&mapper);

    CHECK(layout.PalaceNumber(3, 20) == 0);
    CHECK(layout.PalaceNumber(4, 20) == 0);
    CHECK(layout.PalaceNumber(5, 20) == 7);
    CHECK(layout.Region(5, 20) == 0);
    CHECK(layout.LocationID(3, 20) == 0);
    CHECK(layout.LocationID(4, 20) == 0);
    CHECK(layout.LocationID(5, 20) == 0);
}
