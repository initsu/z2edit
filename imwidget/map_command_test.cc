#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "imgui.h"
#include "imgui_internal.h"
#include "imwidget/map_command.h"
#include "nes/cartridge.h"
#include "nes/mapper1.h"

namespace {

constexpr int kTileSize = 16;
constexpr int kRow = 2;
constexpr int kTileSpacing = 3;

using Catch::Generators::table;

class EditorFrames {
  public:
    EditorFrames() {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1024, 768);
        io.Fonts->Build();
    }

    ~EditorFrames() { ImGui::DestroyContext(); }

    template <typename Draw>
    bool DrawFrame(Draw draw) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("Sideview", nullptr, ImGuiWindowFlags_NoTitleBar);
        const bool changed = draw();
        ImGui::End();
        ImGui::EndFrame();
        return changed;
    }

    template <typename Draw>
    bool ChoosePopupAction(int tile, const char* action, Draw draw) {
        ImVec2 origin;
        DrawFrame([&] {
            origin = ImGui::GetCursorScreenPos();
            return draw();
        });

        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(origin.x + (tile + 0.5f) * kTileSize,
                            origin.y + (kRow + 0.5f) * kTileSize);
        io.AddMouseButtonEvent(ImGuiMouseButton_Right, true);
        DrawFrame(draw);
        io.AddMouseButtonEvent(ImGuiMouseButton_Right, false);
        DrawFrame(draw);
        DrawFrame(draw);

        // Activate the named button without depending on the popup's layout.
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        REQUIRE_FALSE(popups.empty());
        REQUIRE(popups.back().Window);
        ImGui::ActivateItemByID(popups.back().Window->GetID(action));
        return DrawFrame(draw);
    }
};

std::vector<int> Tiles(int count) {
    std::vector<int> tiles;
    for (int i = 1; i <= count; ++i)
        tiles.push_back(i * kTileSpacing);
    return tiles;
}

void CheckEnemyPopup(int index, int count, bool copy) {
    const char* action = copy ? "Copy" : "Delete";
    CAPTURE(action, index, count);
    EditorFrames frames;
    z2util::MapEnemyList enemies;
    enemies.Init();
    auto expected = Tiles(count);
    for (int tile : expected)
        enemies.data().emplace_back(0, tile, kRow);

    const int tile = expected[index];
    if (copy)
        expected.insert(expected.begin() + index, tile);
    else
        expected.erase(expected.begin() + index);

    auto draw = [&] { return enemies.DrawPopup(1.0f); };
    float original_right = 0;
    frames.DrawFrame([&] {
        const bool changed = draw();
        original_right = ImGui::GetCurrentWindowRead()->DC.CursorMaxPos.x;
        return changed;
    });
    float edited_right = 0;
    const bool changed = frames.ChoosePopupAction(tile, action, [&] {
        const bool edited = draw();
        edited_right = ImGui::GetCurrentWindowRead()->DC.CursorMaxPos.x;
        return edited;
    });
    CHECK(changed);
    // The rightmost enemy should still be visited in the deletion frame.
    CHECK(edited_right == original_right);

    std::vector<int> actual;
    for (const auto& enemy : enemies.data())
        actual.push_back(enemy.x);
    CHECK(actual == expected);
}

void CheckCommandDeletion(int index, int count, bool popup) {
    CAPTURE(index, count);
    // One PRG bank with a pointer at $8000 and a sideview command list at $8100.
    std::string rom = "NES\x1a";
    rom.resize(16 + 0x4000, '\0');
    rom[4] = 1;
    rom[16 + 1] = static_cast<char>(0x81);
    rom[16 + 0x100] = static_cast<char>(4 + 2 * count);
    for (int i = 0; i < count; ++i)
        rom[16 + 0x104 + 2 * i] = (kRow << 4) | kTileSpacing;
    Cartridge cart;
    cart.LoadRom(rom);
    Mapper1 mapper(&cart);
    z2util::Map map;
    map.mutable_pointer()->set_address(0x8000);
    z2util::MapHolder holder(&mapper);
    holder.Parse(map);

    EditorFrames frames;
    auto expected = Tiles(count);
    const int tile = expected[index];
    expected.erase(expected.begin() + index);

    bool changed = false;
    if (popup) {
        changed = frames.ChoosePopupAction(tile, "Delete", [&] {
            return holder.DrawPopup(1.0f);
        });
    } else {
        ImGuiID button = 0;
        frames.DrawFrame([&] {
            holder.Draw();
            const ImGuiID commands = ImGui::GetID("commands");
            for (auto* child : ImGui::GetCurrentWindowRead()->DC.ChildWindows) {
                if (child->ChildId == commands)
                    button = ImHashStr("X", 0, child->GetID(index));
            }
            return false;
        });
        REQUIRE(button != 0);
        ImGui::ActivateItemByID(button);
        changed = frames.DrawFrame([&] {
            return holder.Draw() == z2util::MapHolder::DR_CHANGED;
        });
    }
    CHECK(changed);

    std::vector<int> actual;
    for (const auto& command : *holder.mutable_command())
        actual.push_back(command.absx());
    CHECK(actual == expected);
}

}  // namespace

