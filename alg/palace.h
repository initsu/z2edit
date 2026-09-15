#ifndef Z2UTIL_ALG_PALACE_H
#define Z2UTIL_ALG_PALACE_H

#include <cstdint>
#include <vector>

#include "nes/mapper.h"

namespace z2util {

// Determines which palace (1-7) a sideview area belongs to, and the
// overworld region and connector slot (location_id) the palace is entered
// from.
//
// The palace entrances always sit at fixed slots in the overworld
// connector tables: slots 52, 53 and 54 in the west and east Hyrule tables
// and slot 52 in the Maze Island table.  Reading those slots yields the
// world (3, 4 or 5) and area each palace starts at, so the area ranges are
// deduced from the ROM rather than from the config.
class PalaceLayout {
  public:
    explicit PalaceLayout(Mapper* mapper);

    // Returns the palace (1-7) that (world, map) belongs to, or 0 if the
    // area is not part of any palace.  World 5 always returns 7.
    int PalaceNumber(int world, int map) const;

    // Returns the overworld region the palace in (world, map) is entered
    // from (0 west Hyrule, 2 east Hyrule, 3 Maze Island), or 0 if the
    // area is not part of any palace.
    int Region(int world, int map) const;

    // Returns the connector table slot (location_id) of the palace entrance
    // for (world, map), or 0 if the area is not part of any palace.
    int LocationID(int world, int map) const;

  private:
    struct Entrance {
        uint8_t map;       // First area of the palace.
        uint8_t palace;    // Palace number (1, 2, 5 / 3, 4, 6 / 7).
        uint8_t region;    // Overworld the entrance sits on.
        uint8_t location;  // Connector table slot of the entrance.
    };
    void Scan(Mapper* mapper);
    int FindIndex(const std::vector<Entrance>& entries, int map) const;

    std::vector<Entrance> world3_;  // Sorted by area.
    std::vector<Entrance> world4_;
    uint8_t world5_region_ = 0;
    uint8_t world5_location_ = 0;
};

// Convenience wrappers which scan the connector tables once.
int PalaceNumber(Mapper* mapper, int world, int map);
int PalaceRegion(Mapper* mapper, int world, int map);
int PalaceLocationID(Mapper* mapper, int world, int map);

}  // namespace z2util
#endif  // Z2UTIL_ALG_PALACE_H