#include <cstdlib>
#include <algorithm>
#include <vector>
#include "imwidget/map_command.h"

#include "imwidget/error_dialog.h"
#include "imwidget/imapp.h"
#include "imwidget/imutil.h"
#include "imwidget/overworld_encounters.h"
#include "imwidget/simplemap.h"
#include "imgui.h"
#include "nes/enemylist.h"
#include "util/config.h"
#include "absl/strings/str_cat.h"

namespace z2util {

const DecompressInfo* MapCommand::info_[NR_AREAS][NR_SETS][16];
const char* MapCommand::object_names_[NR_AREAS][NR_SETS][16];
const char* MapCommand::collectable_names_[MAX_COLLECTABLE];
void MapCommand::Init() {
    static bool done;
    static char names[NR_AREAS][NR_SETS][16][64];
    static char collectable[MAX_COLLECTABLE][32];
    if (done)
        return;
    memset(info_, 0, sizeof(info_));
    memset(object_names_, 0, sizeof(object_names_));
    for(int i=0; i<NR_AREAS; i++) {
        for(int j=0; j<NR_SETS; j++) {
            for(int k=0; k<16; k++) {
                if (j==0 && k==15) {
                    sprintf(names[i][j][k], "%02x: collectable",
                            (j==0 || j==3)? k : k<<4);
                } else {
                    sprintf(names[i][j][k], "%02x: ???",
                            (j==0 || j==3)? k : k<<4);
                }
                object_names_[i][j][k] = names[i][j][k];
            }
        }
    }
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    for(const auto& d : ri.decompress()) {
        int id = d.id();
        int val = id;
        if (id & 0xF0) {
            id >>= 4;
        }
        snprintf(names[d.area()][d.type()][id], 63,
                 "%02x: %s", val, d.comment().c_str());
        info_[d.area()][d.type()][id] = &d;
    }
    for(int i=0; i<MAX_COLLECTABLE; i++) {
        const auto& c = ri.items().info().find(i);
        if (c == ri.items().info().end()) {
            snprintf(collectable[i], 31, "%02x: ???", i);
        } else {
            snprintf(collectable[i], 31, "%02x: %s", i, c->second.name().c_str());
        }
        collectable_names_[i] = collectable[i];
    }
    done = true;
}

MapCommand::MapCommand(const MapHolder* holder, uint8_t position,
                       uint8_t object, uint8_t extra)
  : id_(UniqueID()),
    holder_(holder),
    show_origin_(true),
    position_(position),
    object_(object),
    extra_(extra),
    summary_(nullptr)
{
    data_.x = position_ & 0xf;
    data_.y = position_ >> 4;
    Init();
}

MapCommand::MapCommand(const MapHolder* holder, int x0, uint8_t position,
                       uint8_t object, uint8_t extra)
  : MapCommand(holder, position, object, extra)
{
    if (data_.y == 14) {
        data_.absx = data_.x * 16;
    } else {
        data_.absx = data_.x + x0;
    }
}

MapCommand::MapCommand(const MapCommand& other)
  : id_(UniqueID()),
    holder_(other.holder_),
    show_origin_(other.show_origin_),
    position_(other.position_),
    object_(other.object_),
    extra_(other.extra_),
    data_(other.data_),
    summary_(nullptr) {}

MapCommand MapCommand::Copy() {
    MapCommand copy = *this;
    copy.id_ = UniqueID();
    return copy;
}

bool MapCommand::Draw(bool abscoord, bool popup) {
    bool changed = false;
    const char *xpos = "x position";
    const char *ypos = "y position";
    if (data_.y == 13) {
        summary_ = ypos = "new floor ";
    } else if (data_.y == 14) {
        summary_ = ypos = "x skip    ";
        xpos = "to screen#";
    } else if (data_.y == 15) {
        ypos = "extra obj ";
    }

    ImGui::PushID(id_);
    ImGui::PushItemWidth(100);
    changed |= ImGui::InputInt(ypos, &data_.y);
    Clamp(&data_.y, 0, 15);

    if (!popup) ImGui::SameLine();
    if (data_.y != 14 && abscoord) {
        changed |= ImGui::InputInt(xpos, &data_.absx);
        Clamp(&data_.absx, 0, 63);
    } else {
        changed |= ImGui::InputInt(xpos, &data_.x);
        Clamp(&data_.x, 0, 15);
    }

    if (data_.y == 13 || data_.y == 14) {
        if (!popup) ImGui::SameLine();
        int val = object_;
        if (ImGui::InputInt("param", &val)) {
            object_ = val;
            changed |= true;
        }
    } else {
        int n = 0;
        int large_start = 0;
        int extra_start = 0;
        int extra_small_start = 0;
        int type = holder_->map().type();
        int oindex = 1 + !!(holder_->flags() & 0x80);

        for(int i=0; i<NR_SETS; i++) {
            if (i==1) large_start = n;
            if (i==3) extra_small_start = n;
            if (i==4) extra_start = n;
            if ((i==1 || i==2) && i != oindex)
                continue;
            for(int j=0; j<16; j++) {
                names_[n++] = object_names_[type][i][j];
            }
        }

        if (data_.y == 15) {
            // y==15 means objects in the "extra" object set, which is not
            // to be confused with the extra_ data element, meant to hold
            // the ID of collectable items.
            if ((object_ & 0xF0) == 0) {
                oindex = 3;
                data_.object = extra_small_start + object_;
                data_.param = 0;
            } else {
                oindex = 4;
                data_.object = extra_start + (object_ >> 4);
                data_.param = object_ & 0x0F;
            }
        } else if ((object_ & 0xF0) == 0) {
            oindex = 0;
            data_.object = object_ & 0x0F;
            data_.param = 0;
        } else {
            data_.object = large_start + (object_ >> 4);
            data_.param = object_ & 0x0F;
        }
        data_.extra = extra_;

        ImGui::PushItemWidth(200);
        if (!popup) ImGui::SameLine();
        changed |= ImGui::Combo("id", &data_.object, names_, n);
        summary_ = names_[data_.object];
        ImGui::PopItemWidth();
        if (changed) {
            printf("changed to %d (%02x) %s\n", data_.object, data_.object,
                    names_[data_.object]);
        }

        // All of the object names start with their ID in hex, so we just
        // parse the value out of the name.
        object_ = strtoul(names_[data_.object], 0, 16);

        // If the index from the combobox is >= the "extra" items, then
        // set y to the magic 'extra items' value.
        if (data_.object >= extra_small_start) {
            data_.y = 15;
        } else if (data_.object < extra_small_start && data_.y == 15) {
            data_.y = 12;
        }
        if (oindex !=0 && oindex != 3) {
            if (!popup) ImGui::SameLine();
            changed |= ImGui::InputInt("param", &data_.param);
            Clamp(&data_.param, 0, 15);
            object_ |= data_.param;
        } else if (object_ == 15) {
            if (!popup) ImGui::SameLine();
            ImGui::PushItemWidth(200);
            changed |= ImGui::Combo("##collectable", &data_.extra,
                                    collectable_names_, MAX_COLLECTABLE);
            summary_ = collectable_names_[data_.extra];
            ImGui::PopItemWidth();
            extra_ = data_.extra;
        }
        if (is_elevator()) {
            ImGui::Text("elevator y: 0x%02x (param %d)",
                        elevator_y(), object_ & 0x0F);
        }
    }
    ImGui::PopItemWidth();
    ImGui::PopID();

    return changed;
}

MapCommand::DrawResult MapCommand::DrawPopup(float scale) {
    DrawResult result = DR_NONE;
    ImVec2 pos = ImGui::GetCursorPos();
    ImVec2 abs = ImGui::GetCursorScreenPos();
    uint32_t color = 0xFFFFFFFF;
    auto* draw = ImGui::GetWindowDrawList();
    float size = 16.0 * scale;
    float yp = data_.y;
    if (yp > 13) yp = 13;

    if (show_origin_) {
        ImVec2 a = ImVec2(abs.x + data_.absx * size, abs.y + yp * size);
        ImVec2 b = ImVec2(a.x + size, a.y + size);
        draw->AddRect(a, b, color, 0, 2.0f, 0);
        if (data_.y == 13) {
            // New floor
            for(int i=0; i<16; i+=4) {
                ImVec2 a = ImVec2(abs.x + data_.absx * size + (i + 4) * scale,
                                  abs.y + yp * size + 8 * scale);
                ImVec2 b = ImVec2(abs.x + data_.absx * size + (i + 0) * scale,
                                  abs.y + yp * size + 14 * scale);
                draw->AddLine(a, b, color);
            }
        } else if (data_.y == 14) {
            // X skip
            ImVec2 a = ImVec2(abs.x + data_.absx * size + 4 * scale,
                              abs.y + yp * size + 4 * scale);
            ImVec2 b = ImVec2(abs.x + data_.absx * size + 4 * scale,
                              abs.y + yp * size + 12 * scale);
            ImVec2 c = ImVec2(abs.x + data_.absx * size + 12 * scale,
                              abs.y + yp * size + 8 * scale);
            draw->AddTriangleFilled(a, b, c, color);
        }
    }

    ImGui::PushID(-id_);
    ImGui::SetCursorPos(ImVec2(pos.x + data_.absx * size, pos.y + yp * size));
    ImGui::InvisibleButton("button", ImVec2(size, size));
    if (ImGui::IsItemHovered()) {
        if (is_elevator()) {
            ImGui::SetTooltip("%s\nelevator y: 0x%02x (param %d)",
                              summary_ ? summary_ : "unknown",
                              elevator_y(), object_ & 0x0F);
        } else {
            ImGui::SetTooltip("%s", summary_ ? summary_ : "unknown");
        }
        int delta = int(ImGui::GetIO().MouseWheel);
        if (delta && (object_ & 0xF0) != 0) {
            data_.param = object_ & 0x0F;
            data_.param = Clamp(data_.param - delta, 0, 15);
            object_ = (object_ & 0xF0) | data_.param;
            result = DR_CHANGED;
        }
    }
    if (ImGui::IsItemActive()) {
        if (ImGui::IsMouseDragging(0)) {
            int x = int((ImGui::GetIO().MousePos.x - abs.x) / size);
            int y = int((ImGui::GetIO().MousePos.y - abs.y) / size);
            x = Clamp(x, 0, 64);
            y = Clamp(y, 0, 12);
            if (x != data_.absx) {
                data_.absx = x;
                result = DR_CHANGED;
            }
            if (yp < 13 && y != yp) {
                data_.y = y;
                result = DR_CHANGED;
            }
        }
    }
    if (ImGui::BeginPopupContextItem("Properties")) {
        if (Draw(true, true)) {
            result = DR_CHANGED;
        }
        if (ImGui::Button("Copy")) {
            result = DR_COPY;
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            result = DR_DELETE;
        }
        ImGui::EndPopup();
    }
    ImGui::SetCursorPos(pos);
    ImGui::PopID();
    return result;
}

std::vector<uint8_t> MapCommand::Command() {
    position_ = (data_.y << 4) | data_.x;
    if (data_.y < 13 && object_ == 15) {
        return {position_, object_, extra_};
    }
    return {position_, object_};
}


MapHolder::MapHolder(Mapper* m) : mapper_(m) {}
MapHolder::MapHolder() : MapHolder(nullptr) {}

const char* ground_names[] = {
    "TileSet (cave)",
    "TileSet (forest)",
    "TileSet (lava)",
    "TileSet (swamp)",
    "TileSet (sand)",
    "TileSet (volcano)",
    "TileSet (north castle)",
    "TileSet (outside)",
};

void MapHolder::Unpack() {
    data_.objset = !!(flags_ & 0x80);
    data_.width = 1 + ((flags_ >> 5) & 3);
    data_.grass = !!(flags_ & 0x08);
    data_.bushes = !!(flags_ & 0x04);
    data_.ceiling = !(ground_ & 0x80);
    data_.ground = (ground_ >> 4) & 7;
    data_.floor = ground_ & 0xf;
    data_.spal = (back_ >> 6) & 3;
    data_.bpal = (back_ >> 3) & 7;
    data_.bmap = back_ & 7;
}

void MapHolder::Pack() {
    flags_ = (data_.objset << 7) |
             ((data_.width-1) << 5) |
             (int(data_.grass) << 3) |
             (int(data_.bushes) << 2);
    ground_ = (int(!data_.ceiling) << 7) | (data_.ground << 4) | (data_.floor);
    back_ = (data_.spal << 6) | (data_.bpal << 3) | data_.bmap;
}

void BytesToHexString(const uint8_t(&bytes)[255], char(&hexStr)[511]) {
    uint8_t length = bytes[0];
    for (uint8_t i = 0; i < length; ++i) {
        std::sprintf(&hexStr[i * 2], "%02X", bytes[i]);
    }
    hexStr[length * 2] = '\0'; // null-terminate
}

void HexStringToBytes(const char(&hexStr)[511], uint8_t(&bytes)[255]) {
    size_t j = 1;
    for (size_t i = 0; i < 510; i += 2) {
        j = i / 2;
        unsigned int byte;
        if (std::sscanf(&hexStr[i], "%2X", &byte) != 1) {
            break;
        }
        bytes[j] = static_cast<uint8_t>(byte);
    }
    bytes[0] = static_cast<uint8_t>(j); // put length in first byte
}

void MapHolder::ReadSideview() {
    rom_length_ = mapper_->ReadPrgBank(map_bank_, map_addr_);
    for (uint8_t i = 0; i < rom_length_; ++i) {
        uint8_t b = mapper_->ReadPrgBank(map_bank_, map_addr_ + i);
        sideviewBytes_[i] = b;
    }
}

MapHolder::DrawResult MapHolder::Draw() {
    DrawResult result = DR_NONE;
    char abuf[8];
    bool changed = false;
    bool achanged = false;
    char sideviewHex[511] = { '0', '1', '\0' };
    bool hchanged = false;
    Unpack();

    ImGui::Text("Map pointer at bank=0x%x address=0x%04x",
                map_.pointer().bank(), map_.pointer().address());

    ImGui::AlignTextToFramePadding();
    ImGui::Text("Map address at bank=0x%x address=", map_bank_);

    ImGui::PushItemWidth(100);
    sprintf(abuf, "%04x", map_addr_);
    ImGui::SameLine();
    achanged = ImGui::InputText("##addr", abuf, 5,
                                ImGuiInputTextFlags_CharsHexadecimal |
                                ImGuiInputTextFlags_EnterReturnsTrue);
    if (achanged) {
        map_addr_ = strtoul(abuf, 0, 16);
        ParseSideview();
        data_changed_ = false;
        addr_changed_ = true;
        return DR_PALETTE_CHANGED;
    }

    ImGui::Text("SideView data [Press Enter after you paste here] [Updated on Commit to ROM]");
    BytesToHexString(sideviewBytes_, sideviewHex);
    ImGui::PushItemWidth(800);
    hchanged = ImGui::InputText("bytes", sideviewHex, 510,
        ImGuiInputTextFlags_CharsHexadecimal |
        ImGuiInputTextFlags_EnterReturnsTrue);
    if (hchanged) {
        HexStringToBytes(sideviewHex, sideviewBytes_);
        ParseSideview();
        data_changed_ = true;
        return DR_PALETTE_CHANGED;
    }

    ImGui::PushItemWidth(100);
    ImGui::Text("Length = %d bytes.", sideviewBytes_[0]);

    ImGui::Text("Flags:");
    changed |= ImGui::InputInt("Object Set", &data_.objset);
    Clamp(&data_.objset, 0, 1);

    ImGui::SameLine();
    changed |= ImGui::InputInt("Width", &data_.width);
    Clamp(&data_.width, 1, 4);

    ImGui::SameLine();
    changed |= ImGui::Checkbox("Grass", &data_.grass);

    ImGui::SameLine();
    changed |= ImGui::Checkbox("Bushes", &data_.bushes);

    ImGui::SameLine();
    changed |= ImGui::Checkbox("Cursor Moves Left", &cursor_moves_left_);

    ImGui::Text("Ground:");
    changed |= ImGui::Checkbox("Ceiling", &data_.ceiling);

    ImGui::SameLine();
    changed |= ImGui::InputInt(ground_names[data_.ground], &data_.ground);
    Clamp(&data_.ground, 0, 7);

    ImGui::SameLine();
    changed |= ImGui::InputInt("Floor", &data_.floor);
    Clamp(&data_.floor, 0, 15);

    ImGui::Text("Background:");
    if (ImGui::InputInt("Spr Palette", &data_.spal)) {
        changed |= true;
        result = DR_PALETTE_CHANGED;
    }
    Clamp(&data_.spal, 0, 3);

    ImGui::SameLine();
    if (ImGui::InputInt("BG Palette", &data_.bpal)) {
        changed |= true;
        result = DR_PALETTE_CHANGED;
    }
    Clamp(&data_.bpal, 0, 7);

    ImGui::SameLine();
    changed |= ImGui::InputInt("BG Map", &data_.bmap);
    Clamp(&data_.bmap, 0, 7);

    ImGui::Text("Command List:");
    ImGui::BeginChild("commands", ImGui::GetContentRegionAvail(), true);

    int i = 0, lastx = 0;;
    for(auto it = command_.begin(); it != command_.end(); ++i) {
        auto next = it + 1;
        bool create = false;
        bool copy = false;

        lastx = it->absx();
        ImGui::PushID(i);
        if (ImGui::Button("^")) {
            if (ImGui::GetIO().KeyCtrl)
                copy = true;
            changed = true;
            create = true;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Insert a new command\nCtrl+Click to copy");

        ImGui::SameLine();
        if (ImGui::Button("v")) {
            changed = true;
            if (next != command_.end())
                std::swap(*it, *next);
        }
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Move command down");

        ImGui::SameLine();
        changed |= it->Draw(true);

        ImGui::SameLine();
        bool remove = ImGui::Button("X");
        if (ImGui::IsItemHovered())
          ImGui::SetTooltip("Delete this command");
        ImGui::PopID();
        if (remove) {
            changed = true;
            it = command_.erase(it);
            continue;
        }
        if (create) {
            if (copy)
                it = command_.insert(it, it->Copy());
            else
                it = command_.emplace(it, this, it->absx(), 0, 0, 0);
        }
        ++it;
    }
    if (ImGui::Button("+")) {
        changed = true;
        command_.emplace_back(this, lastx, 0, 0, 0);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Append a new command");

    ImGui::EndChild();
    ImGui::PopItemWidth();
    Pack();
    data_changed_ |= changed;
    return (changed && result == DR_NONE) ? DR_CHANGED : result;;
}

bool MapHolder::DrawPopup(float scale) {
    bool changed = false;
    for(auto it = command_.begin(); it != command_.end(); ) {
        auto result = it->DrawPopup(scale);
        switch(result) {
            case MapCommand::DR_NONE:
                break;
            case MapCommand::DR_CHANGED:
                changed |= true;
                break;
            case MapCommand::DR_COPY:
                it = command_.insert(it, it->Copy());
                changed |= true;
                break;
            case MapCommand::DR_DELETE:
                it = command_.erase(it);
                changed |= true;
                continue;
        }
        ++it;
    }
    data_changed_ |= changed;
    return changed;
}

static int SideviewDataBank(const Map& map) {
    if (map.type() == MapType::PALACE || map.type() == MapType::GREAT_PALACE)
        return 0x1c;
    return map.pointer().bank();
}

void MapHolder::Parse(const z2util::Map& map, uint16_t altaddr) {
    map_ = map;
    // For side view maps, the map address is the address of a pointer
    // to the real address.  Read it and set the real address.
    Address address = mapper_->ReadAddr(map.pointer(), 0);
    if (altaddr) {
        address.set_address(altaddr);
    }
    map_bank_ = SideviewDataBank(map);
    *map_.mutable_address() = address;
    map_addr_ = address.address();
    ReadSideview();
    ParseSideview();
    data_changed_ = false;
    addr_changed_ = false;
}

void MapHolder::ParseSideview() {
    flags_ = sideviewBytes_[1];
    ground_ = sideviewBytes_[2];
    back_ = sideviewBytes_[3];
    Unpack();

    command_.clear();
    int absx = 0;
    for(int i=4; i<sideviewBytes_[0]; i+=2) {
        uint8_t pos = sideviewBytes_[i];
        uint8_t obj = sideviewBytes_[i + 1];
        uint8_t extra = 0;

        int y = pos >> 4;
        if (y < 13 && obj == 15) {
            i++;
            extra = sideviewBytes_[i + 1];
        }
        command_.emplace_back(this, absx, pos, obj, extra);
        absx = command_.back().absx();
    }
}

std::vector<uint8_t> MapHolder::MapDataWorker(std::vector<MapCommand>& list) {
    std::vector<uint8_t> map = {0, flags_, ground_, back_};
    for(auto& cmd : list) {
        auto bytes = cmd.Command();
        map.insert(map.end(), bytes.begin(), bytes.end());
#ifndef NDEBUG
        // Turn this log message off in non-debug builds, as this method is
        // in the sideview editors draw loop.
        ZLOG(INFO, "CMD: op = ", HEX(bytes[0]), " ", HEX(bytes[1]));
#endif
    }
    map[0] = map.size();
    return map;
}

void MapHolder::Append(const MapCommand& cmd) {
    command_.push_back(cmd);
}

void MapHolder::Extend(const std::vector<MapCommand>& cmds) {
    command_.insert(command_.end(), cmds.begin(), cmds.end());
}

std::vector<uint8_t> MapHolder::MapData() {
    return MapDataWorker(command_);
}

std::vector<uint8_t> MapHolder::MapDataAbs() {
    std::vector<MapCommand> copy = command_;
    if (!cursor_moves_left_) {
        std::stable_sort(copy.begin(), copy.end(),
            [](const MapCommand& a, const MapCommand& b) {
                if (a.absx() == b.absx()) {
                    // Adjust y-coordinate so meta-ops appear before normal
                    // map commands.
                    int ya = (a.absy() + 3) % 16;
                    int yb = (b.absy() + 3) % 16;
                    return ya < yb;
                }
                return a.absx() < b.absx();
            });
    }
    int x = 0;
    for(auto it = copy.begin(); it < copy.end(); ++it) {
        if (it->absy() == 14) {
            // Erase any "skip" commands, as we'll re-synthesize them
            // as needed.
            it = copy.erase(it);
            if (it == copy.end())
                break;
        }
        int deltax = it->absx() - x;
        if (deltax < 0 || deltax > 15) {
            int nx = it->absx() & ~15;
            it = copy.emplace(it, this, x, 0xE0 | (nx/16), 0, 0);
            it++;
            x = nx;
            deltax = it->absx() - x;
        }
        it->set_relx(deltax);
        x = it->absx();
    }

    return MapDataWorker(copy);
}

void MapHolder::Save(std::function<void()> finish, bool force) {
    if (!addr_changed_ && !data_changed_) {
        ZLOG(INFO, "No changes; nothing to save.");
        // Nothing to save.
        finish();
        return;
    }
    if (addr_changed_ && !data_changed_) {
        ZLOG(INFO, "Address only changed.");
        mapper_->WriteWord(map_.pointer(), 0, map_addr_);
        addr_changed_ = false;
        finish();
        return;
    }
    if (addr_changed_ && data_changed_) {
        ErrorDialog::Spawn("Unexpected Change When Saving Map",
            "Both the map data and map address have been changed.\n"
            "Allocating a new address and saving data.\n");
    }
    Pack();
    std::vector<uint8_t> data = MapDataAbs();
    ZLOG(INFO, "Saving ", map_.name(), " (", data.size(), " bytes)");


    // Determine if any other maps point to the same map data
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    std::vector<const Map*> sameptr;
    std::string names = absl::StrCat(map_.name(), "\n");
    for(const auto& m : ri.map()) {
        if (m.has_pointer() && m.name() != map_.name() &&
            SideviewDataBank(m) == map_bank_ &&
            mapper_->ReadWord(m.pointer(), 0) == map_.address().address()) {
            sameptr.push_back(&m);
            absl::StrAppend(&names, "+ ", m.name(), "\n");
            ZLOG(INFO, "Duplicate data: ", m.name());
        }
    }

    Address old_addr = map_.address();
    old_addr.set_bank(map_bank_);
    old_addr.set_address(0x8000 | old_addr.address());
    Address addr = old_addr;
    bool needfree = false;

    if (data.size() > rom_length_ || !sameptr.empty()) {
        // Search the entire bank and allocate memory
        addr.set_address(0);
        addr = mapper_->Alloc(addr, data.size());
        if (addr.address() == 0) {
            ErrorDialog::Spawn("Error Saving Map",
                "Can't save map: ", map_.name(), "\n\n"
                "Can't find ", data.size(), " free bytes in bank ", addr.bank());
            ZLOG(ERROR, "Can't save map: can't find ", data.size(), "bytes"
                       " in bank=", addr.bank());
            // Can't finish.
            return;
        }
        needfree = true;
    }

    // Capture everything we need to save into a lambda so we can defer the
    // action until after the user responds to an ErrorDialog.
    auto dosave = [this, addr, old_addr, data, sameptr, needfree, finish](bool clone) {
        if (clone) {
            for(const auto* m : sameptr) {
                mapper_->WriteWord(m->pointer(), 0, addr.address());
            }
            // Free the existing memory if it was owned by the allocator.
            if (needfree) {
                LOGF(INFO, "Freeing old map at %04x", old_addr.address());
                mapper_->Free(old_addr);
            } else {
                LOGF(INFO, "No free needed at %04x", map_.address().address());
            }
        }
        *map_.mutable_address() = addr;
        map_addr_ = addr.address();

        LOGF(INFO, "Saving map to {bank: %d address: 0x%04x}",
                   addr.bank(), addr.address());

        for(unsigned i=0; i<data.size(); i++) {
            mapper_->Write(addr, i, data[i]);
        }
        mapper_->WriteWord(map_.pointer(), 0, addr.address());
        Parse(map_, 0);
        finish();
    };

    if (sameptr.empty() || force) {
        ZLOG(INFO, "No duplicate pointers detected; saving normally.");
        dosave(true);
        return;
    }
    ErrorDialog::Spawn(
        "Map Pointers",
        ErrorDialog::COPY | ErrorDialog::CLONE | ErrorDialog::CANCEL,
        "The following rooms all point at the same map data:\n\n",
        names,
        "\nTo resolve:\n"
        "- Choose COPY to save the new map leaving the other rooms as-is.\n"
        "- Choose CLONE to save the new map and point the other rooms at the new data.\n"
        "- Choose CANCEL to abort the save.\n"
    )->set_result_cb([dosave](int result) {
        if (result == ErrorDialog::COPY) {
            dosave(false);
        } else if (result == ErrorDialog::CLONE) {
            dosave(true);
        }
    });
}


MapConnection::MapConnection(Mapper* m)
  : mapper_(m) {}

MapConnection::MapConnection()
  : MapConnection(nullptr) {}

void MapConnection::Parse(const Map& map) {
    uint8_t val;
    connector_ = map.connector();
    doors_ = map.doors();
    world_ = map.world();
    overworld_ = map.overworld();
    subworld_ = map.subworld();
    area_ = map.area();

    for(int i=0; i<4; i++) {
        val = mapper_->Read(connector_, i);
        data_[i].destination = val >> 2;
        data_[i].start = val & 3;
        fixtarget_[i] = false;
    }
    if (doors_.address() && area_ < kMaxDoorArea) {
        for(int i=0; i<4; i++) {
            val = mapper_->Read(doors_, i);
            data_[i+4].destination = val >> 2;
            data_[i+4].start = val & 3;
            fixtarget_[i+4] = false;
        }
    }
}

void MapConnection::Save() {
    // I was too clever by far: the connector_ and doors_ addresses are the
    // addresses for *this* room.  Subtract off the area_*4 to get back to
    // the table's base address so we can compute the reverse connection
    // offsets.
    Address base = connector_;
    base.set_address(base.address() - 4*area_);
    for(int i=0; i<4; i++) {
        uint8_t val = (data_[i].destination << 2) | (data_[i].start & 3);
        mapper_->Write(connector_, i, val);
        if (fixtarget_[i] && data_[i].destination != 63) {
            // Point the target back to this room / screen.
            // The previously computed val is the offset from the base address.
            mapper_->Write(base, val, (area_ << 2) | i);
        }
    }
    if (doors_.address() && area_ < kMaxDoorArea) {
        for(int i=0; i<4; i++) {
            uint8_t val = (data_[i+4].destination << 2) | (data_[i+4].start & 3);
            mapper_->Write(doors_, i, val);
            if (fixtarget_[i+4] && data_[i+4].destination != 63) {
                // Point the target back to this room / screen.
                // The previously computed val is the offset from the base address.
                mapper_->Write(base, val, (area_ << 2) | i);
            }
        }
    }
}

bool MapConnection::Draw() {
    const char *destlabel[] = {
        "Left Exit    ",
        "Down Exit    ",
        "Up Exit      ",
        "Right Exit   ",
        "Screen 1 Door",
        "Screen 2 Door",
        "Screen 3 Door",
        "Screen 4 Door",
    };
    const char *startlabel[] = {
        "Left Dest Screen ",
        "Down Dest Screen ",
        "Up Dest Screen   ",
        "Right Dest Screen",
        "Door1 Dest Screen",
        "Door2 Dest Screen",
        "Door3 Dest Screen",
        "Door4 Dest Screen",
    };
    const char *buttonlabel[] = {
        "View Area##0", "View Area##1", "View Area##2", "View Area##3",
        "View Area##4", "View Area##5", "View Area##6", "View Area##7",
    };
    const char *checklabel[] = {
        "Adjust connection in target room##0",
        "Adjust connection in target room##1",
        "Adjust connection in target room##2",
        "Adjust connection in target room##3",
        "Adjust connection in target room##4",
        "Adjust connection in target room##5",
        "Adjust connection in target room##6",
        "Adjust connection in target room##7",
    };
    const char *selection = "0\0001\0002\0003\0\0";
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    std::vector<const char*> names(ri.map().size() + 1);
    std::vector<const Map*> maps(ri.map().size() + 1);
    int len = 0;
    bool chg = false;

    for(const auto& m : ri.map()) {
        if (m.type() != MapType::OVERWORLD
            && m.world() == world_
            && m.overworld() == overworld_
            && m.subworld() == subworld_) {
            names[len] = m.name().c_str();
            maps[len] = &m;
            len++;
        }
    }
    names[len++] = "Outside";

    ImGui::Text("Map exit table at bank=0x%x address=0x%04x",
            connector_.bank(), connector_.address());
    int guilen = (doors_.address() && area_ < kMaxDoorArea) ? 8 : 4;
    for(int i=0; i<guilen; i++) {
        if (i == 4) {
            ImGui::Separator();
            ImGui::Text("Map door table at bank=0x%x address=0x%04x",
                    doors_.bank(), doors_.address());
        }
        ImGui::PushItemWidth(200);
        chg |= ImGui::Combo(destlabel[i], &data_[i].destination, names.data(), len);
        ImGui::PopItemWidth();
        ImGui::SameLine();
        ImGui::PushItemWidth(50);
        chg |= ImGui::Combo(startlabel[i], &data_[i].start, selection);
        if (data_[i].destination != len-1) {
            ImGui::SameLine();
            if (ImGui::Button(buttonlabel[i])) {
                SimpleMap::Spawn(mapper_, *maps[data_[i].destination],
                                 data_[i].start);
            }

            ImGui::SameLine();
            chg |= ImGui::Checkbox(checklabel[i], &fixtarget_[i]);
        }
        ImGui::PopItemWidth();
    }
    return chg;
}

MapEnemyList::MapEnemyList(Mapper* m)
  : mapper_(m),
    show_origin_(true),
    is_large_(false),
    is_encounter_(false),
    world_(0),
    overworld_(0),
    subworld_(0),
    area_(0),
    display_(0) { }

MapEnemyList::MapEnemyList() : MapEnemyList(nullptr) {}

void MapEnemyList::Init() {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    for(int i=0; i<256; i++)
        names_[i] = "???";

    max_names_ = 0;
    for(const auto& e : ri.enemies()) {
        if (e.world() == world_ && e.overworld() == overworld_) {
            for(const auto& info : e.info()) {
                names_[info.first] = info.second.name().c_str();
                if (info.first >= max_names_)
                    max_names_ = info.first+1;
            }
        }
    }
    data_.clear();
}

void MapEnemyList::LoadText(Unpacked* item) {
    item->text[0] = item->text[1] = item->text[2] = -1;
    if (map_.type() == MapType::TOWN && item->enemy >= 10) {
        const auto& tt = ConfigLoader<RomInfo>::GetConfig().text_table();
        const auto& ie = ConfigLoader<RomInfo>::GetConfig().item_effects();
        int townsperson = item->enemy - 10;
        int town = map_.code();
        int idxtbl = (town >> 2) * 2;
        int index = townsperson * 4 + (town & 3);
        for(int j=0; j<2; j++, idxtbl++) {
            if (index < tt.index(idxtbl).length()) {
                item->text[j] = mapper_->Read(tt.index(idxtbl),
                                                     index);
                LOGF(INFO, "Enemy %d (townsperson %d), line %d: %04x -> %d",
                     item->enemy, townsperson, j,
                     tt.index(idxtbl).address()+index, item->text[j]);
                if (item->text[j] == 255) {
                    LOGF(ERROR, "Enemy $%02x has an invalid text index.", item->enemy);
                }
            }
        }
        if (item->enemy == 0x0f || item->enemy == 0x0d) {
            // Wise man (wizard or knight) has a third dialog: "Go now..."
            // Encoded under townsperson 15 dialog 2.
            index = 15 * 4 + (town&3);
            idxtbl = (town >> 2) * 2 + 1;
            item->text[2] = mapper_->Read(tt.index(idxtbl), index);
            if (item->text[2] == 255) {
                LOGF(ERROR, "Enemy $%02x has an invalid text index.", item->enemy);
            }
        }
        if (townsperson >= 9 && townsperson < 9+4) {
            item->condition = mapper_->Read(ie.conditions_table(),
                    (townsperson-9)*8 + town);
        }
    }
}

void MapEnemyList::ReadEnemyList() {
    Address addr = mapper_->ReadAddr(pointer_, 0x7e);
    uint16_t delta = 0x18a0;

    // uint8_t length = mapper_->ReadPrgBank(map_bank_, map_addr_);
    uint8_t length = mapper_->Read(addr, delta);
    for (uint8_t i = 0; i < length; ++i) {
        // uint8_t b = mapper_->ReadPrgBank(map_bank_, map_addr_ + i);
        uint8_t b = mapper_->Read(addr, delta + i);
        enemyListBytes_[i] = b;
    }

    if (is_encounter_) {
        uint16_t delta2 = delta + length;
        uint8_t length2 = mapper_->Read(addr, delta);
        for (uint8_t i = 0; i < length2; ++i) {
            // uint8_t b = mapper_->ReadPrgBank(map_bank_, map_addr_ + i);
            uint8_t b = mapper_->Read(addr, delta2 + i);
            enemyListBytes_[i] = b;
        }
    }
}

void MapEnemyList::Parse(const Map& map) {
    map_ = map;
    pointer_ = map.pointer();
    world_ = map.world();
    area_ = map.area();
    overworld_ = map.overworld();
    subworld_ = map.subworld();

    Init();
    if (map_.type() == MapType::TOWN) {
        text_.set_mapper(mapper_);
        text_.Unpack(map_.pointer().bank());
    }

    // Check if this is an overworld random encounter area
    OverworldEncounters enc;
    enc.set_mapper(mapper_);
    enc.set_map(map);
    enc.Unpack();
    is_encounter_ = enc.IsEncounter(area_);
    ReadEnemyList();
    Parse();
}

void MapEnemyList::Parse() {
    data_.clear();

    int delta = 0;
    uint8_t length = enemyListBytes_[0];
    if (is_large_) {
        delta = length;
        length = enemyListBytes_[delta];
    }
    for (int i = 1; i < length; i += 2) {
        uint8_t pos = enemyListBytes_[delta + i];
        uint8_t enemy = enemyListBytes_[delta + i + 1];
        int y = pos >> 4;
        y = (y == 0) ? 1 : y + 2;
        data_.emplace_back(enemy & 0x3f,
            (pos & 0xf) | (enemy & 0xc0) >> 2, y);

        LoadText(&data_.back());
    }

    // Encounters have 2 enemy lists, so make another widget
    large_.reset(nullptr);
    if (is_encounter_ && !is_large_) {
        large_.reset(new MapEnemyList(mapper_));
        large_->is_large_ = true;
        large_->Parse();
    }
}

MapEnemyList::DrawResult MapEnemyList::DrawOnePopup(Unpacked* item,
                                                    float scale) {
    DrawResult result = DR_NONE;
    ImVec2 pos = ImGui::GetCursorPos();
    ImVec2 abs = ImGui::GetCursorScreenPos();
    uint32_t color = 0x800000FF;
    auto* draw = ImGui::GetWindowDrawList();
    float size = 16.0 * scale;

    if (show_origin_) {
        ImVec2 a = ImVec2(abs.x + item->x * size, abs.y + item->y * size);
        ImVec2 b = ImVec2(a.x + size, a.y + size);
        draw->AddRect(a, b, color, 0, 2.0f, 0);
    }

    ImGui::SetCursorPos(ImVec2(pos.x + item->x * size, pos.y + item->y * size));
    ImGui::InvisibleButton("button", ImVec2(size, size));
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", names_[item->enemy]);
    if (ImGui::IsItemActive()) {
        if (ImGui::IsMouseDragging(0)) {
            int x = int((ImGui::GetIO().MousePos.x - abs.x) / size);
            int y = int((ImGui::GetIO().MousePos.y - abs.y) / size);
            x = Clamp(x, 0, 64);
            y = Clamp(y, 0, 12);
            if (x != item->x) {
                item->x = x;
                result = DR_CHANGED;
            }
            if (y != item->y) {
                item->y = y;
                result = DR_CHANGED;
            }
        }
    }
    if (ImGui::BeginPopupContextItem("Properties")) {
        if (DrawOne(item, true)) {
            result = DR_CHANGED;
        }
        if (ImGui::Button("Copy")) {
            result = DR_COPY;
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            result = DR_DELETE;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::SetCursorPos(pos);
    return result;
}

bool MapEnemyList::DrawPopup(float scale) {
    if (large_ && large_->display_) {
        return large_->DrawPopup(scale);
    }

    bool changed = false;
    int i=0;
    for(auto it = data_.begin(); it != data_.end(); ++i) {
        ImGui::PushID(-(i | (is_large_ << 8)));
        auto result = DrawOnePopup(&*it, scale);
        ImGui::PopID();
        switch(result) {
            case MapEnemyList::DR_NONE:
                break;
            case MapEnemyList::DR_CHANGED:
                changed |= true;
                break;
            case MapEnemyList::DR_COPY:
                it = data_.insert(it, *it);
                changed |= true;
                break;
            case MapEnemyList::DR_DELETE:
                it = data_.erase(it);
                changed |= true;
                continue;
        }
        ++it;
    }
    return changed;
}

std::vector<uint8_t> MapEnemyList::Pack() {
    std::vector<uint8_t> packed;

    uint8_t n = 1 + data_.size() * 2;
    packed.push_back(n);
    for(const auto& data : data_) {
        int y = data.y;
        y = (y <= 1) ? 0 : y-2;
        uint8_t pos = (y << 4) | (data.x & 0x0F);
        uint8_t enemy = (data.enemy & 0x3f) | (data.x & 0x30) << 2;
        packed.push_back(pos);
        packed.push_back(enemy);
    }
    return packed;
}

void MapEnemyList::Save() {
    EnemyListPack ep(mapper_);
    ep.Unpack(pointer_.bank());
    auto data = Pack();
    if (large_) {
        auto more = large_->Pack();
        data.insert(data.end(), more.begin(), more.end());
    }
    ep.Add(area_ + 63 * subworld_, data);
    if (!ep.Pack()) {
        ErrorDialog::Spawn("Error Saving Enemy List",
            "Out of space for enemy list at area ", area_,
            ".\n\nReduce the number of enemies in this room "
            "or in other rooms in this bank.");
        return;
    }

    if (map_.type() == MapType::TOWN) {
        const auto& tt = ConfigLoader<RomInfo>::GetConfig().text_table();
        const auto& ie = ConfigLoader<RomInfo>::GetConfig().item_effects();
        for(const auto& data : data_) {
            if (data.enemy < 10)
                continue;

            int townsperson = data.enemy - 10;
            int town = map_.code();
            int idxtbl = (town >> 2) * 2;
            int index = townsperson * 4 + (town & 3);
            for(int j=0; j<2; j++, idxtbl++) {
                if (index < tt.index(idxtbl).length()) {
                    if (data.text[j] < 0) {
                        LOGF(ERROR, "No text for EnemyID $%02x. Skipping.", data.enemy);
                    } else {
                        mapper_->Write(tt.index(idxtbl), index, data.text[j]);
                    }
                }
            }
            if (data.text[2] != -1) {
                // Wise man (wizard or knight) has a third dialog: "Go now..."
                // Encoded under townsperson 15 dialog 2.
                index = 15 * 4 + (town & 3);
                idxtbl = (town >> 2) * 2 + 1;
                mapper_->Write(tt.index(idxtbl), index, data.text[2]);
            }
            if (townsperson >= 9 && townsperson < 9+4) {
                mapper_->Write(ie.conditions_table(), (townsperson-9)*8 + town,
                        data.condition);
            }
        }
    }
    Parse(map_);
}

bool MapEnemyList::DrawOne(Unpacked* item, bool popup) {
    bool chg = false;
    ImGui::PushItemWidth(100);
    chg |= ImGui::InputInt("x position", &item->x);
    if (!popup) ImGui::SameLine();
    chg |= ImGui::InputInt("y position", &item->y);
    if (!popup) ImGui::SameLine();
    ImGui::PopItemWidth();
    ImGui::PushItemWidth(400);
    if (ImGui::Combo("enemy", &item->enemy, names_, max_names_)) {
        chg |= true;
        LoadText(item);
    }
    ImGui::PopItemWidth();

    if (map_.type() == MapType::TOWN) {
        const auto& tt = ConfigLoader<RomInfo>::GetConfig().text_table();
        int townsperson = item->enemy - 10;
        for(int i=0; i<3; i++) {
            int world = map_.code() >> 2;
            int index = item->text[i];
            if (index < 0)
                continue;

            ImGui::PushID(i);
            if (!popup) {
                ImGui::Text("                         ");
                ImGui::SameLine();
            }
            ImGui::PushItemWidth(100);
            chg |= ImGui::InputInt("text      ", &item->text[i]);
            Clamp(&item->text[i], 0, tt.length(world) - 1);

            ImGui::PopItemWidth();
            std::string val;
            text_.Get(world, index, &val);

            ImGui::SameLine();
            ImGui::Text("%s", val.c_str());
            ImGui::PopID();
        }
        if (townsperson >= 9 && townsperson < 9+4) {
            bool b7 = !!(item->condition & 0x80);
            bool b6 = !!(item->condition & 0x40);
            bool b5 = !!(item->condition & 0x20);
            bool b4 = !!(item->condition & 0x10);
            bool b3 = !!(item->condition & 0x08);
            bool b2 = !!(item->condition & 0x04);
            bool b1 = !!(item->condition & 0x02);
            bool b0 = !!(item->condition & 0x01);
            ImGui::Text("%s                     b7  b6  b5  b4  b3  b2  b1  b0",
                        popup ? "" : "                               ");
            ImGui::Text("%sSatisfier condition:",
                        popup ? "" : "                               ");
            ImGui::SameLine();
            chg |= ImGui::Checkbox("##b7", &b7); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b6", &b6); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b5", &b5); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b4", &b4); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b3", &b3); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b2", &b2); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b1", &b1); ImGui::SameLine();
            chg |= ImGui::Checkbox("##b0", &b0);
            item->condition =
                ((b7?1:0)<<7 | (b6?1:0)<<6 | (b5?1:0)<<5 | (b4?1:0)<<4 |
                 (b3?1:0)<<3 | (b2?1:0)<<2 | (b1?1:0)<<1 | (b0?1:0));
        }
        int satisfy = townsperson == 19 ? 7 :
                      townsperson == 20 ? 6 :
                      townsperson == 21 ? 5 :
                      townsperson == 22 ? 4 :
                      townsperson ==  6 ? 3 :
                      townsperson ==  7 ? 2 :
                      townsperson ==  8 ? 1 :
                      townsperson == 23 ? 0 : -1;
        if (satisfy != -1) {
            ImGui::Text("%*sWill satisfy condition: b%d",
                        popup ? 0 : 52, "", satisfy);
        }
    }
    return chg;
}

bool MapEnemyList::Draw() {
    bool chg = false;
    char enemiesHex[511] = { '0', '1', '\0' };
    bool hchanged = false;

    Address addr = mapper_->ReadAddr(pointer_, 0x7e);
    ImGui::Text("Map enemy table pointer at bank=0x%x address=0x%04x",
                pointer_.bank(), pointer_.address() + 0x7e);
    ImGui::Text("Map enemy table address at bank=0x%x address=0x%04x",
                addr.bank(), addr.address() + 0x18a0);
    ImGui::Text("Map enemy table RAM addresss=0x%04x", addr.address());

    ImGui::Text("Enemies data [Press Enter after you paste here] [Updated on Commit to ROM]");
    BytesToHexString(enemyListBytes_, enemiesHex);
    ImGui::PushItemWidth(400);
    hchanged = ImGui::InputText("bytes", enemiesHex, 510,
        ImGuiInputTextFlags_CharsHexadecimal |
        ImGuiInputTextFlags_EnterReturnsTrue);
    if (hchanged) {
        HexStringToBytes(enemiesHex, enemyListBytes_);
        Parse();
        return DR_CHANGED;
    }

    if (is_encounter_) {
        if (is_large_) {
            ImGui::RadioButton("Large Enemy Encounter", &display_, 1);
        } else {
            ImGui::RadioButton("Small Enemy Encounter", &large_->display_, 0);
        }
    }

    int i=0;
    ImGui::PushID(is_large_ ? 1 : 0);
    for(auto it=data_.begin(); it != data_.end(); ) {
        ImGui::PushID(i | (is_large_ << 8));
        chg |= DrawOne(&*it, false);

        ImGui::SameLine();
        if (ImGui::Button("X")) {
            chg = true;
            it = data_.erase(it);
        } else {
            ++it;
            ++i;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Delete this enemy");
        ImGui::PopID();
        if (map_.type() == MapType::TOWN) {
            ImGui::Separator();
        }
    }
    if (ImGui::Button("+")) {
        chg = true;
        data_.emplace_back(0, 0, 0);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Add a new enemy");
    ImGui::PopID();

    if (large_) {
        ImGui::Separator();
        chg |= large_->Draw();
    }
    return chg;
}

std::vector<MapEnemyList::Unpacked>& MapEnemyList::data() {
    return (large_ && large_->display_) ? large_->data_ : data_;
}


void MapItemAvailable::Parse(const Map& map) {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();

    area_ = map.area();
    for(const auto& a : ri.available()) {
        if (map.world() == a.world()) {
            if (map.world() != 0) {
                avail_ = a;
            } else if (map.overworld() == a.overworld() &&
                       map.subworld() == a.subworld()) {
                avail_ = a;
            }
        }
    }

    uint8_t a = mapper_->Read(avail_.address(), area_ / 2);
    for(int i=0; i<4; i++) {
        int bit = 7 - (i + 4 * (area_ & 1));
        data_.avail[i] = !!(a & (1 << bit));
    }
}

void MapItemAvailable::Save() {
    uint8_t a = mapper_->Read(avail_.address(), area_ / 2);
    for(int i=0; i<4; i++) {
        int bit = 7 - (i + 4 * (area_ & 1));
        a &= ~(1 << bit);
        a |= data_.avail[i] << bit;
    }
    mapper_->Write(avail_.address(), area_ / 2, a);
}

bool MapItemAvailable::Draw() {
    bool chg = false;
    const char* names[] = {
        "Screen 1",
        "Screen 2",
        "Screen 3",
        "Screen 4",
    };
    for(int i=0; i<4; i++) {
        chg |= ImGui::Checkbox(names[i], &data_.avail[i]);
    }
    return chg;
}

bool MapSwapper::Draw() {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    std::vector<const char*> names(ri.map().size() + 1);
    int len = 0;
    bool chg = false;

    for(const auto& m : ri.map()) {
        if (m.type() != MapType::OVERWORLD
            && m.world() == map_.world()
            && m.overworld() == map_.overworld()
            && m.subworld() == map_.subworld()) {
            names[len] = m.name().c_str();
            len++;
        }
    }

    ImGui::PushID(id_);
    ImGui::PushItemWidth(400);
    ImGui::Combo("Source Area", &srcarea_, names.data(), len);
    ImGui::Combo("Destination Area", &dstarea_, names.data(), len);
    ImGui::PopItemWidth();
    ImGui::Checkbox("Map", &swap_map_);
    ImGui::Checkbox("Connections", &swap_conn_);
    ImGui::Checkbox("Enemies", &swap_enemies_);
    ImGui::Checkbox("Item Avalability", &swap_itemav_);
    ImGui::Text("\n");
    ImGui::Text("Note: swapping maps does not modify the overworld connection "
        "table, or the connection table on other maps.");
    ImGui::Text("If you swap maps, you must fix connections yourself.");
    ImGui::Text("\n");
    ImGui::Text("Swap & Copy take effect immediately.  You do not need to \"Commit to ROM\".");
    if (ImGui::Button("Swap")) {
        int src = srcarea_, dst = dstarea_;
        Swap();
        chg = true;
        ImApp::Get()->ProcessMessage("commit", absl::StrCat("Swap ",
                    names[src], " with ", names[dst]).c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy")) {
        int src = srcarea_, dst = dstarea_;
        Copy();
        chg = true;
        ImApp::Get()->ProcessMessage("commit", absl::StrCat("Copy ",
                    names[src], " to ", names[dst]).c_str());
    }
    ImGui::PopID();
    return chg;
}

void MapSwapper::Swap() {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    const Map *a = nullptr;
    const Map *b = nullptr;
    AvailableBitmap avail;

    for(const auto& m : ri.map()) {
        if (m.type() != MapType::OVERWORLD
            && m.world() == map_.world()
            && m.overworld() == map_.overworld()
            && m.subworld() == map_.subworld()) {
            if (m.area() == srcarea_) {
                a = &m;
            } else if (m.area() == dstarea_) {
                b = &m;
            }
        }
    }
    for(const auto& a : ri.available()) {
        if (map_.world() == a.world()
            && map_.overworld() == a.overworld()
            && map_.subworld() == a.subworld()) {
            avail = a;
        }
    }
    ZLOG(INFO, "Swapping ", a->name(), " with ", b->name());

    if (swap_map_) {
        uint16_t pa = mapper_->ReadWord(a->pointer(), 0);
        uint16_t pb = mapper_->ReadWord(b->pointer(), 0);
        mapper_->WriteWord(a->pointer(), 0, pb);
        mapper_->WriteWord(b->pointer(), 0, pa);
    }
    if (swap_conn_) {
        for(int i=0; i<4; i++) {
            uint8_t ca = mapper_->Read(a->connector(), i);
            uint8_t cb = mapper_->Read(b->connector(), i);
            mapper_->Write(a->connector(), i, cb);
            mapper_->Write(b->connector(), i, ca);
        }
    }
    if (swap_enemies_) {
        uint16_t pa = mapper_->ReadWord(a->pointer(), 0x7e);
        uint16_t pb = mapper_->ReadWord(b->pointer(), 0x7e);
        mapper_->WriteWord(a->pointer(), 0x7e, pb);
        mapper_->WriteWord(b->pointer(), 0x7e, pa);
    }
    if (swap_itemav_) {
        uint8_t aa = mapper_->Read(avail.address(), a->area() / 2);
        uint8_t ba = mapper_->Read(avail.address(), b->area() / 2);
        uint8_t adata = aa, bdata = ba;
        // {a,b}data is the data to swap, while aa,ba is the data to keep
        // in that byte
        if (a->area() & 1) {
            adata &= 0x0F; aa &= 0xF0;
        } else {
            adata >>= 4; aa &= 0x0F;
        }
        if (b->area() & 1) {
            bdata &= 0x0F; ba &= 0xF0;
        } else {
            bdata >>= 4; ba &= 0x0F;
        }
        // Swap the data into the keeper word
        if (a->area() & 1) {
            aa |= bdata;
        } else {
            aa |= bdata << 4;
        }
        if (b->area() & 1) {
            ba |= adata;
        } else {
            ba |= adata << 4;
        }
        // Write back to memory
        mapper_->Write(avail.address(), a->area() / 2, aa);
        mapper_->Write(avail.address(), b->area() / 2, ba);
    }
    set_map(*b);
}

void MapSwapper::Copy() {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    const Map *a = nullptr;
    const Map *b = nullptr;
    AvailableBitmap avail;

    for(const auto& m : ri.map()) {
        if (m.type() != MapType::OVERWORLD
            && m.world() == map_.world()
            && m.overworld() == map_.overworld()
            && m.subworld() == map_.subworld()) {
            if (m.area() == srcarea_) {
                a = &m;
            } else if (m.area() == dstarea_) {
                b = &m;
            }
        }
    }
    for(const auto& a : ri.available()) {
        if (map_.world() == a.world()
            && map_.overworld() == a.overworld()
            && map_.subworld() == a.subworld()) {
            avail = a;
        }
    }
    ZLOG(INFO, "Copying ", a->name(), " to ", b->name());

    if (swap_map_) {
        uint16_t pa = mapper_->ReadWord(a->pointer(), 0);
        mapper_->WriteWord(b->pointer(), 0, pa);
    }
    if (swap_conn_) {
        for(int i=0; i<4; i++) {
            uint8_t ca = mapper_->Read(a->connector(), i);
            mapper_->Write(b->connector(), i, ca);
        }
    }
    if (swap_enemies_) {
        uint16_t pa = mapper_->ReadWord(a->pointer(), 0x7e);
        mapper_->WriteWord(b->pointer(), 0x7e, pa);
    }
    if (swap_itemav_) {
        uint8_t aa = mapper_->Read(avail.address(), a->area() / 2);
        uint8_t ba = mapper_->Read(avail.address(), b->area() / 2);
        uint8_t adata = aa;
        // adata is the data to copy, while aa,ba is the data to keep
        // in that byte
        if (a->area() & 1) {
            adata &= 0x0F; aa &= 0xF0;
        } else {
            adata >>= 4; aa &= 0x0F;
        }
        if (b->area() & 1) {
            ba &= 0xF0;
        } else {
            ba &= 0x0F;
        }

        // Copy the data into the keeper word
        if (b->area() & 1) {
            ba |= adata;
        } else {
            ba |= adata << 4;
        }
        // Write back to memory
        mapper_->Write(avail.address(), b->area() / 2, ba);
    }
    set_map(*b);
}


}  // namespace z2util
