#include "alg/palace.h"

#include <algorithm>
#include <tuple>
#include <utility>
#include <vector>

#include "proto/rominfo.pb.h"
#include "util/config.h"

namespace z2util {

namespace {

// Layout of a connector table: the y, x, z and w bytes of the 63 entries
// are stored as four 63-byte arrays, so entry i's fields live at the
// offsets below.
constexpr int kOffsetZ = 0x7e;
constexpr int kOffsetW = 0xbd;

// Entry encoding: the area is the low 6 bits of z, the destination world
// is bits 2-4 of w, and the destination overworld is the low 2 bits of w.
constexpr int kMapMask = 0x3f;
constexpr int kWorldShift = 2;
constexpr int kWorldMask = 0x1c;
constexpr int kDestOverworldMask = 0x3;

// The palace entrances always occupy these location slots.
constexpr int kPalaceSlotWest[3] = {52, 53, 54};
constexpr int kPalaceSlotEast[3] = {52, 53, 54};
constexpr int kPalaceSlotMaze = 52;

// Palace identities, in order of their entrance areas within each world.
constexpr int kPalaces3[3] = {1, 2, 5};
constexpr int kPalaces4[3] = {3, 4, 6};

}  // namespace

PalaceLayout::PalaceLayout(Mapper* mapper) {
    Scan(mapper);
}

int PalaceLayout::PalaceNumber(int world, int map) const {
    if (world == 5)
        return 7;
    const std::vector<Entrance>* entries =
        (world == 3) ? &world3_ : (world == 4) ? &world4_ : nullptr;
    if (!entries)
        return 0;
    int i = FindIndex(*entries, map);
    return i < 0 ? 0 : (*entries)[i].palace;
}

int PalaceLayout::Region(int world, int map) const {
    if (world == 5)
        return world5_region_;
    const std::vector<Entrance>* entries =
        (world == 3) ? &world3_ : (world == 4) ? &world4_ : nullptr;
    if (!entries)
        return 0;
    int i = FindIndex(*entries, map);
    return i < 0 ? 0 : (*entries)[i].region;
}

int PalaceLayout::LocationID(int world, int map) const {
    if (world == 5)
        return world5_location_;
    const std::vector<Entrance>* entries =
        (world == 3) ? &world3_ : (world == 4) ? &world4_ : nullptr;
    if (!entries)
        return 0;
    int i = FindIndex(*entries, map);
    return i < 0 ? 0 : (*entries)[i].location;
}

int PalaceLayout::FindIndex(const std::vector<Entrance>& entries,
                            int map) const {
    if (entries.empty())
        return -1;
    for(size_t i = 0; i < entries.size(); i++) {
        if (map < entries[i].map)
            return (i == 0) ? -1 : int(i - 1);
    }
    return int(entries.size() - 1);
}

void PalaceLayout::Scan(Mapper* mapper) {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    std::vector<std::tuple<int, int, int>> raw3, raw4, raw5;  // (area, region, loc)

    for(const auto& m : ri.map()) {
        if (m.type() != MapType::OVERWORLD || !m.has_connector())
            continue;
        const int* slots = nullptr;
        int nslots = 0;
        if (m.subworld() == 0) {
            if (m.overworld() == 0) {
                slots = kPalaceSlotWest;
                nslots = 3;
            } else if (m.overworld() == 2) {
                slots = kPalaceSlotEast;
                nslots = 3;
            }
        } else if (m.overworld() == 2 && m.subworld() == 1) {
            slots = &kPalaceSlotMaze;
            nslots = 1;
        }
        if (!slots)
            continue;
        for(int i = 0; i < nslots; i++) {
            uint8_t y = mapper->Read(m.connector(), slots[i] + 0x00);
            if (!y)
                continue;  // Unused location.
            uint8_t z = mapper->Read(m.connector(), slots[i] + kOffsetZ);
            uint8_t w = mapper->Read(m.connector(), slots[i] + kOffsetW);
            int world = (w & kWorldMask) >> kWorldShift;
            int map = z & kMapMask;
            int region = (w & kDestOverworldMask) ? (w & kDestOverworldMask)
                                                  : m.overworld();
            auto entry = std::make_tuple(map, region, slots[i]);
            switch(world) {
                case 3: raw3.emplace_back(entry); break;
                case 4: raw4.emplace_back(entry); break;
                case 5: raw5.emplace_back(entry); break;
                default: break;
            }
        }
    }

    auto build = [](std::vector<std::tuple<int, int, int>>* raw,
                    std::vector<Entrance>* dst, const int* palaces) {
        std::sort(raw->begin(), raw->end());
        for(size_t i = 0; i < raw->size() && i < 3; i++) {
            dst->push_back(Entrance{uint8_t(std::get<0>((*raw)[i])),
                                    uint8_t(palaces[i]),
                                    uint8_t(std::get<1>((*raw)[i])),
                                    uint8_t(std::get<2>((*raw)[i]))});
        }
    };
    build(&raw3, &world3_, kPalaces3);
    build(&raw4, &world4_, kPalaces4);
    if (!raw5.empty()) {
        world5_region_ = uint8_t(std::get<1>(raw5[0]));
        world5_location_ = uint8_t(std::get<2>(raw5[0]));
    }
}

int PalaceNumber(Mapper* mapper, int world, int map) {
    return PalaceLayout(mapper).PalaceNumber(world, map);
}

int PalaceRegion(Mapper* mapper, int world, int map) {
    return PalaceLayout(mapper).Region(world, map);
}

int PalaceLocationID(Mapper* mapper, int world, int map) {
    return PalaceLayout(mapper).LocationID(world, map);
}

}  // namespace z2util