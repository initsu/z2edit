#include "imwidget/simplemap.h"
#include <gflags/gflags.h>
#include <vector>

#include "alg/palace.h"
#include "imwidget/imapp.h"
#include "imwidget/imutil.h"
#include "imwidget/error_dialog.h"
#include "util/config.h"
#include "absl/strings/str_cat.h"

DEFINE_bool(render_items_in_known_banks, false,
            "Render items and enemies from known bank locations");
DECLARE_bool(reminder_dialogs);

namespace z2util {

SimpleMap::SimpleMap()
  : ImWindowBase(false),
    changed_(false),
    object_box_(true),
    enemy_box_(true),
    avail_box_(true),
    bgmap_(false),
    scale_(1.0),
    mapsel_(0),
    tab_(0),
    startscreen_(0),
    title_("Sideview Editor"),
    window_title_("Sideview Editor##SimpleMap"),
    grayout_(256, 208) {
    location_id_ = -1;
    region_ = -1;
    for(int y=0; y<grayout_.height(); y++) {
        for(int x=0; x<grayout_.width(); x++) {
            grayout_.SetPixel(x, y, 0xc0000000);
        }
    }
    grayout_.Update();
}

SimpleMap::SimpleMap(Mapper* m, const Map& map, int startscreen,
                     int location_id, int region)
  : SimpleMap() {
    set_mapper(m);
    SetMap(map);
    startscreen_ = startscreen;
    mapsel_ = -1;
    title_ = map.name();
    location_id_ = location_id;
    region_ = region;
    // The window id must be stable so imgui.ini can persist position/size
    // across sessions.  Key spawned windows on the map's pointer bank/address
    // so each instance gets a unique, persistent key.
    window_title_ = absl::StrCat(title_, "##SimpleMap:",
                                 map.pointer().bank(), ":",
                                 map.pointer().address());
    bgmap_ = map.world() == -1;
}

SimpleMap* SimpleMap::Spawn(Mapper* m, const Map& map, int startscreen,
                            int location_id, int region) {
    // window_title_ is the ImGui window id drawn by SimpleMap::Draw; two
    // instances with the same id would both draw into the same window,
    // duplicating its controls.  Reuse (and raise) an existing window keyed on
    // that title rather than spawning a duplicate.
    std::string title = absl::StrCat(map.name(), "##SimpleMap:",
                                     map.pointer().bank(), ":",
                                     map.pointer().address());
    auto* existing = dynamic_cast<SimpleMap*>(
        ImApp::Get()->FindAndRaiseDrawCallback(
            [&title](ImWindowBase* w) {
                auto* sm = dynamic_cast<SimpleMap*>(w);
                return sm != nullptr && sm->window_title_ == title;
            }));
    if (existing != nullptr) {
        // Adopt any newly-known emulation context.
        if (location_id >= 0) existing->location_id_ = location_id;
        if (region >= 0) existing->region_ = region;
        // Retire any leftover duplicate instances with the same id so only
        // one window keeps drawing these controls.
        for (const auto& w : ImApp::Get()->DrawCallbacks()) {
            auto* sm = dynamic_cast<SimpleMap*>(w);
            if (sm != nullptr && sm != existing && sm->window_title_ == title) {
                sm->set_visible(false);
                sm->set_want_dispose(true);
            }
        }
        return existing;
    }
    SimpleMap *sm = new SimpleMap(m, map, startscreen, location_id, region);
    sm->visible_ = true;
    ImApp::Get()->AddDrawCallback(sm);
    return sm;
}

int SimpleMap::ItemYOffset(int x, int y, uint8_t item) const {
    // Align the elevator sprite at param 0, then lift it 8 px per Z2R step.
    return item == ELEVATOR ? 9 - 8 * decomp_.item_param(x, y) : 0;
}

void SimpleMap::DrawMap(const ImVec2& pos) {
    float size = 16.0 * scale_;
    auto* draw = ImGui::GetWindowDrawList();
    auto sp = ImGui::GetCursorScreenPos();
    for(int y=0; y<decomp_.height(); y++) {
        for(int x=0; x<decomp_.width(); x++) {
            cache_.Get(decomp_.map(x, y)).DrawAt(
                    pos.x + x*size, pos.y + y*size, scale_);

        }
    }
    for(int y=0; y<decomp_.height(); y++) {
        for(int x=0; x<decomp_.width(); x++) {
            uint8_t item = decomp_.item(x, y);
            if (item != 0xFF) {
                auto& sprite = items_.Get(item);
                float dy = ItemYOffset(x, y, item) * scale_;
                sprite.DrawAt(pos.x + x*size, pos.y + y*size + dy, scale_);
                if (item != ELEVATOR && !avail_.get(x) && avail_.show()) {
                    float rx = sprite.width() * scale_ / 2.0;
                    float ry = sprite.height() * scale_ / 2.0;
                    draw->AddCircle(
                            ImVec2(sp.x + x*size + rx, sp.y + y*size + ry),
                            (rx+ry)/1.333, RED, 20, 2.0f);
                    draw->AddLine(
                            ImVec2(sp.x + x*size, sp.y + y*size),
                            ImVec2(sp.x + x*size + sprite.width() * scale_,
                                   sp.y + y*size + sprite.height() * scale_),
                            RED, 2.0f);

                }
            }
        }
    }
    for(const auto& e : enemies_.data()) {
        enemy_.Get(e.enemy).DrawAt(pos.x + e.x*size, pos.y + e.y*size, scale_);
    }
    int start = startscreen_ * 16;
    int end = start + decomp_.mapwidth();;
    for(int x=0; x<decomp_.width(); x+=16) {
        if (!(x >= start && x < end)) {
            grayout_.DrawAt(pos.x + x*size, pos.y + 0, scale_);
        }
    }
}

void SimpleMap::RenderToBuffer(GLBitmap *buffer) {
    int size = 16;
    for(int y=0; y<decomp_.height(); y++) {
        for(int x=0; x<decomp_.width(); x++) {
            buffer->Blit(x*size, y*size, size, size,
                         cache_.Get(decomp_.map(x, y)).data());

        }
    }
    for(int y=0; y<decomp_.height(); y++) {
        for(int x=0; x<decomp_.width(); x++) {
            uint8_t item = decomp_.item(x, y);
            if (item != 0xFF) {
                auto& sprite = items_.Get(item);
                int dy = ItemYOffset(x, y, item);
                buffer->Blit(x*size, y*size + dy, sprite.width(), sprite.height(),
                             sprite.data());
            }
        }
    }
    for(const auto& e : enemies_.data()) {
        auto& sprite = enemy_.Get(e.enemy);
        buffer->Blit(e.x*size, e.y*size, sprite.width(), sprite.height(),
                     sprite.data());
    }
    int start = startscreen_ * 16;
    int end = start + decomp_.mapwidth();;
    for(int x=0; x<decomp_.width(); x+=16) {
        if (!(x >= start && x < end)) {
            buffer->Blit(x*size, 0, grayout_.width(), grayout_.height(),
                         grayout_.data());
        }
    }
}

std::unique_ptr<GLBitmap> SimpleMap::RenderToNewBuffer() {
    std::unique_ptr<GLBitmap> buffer(new GLBitmap(decomp_.width()*16,
                                                  decomp_.height()*16));
    RenderToBuffer(buffer.get());
    return buffer;
}

void SimpleMap::StartEmulator(int screen) {
    uint8_t region = uint8_t(map_.subworld() ? map_.subworld() : map_.overworld());
    uint8_t town_code = map_.code();
    uint8_t world = map_.world();
    PalaceLayout layout(mapper_);
    uint8_t palace_code = uint8_t(layout.PalaceNumber(world, map_.area()));
    uint8_t location_id = 1;

    if (world == 3 /* P125 */ || world == 4 /* P346 */ ) {
        town_code = 0;
        region = (region_ >= 0) ? uint8_t(region_)
                                : uint8_t(layout.Region(world, map_.area()));
        location_id = (location_id_ >= 0) ? uint8_t(location_id_)
                                          : uint8_t(layout.LocationID(world, map_.area()));
    } else if (world == 5) { // GP
        town_code = 0;
        region = (region_ >= 0) ? uint8_t(region_)
                                : uint8_t(layout.Region(world, map_.area()));
        location_id = (location_id_ >= 0) ? uint8_t(location_id_)
                                          : uint8_t(layout.LocationID(world, map_.area()));
    } 
    uint8_t params[] = {
        uint8_t(map_.address().bank()), // prg bank
        region,
        world,
        town_code,
        palace_code,
        location_id,
        uint8_t(map_.area()),           // map number
        uint8_t(screen),                // start screen
        uint8_t(map_.overworld()),      // prev_overworld
        uint8_t(map_.chr().bank()),     // chr bank
    };
    ImApp::Get()->ProcessMessage("emulate_at", params);
}

bool SimpleMap::Draw() {
    if (!visible_)
        return changed_;

    ImGui::SetNextWindowSize(ImVec2(1024, 700), ImGuiCond_FirstUseEver);
    ImGui::Begin(window_title_.c_str(), &visible_);
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    std::vector<const char*> names(ri.map().size());
    int len=0, start=0;
    int mapsel = mapsel_;
    bool want_redraw = false;

    for(const auto& m : ri.map()) {
        start++;
        if (m.type() == z2util::MapType::OVERWORLD)
            continue;
        names[len] = m.name().c_str();
        if (mapsel_ == -1 && title_ == m.name()) {
            mapsel_ = len;
        }
        len++;
    }
    start -= len;

    ImGui::PushItemWidth(400);
    if (ImGui::Combo("Map", &mapsel_, names.data(), len)) {
        if (FLAGS_reminder_dialogs && changed_) {
            ErrorDialog::Spawn("Discard Chagnes", 
                ErrorDialog::OK | ErrorDialog::CANCEL,
                "Discard Changes to map?")->set_result_cb([this, mapsel, ri, start](int result) {
                    if (result == ErrorDialog::OK) {
                        SetMap(ri.map(start + mapsel_));
                    } else {
                        mapsel_ = mapsel;
                    }
            });
        } else {
            SetMap(ri.map(start + mapsel_));
        }
    }
    ImGui::PopItemWidth();

    ImGui::PushItemWidth(80);
    ImGui::SameLine();
    if (ImGui::Button("Commit to ROM")) {
        holder_.Save([this]() {
            if (!bgmap_) {
                connection_.Save();
                enemies_.Save();
                avail_.Save();
            }
            changed_ = false;
            ImApp::Get()->ProcessMessage(
                    "commit", absl::StrCat("Map edits to ", map_.name()).c_str());
        });
    }
    ImGui::SameLine();
    bool can_emulate = !(bgmap_ || map_.type() == z2util::MapType::OUTDOORS);
    if (can_emulate && ImGui::Button("Emulate")) {
        ImGui::OpenPopup("Emulate");
    }
    if (ImGui::BeginPopup("Emulate")) {
        ImGui::Text("Start Link on:");
        if (ImGui::Button("Screen 1")) StartEmulator(0);
        if (ImGui::Button("Screen 2")) StartEmulator(1);
        if (ImGui::Button("Screen 3")) StartEmulator(2);
        if (ImGui::Button("Screen 4")) StartEmulator(3);
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImApp::Get()->HelpButton("sideview-editor", true);

    ImGui::Text("View: ");
    ImGui::SameLine();
    ImGui::InputInt("Screen", &startscreen_);
    startscreen_ = Clamp(startscreen_, 0, 3);
    ImGui::SameLine();
    ImGui::InputFloat("Zoom", &scale_, 0.25, 1.0);
    scale_ = Clamp(scale_, 0.25f, 8.0f);
    ImGui::PopItemWidth();

    ImGui::SameLine(); ImGui::Text("| Box:");
    ImGui::SameLine(); ImGui::Checkbox("Object", &object_box_);
    holder_.set_show_origin(object_box_);

    if (!bgmap_) {
        ImGui::SameLine(); ImGui::Checkbox("Enemy", &enemy_box_);
        enemies_.set_show_origin(enemy_box_);
        ImGui::SameLine(); ImGui::Checkbox("Avail", &avail_box_);
        avail_.set_show(avail_box_);
    }


    ImGui::BeginChild("image", ImVec2(0, (decomp_.height()+2)*16.0*scale_),
                      true, ImGuiWindowFlags_HorizontalScrollbar);
    ImVec2 cursor = ImGui::GetCursorPos();
    DrawMap(cursor);
    ImGui::SetCursorPos(cursor);
    if (holder_.DrawPopup(scale_)) {
        ZLOG(INFO, "map changed");
        changed_ = true;
        want_redraw = true;
    }
    changed_ |= enemies_.DrawPopup(scale_);
    ImGui::EndChild();

    if (map_.type() != z2util::MapType::OVERWORLD) {
        MapHolder::DrawResult draw_result = MapHolder::DR_NONE;
        if (ImGui::BeginTabBar("SideviewTabs", ImGuiTabBarFlags_None)) {
            if (ImGui::BeginTabItem("Map Commands")) {
                draw_result = holder_.Draw();
                if (draw_result != MapHolder::DR_NONE) {
                    changed_ = true;
                    want_redraw = true;
                }
                ImGui::EndTabItem();
            }
            if (!bgmap_ && ImGui::BeginTabItem("Connections")) {
                changed_ |= connection_.Draw();
                ImGui::EndTabItem();
            }
            if (!bgmap_ && ImGui::BeginTabItem("Enemy List")) {
                changed_ |= enemies_.Draw();
                ImGui::EndTabItem();
            }
            if (!bgmap_ && ImGui::BeginTabItem("Item Availability")) {
                changed_ |= avail_.Draw();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Swap/Copy")) {
                if (swapper_.Draw()) {
                    SetMap(map_);
                }
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        if (want_redraw) {
            decomp_.Clear();
            decomp_.DecompressSideView(holder_.MapDataAbs().data());
            if (draw_result == MapHolder::DR_PALETTE_CHANGED) {
                cache_.Clear();
                cache_.set_palette(decomp_.palette());
            }
        }
    }
    ImGui::End();
    return changed_;
}

void SimpleMap::SetMap(const z2util::Map& map, int mapsel) {
    const auto& ri = ConfigLoader<RomInfo>::GetConfig();
    // Loading a different room invalidates the emulation context (the
    // entrance slot/region only applies to the map it was opened from).
    if (map_.pointer().bank() != map.pointer().bank() ||
        map_.pointer().address() != map.pointer().address()) {
        location_id_ = -1;
        region_ = -1;
    }
    map_ = map;
    bgmap_ = map.world() == -1;
    if (mapsel != -1) mapsel_ = mapsel;

    decomp_.Init();
    decomp_.Decompress(map);
    startscreen_ = 0;

    connection_.set_mapper(mapper_);
    cache_.set_mapper(mapper_);
    cache_.Init(map);

    items_.set_mapper(mapper_);
    Address ipal;
    // FIXME(cfrantz): hardcoded palette location
    ipal.set_bank(decomp_.palette().bank());
    ipal.set_address(0x809e);
    items_.Init(ri.items());
    items_.set_palette(ipal);

    enemy_.set_mapper(mapper_);
    enemy_.Init(decomp_.EnemyInfo());
    enemy_.set_palette(ipal);

    if (FLAGS_render_items_in_known_banks) {
        // Use the CHR banks set in the configuration.
        items_.set_use_iteminfo_chr(true);
        enemy_.set_use_iteminfo_chr(true);
    } else {
        // Use the CHR banks associated with this map.
        Address chr;
        chr.set_bank(cache_.chr().bank() & ~1);
        items_.set_chr(chr);
        enemy_.set_chr(chr);
    }

    holder_.set_mapper(mapper_);
    enemies_.set_mapper(mapper_);
    avail_.set_mapper(mapper_);
    swapper_.set_mapper(mapper_);
    if (map_.type() != MapType::OVERWORLD) {
        cache_.set_palette(decomp_.palette());
        holder_.Parse(map);
        holder_.set_cursor_moves_left(decomp_.cursor_moves_left());
        if (!bgmap_) {
            // Background maps don't have these.
            connection_.Parse(map);
            enemies_.Parse(map);
            avail_.Parse(map);
        }
        swapper_.set_map(map);
    }
    changed_ = false;
}

}  // namespace z2util