TEST_CASE("Enemy popup deletes enemies at each list position", "[z2edit][ui][sideview]") {
    const auto [index, count] = GENERATE(table<int, int>({{0, 1}, {0, 3}, {1, 3}, {2, 3}}));
    CheckEnemyPopup(index, count, false);
}

TEST_CASE("Enemy popup copies the selected enemy", "[z2edit][ui][sideview]") {
    CheckEnemyPopup(1, 3, true);
}

TEST_CASE("Map command popup deletes commands at each list position", "[z2edit][ui][sideview]") {
    const auto [index, count] = GENERATE(table<int, int>({{0, 1}, {0, 3}, {1, 3}, {2, 3}}));
    CheckCommandDeletion(index, count, true);
}

TEST_CASE("Map command list deletes commands at each list position", "[z2edit][ui][sideview]") {
    const auto [index, count] = GENERATE(table<int, int>({{0, 1}, {0, 3}, {1, 3}, {2, 3}}));
    CheckCommandDeletion(index, count, false);
}

TEST_CASE("Pasted sideview data is written on commit", "[z2edit][ui][sideview]") {
    const bool grows = GENERATE(false, true);
    CAPTURE(grows);

    constexpr int kPalaceBank = 0x1c;
    constexpr int kOriginalRoom = 0x8100;
    constexpr int kFreeSpace = 0xb000;
    std::string rom = "NES\x1a";
    rom.resize(16 + 16 * 0x4000, '\0');
    rom[4] = 16;
    Cartridge cart;
    cart.LoadRom(rom);
    Mapper1 mapper(&cart);

    // Leave one free block in the extended bank and a sentinel after the old room.
    for (int addr = 0x8000; addr < 0xc000; ++addr)
        mapper.WritePrgBank(kPalaceBank, addr, 0x55);
    for (int addr = kFreeSpace; addr < kFreeSpace + 16; ++addr)
        mapper.WritePrgBank(kPalaceBank, addr, 0xff);
    const std::vector<uint8_t> original = {6, 0, 0, 0, 0x21, 0};
    for (size_t i = 0; i < original.size(); ++i)
        mapper.WritePrgBank(kPalaceBank, kOriginalRoom + i, original[i]);

    z2util::Map map;
    map.set_type(z2util::MapType::PALACE);
    map.mutable_pointer()->set_bank(4);
    map.mutable_pointer()->set_address(0x8000);
    mapper.WriteWord(map.pointer(), 0, kOriginalRoom);
    z2util::MapHolder holder(&mapper);
    holder.Parse(map);
    holder.set_cursor_moves_left(false);

    EditorFrames frames;
    ImGuiID input_id = 0;
    auto draw = [&] {
        input_id = ImGui::GetID("bytes");
        return holder.Draw() == z2util::MapHolder::DR_PALETTE_CHANGED;
    };
    frames.DrawFrame(draw);
    ImGui::ActivateItemByID(input_id);
    frames.DrawFrame(draw);
    auto* input = ImGui::GetInputTextState(input_id);
    REQUIRE(input);
    input->SelectAll();
    ImGui::GetIO().AddInputCharactersUTF8(grows ? "0800000023002200" : "060000002300");
    frames.DrawFrame(draw);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
    REQUIRE(frames.DrawFrame(draw));

    const auto expected = grows
        ? std::vector<uint8_t>{8, 0, 0, 0, 0x23, 0, 0x22, 0}
        : std::vector<uint8_t>{6, 0, 0, 0, 0x23, 0};
    CHECK(holder.MapDataAbs() == expected);
    CHECK(mapper.ReadPrgBank(kPalaceBank, kOriginalRoom + 4) == original[4]);
    bool committed = false;
    holder.Save([&] { committed = true; });
    REQUIRE(committed);

    // Emulation launches a copy of the cartridge after the room is committed.
    Cartridge copy(cart);
    Mapper1 emulator_mapper(&copy);
    const int room_addr = emulator_mapper.ReadWord(map.pointer(), 0);
    if (grows) {
        CHECK(room_addr >= kFreeSpace);
        CHECK(room_addr + expected.size() <= kFreeSpace + 16);
    } else {
        CHECK(room_addr == kOriginalRoom);
    }
    REQUIRE(room_addr >= 0x8000);
    REQUIRE(room_addr + expected.size() <= 0xc000);
    std::vector<uint8_t> saved;
    for (size_t i = 0; i < expected.size(); ++i)
        saved.push_back(emulator_mapper.ReadPrgBank(kPalaceBank, room_addr + i));
    CHECK(saved == expected);
    CHECK(emulator_mapper.ReadPrgBank(kPalaceBank, kOriginalRoom + original.size()) == 0x55);
}
