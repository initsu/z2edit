#include <cstdio>
#include <string>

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

int failures = 0;

#define CHECK(cond, ...) do {                                                   \
    if (!(cond)) {                                                              \
        printf("FAIL %s:%d: ", __FILE__, __LINE__);                             \
        printf(__VA_ARGS__);                                                    \
        printf("\n");                                                           \
        failures++;                                                             \
    }                                                                           \
} while(0)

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

void TestVanillaLayout(Cartridge* cart) {
    // Mirrors the vanilla zelda2-test.nes connector data.
    SetSlot(cart, kWestBase, 52, 0x00, 0x0c);   // W3 map 0,  dov 0.
    SetSlot(cart, kWestBase, 53, 0x0e, 0x0c);   // W3 map 14, dov 0.
    SetSlot(cart, kWestBase, 54, 0x00, 0x10);   // W4 map 0,  dov 0.
    SetSlot(cart, kEastBase, 52, 0x21, 0x0e);   // W3 map 33, dov 2.
    SetSlot(cart, kEastBase, 53, 0x22, 0x12);   // W4 map 34, dov 2.
    SetSlot(cart, kEastBase, 54, 0x00, 0x16);   // W5 map 0,  dov 2.
    SetSlot(cart, kMazeBase, 52, 0x0b, 0x13);   // W4 map 11, dov 3.
}

}  // namespace

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    Cartridge cart;
    cart.LoadRom(MakeRom());
    TestVanillaLayout(&cart);
    ReadOnlyMapper mapper(&cart);
    ConfigLoader<z2util::RomInfo>::Get()->Parse(kConfig);
    z2util::PalaceLayout layout(&mapper);

    // ---- World 3: entrance maps {0, 14, 33} -> palaces {1, 2, 5}. ----
    CHECK(layout.PalaceNumber(3, 0) == 1, "W3 map 0 -> palace 1");
    CHECK(layout.PalaceNumber(3, 13) == 1, "W3 map 13 -> palace 1");
    CHECK(layout.PalaceNumber(3, 14) == 2, "W3 map 14 -> palace 2");
    CHECK(layout.PalaceNumber(3, 32) == 2, "W3 map 32 -> palace 2");
    CHECK(layout.PalaceNumber(3, 33) == 5, "W3 map 33 -> palace 5");
    CHECK(layout.PalaceNumber(3, 63) == 5, "W3 map 63 -> palace 5");

    // ---- World 4: entrance maps {0, 11, 34} -> palaces {3, 4, 6}. ----
    CHECK(layout.PalaceNumber(4, 0) == 3, "W4 map 0 -> palace 3");
    CHECK(layout.PalaceNumber(4, 10) == 3, "W4 map 10 -> palace 3");
    CHECK(layout.PalaceNumber(4, 11) == 4, "W4 map 11 -> palace 4");
    CHECK(layout.PalaceNumber(4, 33) == 4, "W4 map 33 -> palace 4");
    CHECK(layout.PalaceNumber(4, 34) == 6, "W4 map 34 -> palace 6");
    CHECK(layout.PalaceNumber(4, 63) == 6, "W4 map 63 -> palace 6");

    // ---- World 5 (Great Palace) is always palace 7. ----
    CHECK(layout.PalaceNumber(5, 0) == 7, "W5 map 0 -> palace 7");
    CHECK(layout.PalaceNumber(5, 57) == 7, "W5 map 57 -> palace 7");

    // ---- Non-palace worlds return 0. ----
    CHECK(layout.PalaceNumber(0, 5) == 0, "World 0 -> no palace");
    CHECK(layout.PalaceNumber(1, 5) == 0, "Town world -> no palace");
    CHECK(layout.PalaceNumber(2, 5) == 0, "World 2 -> no palace");
    CHECK(layout.PalaceNumber(6, 5) == 0, "World 6 -> no palace");

    // ---- Regions come from the entrance's destination overworld. ----
    CHECK(layout.Region(3, 5) == 0, "P1 region west Hyrule");
    CHECK(layout.Region(3, 20) == 0, "P2 region west Hyrule");
    CHECK(layout.Region(3, 40) == 2, "P5 region east Hyrule");
    CHECK(layout.Region(4, 5) == 0, "P3 region west Hyrule");
    CHECK(layout.Region(4, 20) == 3, "P4 region maze island");
    CHECK(layout.Region(4, 40) == 2, "P6 region east Hyrule");
    CHECK(layout.Region(5, 0) == 2, "P7 region east Hyrule");
    CHECK(layout.Region(0, 5) == 0, "Non-palace world region 0");

    // ---- Location ids (connector slots) of each palace entrance. ----
    CHECK(layout.LocationID(3, 5) == 52, "P1 entrance slot 52 west");
    CHECK(layout.LocationID(3, 20) == 53, "P2 entrance slot 53 west");
    CHECK(layout.LocationID(3, 40) == 52, "P5 entrance slot 52 east");
    CHECK(layout.LocationID(4, 5) == 54, "P3 entrance slot 54 west");
    CHECK(layout.LocationID(4, 20) == 52, "P4 entrance slot 52 maze");
    CHECK(layout.LocationID(4, 40) == 53, "P6 entrance slot 53 east");
    CHECK(layout.LocationID(5, 0) == 54, "P7 entrance slot 54 east");
    CHECK(layout.LocationID(0, 5) == 0, "Non-palace world location 0");

    // ---- Free-function wrappers rescan from the mapper. ----
    CHECK(z2util::PalaceNumber(&mapper, 3, 20) == 2, "PalaceNumber W3 map 20");
    CHECK(z2util::PalaceNumber(&mapper, 4, 20) == 4, "PalaceNumber W4 map 20");
    CHECK(z2util::PalaceRegion(&mapper, 4, 20) == 3, "PalaceRegion W4 map 20");
    CHECK(z2util::PalaceRegion(&mapper, 3, 40) == 2, "PalaceRegion W3 map 40");
    CHECK(z2util::PalaceNumber(&mapper, 2, 20) == 0, "PalaceNumber world 2");
    CHECK(z2util::PalaceLocationID(&mapper, 3, 20) == 53,
          "PalaceLocationID W3 map 20");
    CHECK(z2util::PalaceLocationID(&mapper, 5, 0) == 54,
          "PalaceLocationID W5 map 0");

    // ---- Shuffled layout: ranges are deduced from the ROM, not fixed. ----
    // Rearrange the connector tables so palace identities and area bounds
    // change; the layout must track the new data.
    {
        Cartridge cart2;
        cart2.LoadRom(MakeRom());
        SetSlot(&cart2, kWestBase, 52, 0x04, 0x0c);   // W3 map 4,  dov 0.
        SetSlot(&cart2, kWestBase, 53, 0x10, 0x0c);   // W3 map 16, dov 0.
        SetSlot(&cart2, kWestBase, 54, 0x02, 0x10);   // W4 map 2,  dov 0.
        SetSlot(&cart2, kEastBase, 52, 0x28, 0x0e);   // W3 map 40, dov 2.
        SetSlot(&cart2, kEastBase, 53, 0x30, 0x12);   // W4 map 48, dov 2.
        SetSlot(&cart2, kEastBase, 54, 0x00, 0x16);   // W5 map 0,  dov 2.
        SetSlot(&cart2, kMazeBase, 52, 0x0f, 0x13);   // W4 map 15, dov 3.
        ReadOnlyMapper mapper2(&cart2);
        z2util::PalaceLayout layout2(&mapper2);

        CHECK(layout2.PalaceNumber(3, 3) == 0, "Shuffled W3 map below P1");
        CHECK(layout2.PalaceNumber(3, 5) == 1, "Shuffled W3 map 5 -> palace 1");
        CHECK(layout2.PalaceNumber(3, 16) == 2, "Shuffled W3 map 16 -> 2");
        CHECK(layout2.PalaceNumber(3, 39) == 2, "Shuffled W3 map 39 -> 2");
        CHECK(layout2.PalaceNumber(3, 40) == 5, "Shuffled W3 map 40 -> 5");
        CHECK(layout2.PalaceNumber(4, 1) == 0, "Shuffled W4 map below P3");
        CHECK(layout2.PalaceNumber(4, 14) == 3, "Shuffled W4 map 14 -> 3");
        CHECK(layout2.PalaceNumber(4, 15) == 4, "Shuffled W4 map 15 -> 4");
        CHECK(layout2.PalaceNumber(4, 47) == 4, "Shuffled W4 map 47 -> 4");
        CHECK(layout2.PalaceNumber(4, 48) == 6, "Shuffled W4 map 48 -> 6");
        CHECK(layout2.Region(3, 20) == 0, "Shuffled P2 region 0");
        CHECK(layout2.Region(3, 50) == 2, "Shuffled P5 region 2");
        CHECK(layout2.Region(4, 30) == 3, "Shuffled P4 region 3");
        CHECK(layout2.Region(4, 60) == 2, "Shuffled P6 region 2");
        CHECK(layout2.Region(5, 1) == 2, "Shuffled P7 region 2");
        CHECK(layout2.LocationID(3, 5) == 52, "Shuffled P1 slot 52");
        CHECK(layout2.LocationID(3, 20) == 53, "Shuffled P2 slot 53");
        CHECK(layout2.LocationID(3, 40) == 52, "Shuffled P5 slot 52");
        CHECK(layout2.LocationID(4, 15) == 52, "Shuffled P4 slot 52 maze");
        CHECK(layout2.LocationID(4, 48) == 53, "Shuffled P6 slot 53");
        CHECK(layout2.LocationID(5, 1) == 54, "Shuffled P7 slot 54");
    }

    // ---- Empty connector tables: no palaces at all. ----
    {
        Cartridge cart3;
        cart3.LoadRom(MakeRom());
        ReadOnlyMapper mapper3(&cart3);
        z2util::PalaceLayout layout3(&mapper3);

        CHECK(layout3.PalaceNumber(3, 20) == 0, "No W3 palaces");
        CHECK(layout3.PalaceNumber(4, 20) == 0, "No W4 palaces");
        CHECK(layout3.PalaceNumber(5, 20) == 7, "No W5 palace but 7");
        CHECK(layout3.Region(5, 20) == 0, "No W5 palace region 0");
        CHECK(layout3.LocationID(3, 20) == 0, "No W3 palace location 0");
        CHECK(layout3.LocationID(4, 20) == 0, "No W4 palace location 0");
        CHECK(layout3.LocationID(5, 20) == 0, "No W5 palace location 0");
    }

    if (failures) {
        printf("%d test(s) failed.\n", failures);
        return 1;
    }
    printf("All palace tests passed.\n");
    return 0;
}