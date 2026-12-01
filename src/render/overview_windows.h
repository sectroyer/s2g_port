// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/text.h"
#include "render/ui.h"
#include "sim/game.h"

#include <optional>
#include <string>
#include <vector>

namespace s2 {

// The main selection: a window of buttons that open the player's other
// windows.
class MainMenuWindow : public Movable {
public:
    enum class Item { Distribution, Transport, Tools, Statistics, WareStatistics, Buildings, Inventory, Productivity, Military, Ships, Options };

    void open() { open_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const TextArchive* texts, float sw, float sh);
    // The item clicked (the window closes then); `inside` tells whether the
    // click belonged to the window.
    std::optional<Item> click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 190, kH = 238;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}); }
    static SDL_FRect button(SDL_FRect f, int i);
    bool open_ = false;
};

// The options: save and load, sound effects and music on or off, full
// screen, back to the main menu, quit.
class OptionsWindow : public Movable {
public:
    enum class Item { Save, Load, Effects, Music, Fullscreen, MainMenu, Quit, EffectsVolume, MusicVolume, Autosave, CdPlayer, MidiPlayer, Keyboard, ReadMe };
    void open() { open_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    // The port's own row (full screen, quit) under the game's; not on a
    // touch screen, where the app is always full screen and is not quit.
    void setPortRow(bool on) { portRow_ = on; }
    void setState(bool effects, bool music, bool fullscreen, int effectsVolume, int musicVolume, int autosave) {
        effects_ = effects, music_ = music, fullscreen_ = fullscreen, effectsVolume_ = effectsVolume, musicVolume_ = musicVolume;
        autosave_ = autosave;
    }
    // The autosave choices, in minutes (0 off), as the game offers them.
    static constexpr std::array<int, 5> kAutosave = {0, 15, 30, 60, 120};
    // The volume a click on a volume's arrows set.
    int clickedVolume() const { return clickedVolume_; }
    void draw(Ui& ui, const TextArchive* texts, float sw, float sh);
    std::optional<Item> click(float x, float y, float sw, float sh, bool* inside);

private:
    // The game menu (title 155) is 244 x 434; below it the port's own:
    // autosave, full screen and quit.
    static constexpr float kW = 244, kH = 434, kPortRow = 30;
    SDL_FRect frame(float sw, float sh) const {
        const float h = kH + (portRow_ ? kPortRow : 0);
        return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - h) / 2), kW, h});
    }
    bool open_ = false, effects_ = true, music_ = true, fullscreen_ = false, portRow_ = true;
    int effectsVolume_ = 100, musicVolume_ = 100, clickedVolume_ = 100, autosave_ = 0;
};

// The attack window for an enemy building: how many soldiers to send (up to
// what is available), strong or weak ones first, and the attack.
class AttackWindow : public Movable {
public:
    void open(NodePos target) { open_ = true, target_ = target, count_ = 1, strong_ = true; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, float sw, float sh);
    // The attack, when its button was clicked.
    std::optional<cmd::Attack> click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 240, kH = 150;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}); }
    static SDL_FRect button(SDL_FRect f, int i);  // 0 less, 1 more, 2 strong, 3 weak, 4 attack
    bool open_ = false, strong_ = true;
    NodePos target_{};
    int count_ = 1;
};

// The game's ship register: one of the player's ships at a time on a
// parchment (its name, number, picture and cargo); first, previous, next,
// last, go to it; a trade ship's target harbour, an expedition ship's stop;
// while an expedition waits for orders its ways and "found a colony".
class ShipListWindow : public Movable {
public:
    // What a click asks for: the view to a place, or a command to the ship.
    struct Result {
        std::optional<NodePos> goTo;
        std::optional<cmd::ShipCommand> command;
    };
    // At the player's first ship.
    void open() { open_ = true, ship_ = -1; }
    // At one ship (a click on it on the map, as in the game).
    void openAt(int ship) { open_ = true, ship_ = ship; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    // The ship picture (BOOT_Z.LST).
    void setShipSprites(const ItemArchive* a) { shipSprites_ = a; }
    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, const TextArchive* names, float sw, float sh);
    std::optional<Result> click(float x, float y, const Game& game, int viewer, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 252, kH = 238;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}); }
    // The viewer's ships (indices into the game's ships).
    static std::vector<int> shipsOf(const Game& game, int viewer);
    // The ship shown (its position in shipsOf), or -1 without ships.
    int current(const Game& game, int viewer);
    bool open_ = false;
    int ship_ = -1;
    const ItemArchive* shipSprites_ = nullptr;
};

// The post: the game's letters to the player (at most 20, the oldest goes),
// one at a time with its time; go to the place, delete it.
class PostWindow : public Movable {
public:
    struct Letter {
        Game::Notice notice;
        std::uint64_t tick;  // when it came
    };
    // A new letter; false if one about the same attack is there already.
    bool add(const Game::Notice& n, std::uint64_t tick);
    void open() { open_ = true, unread_ = false, at_ = 1 << 20; }  // the newest one shown
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    bool empty() const { return letters_.empty(); }
    std::size_t size() const { return letters_.size(); }
    bool unread() const { return unread_; }
    void clear() { letters_.clear(), unread_ = false, at_ = 0; }
    // All letters, oldest first (kept with a saved game), and put back.
    const std::vector<Letter>& letters() const { return letters_; }
    void restore(std::vector<Letter> letters, bool unread) { letters_ = std::move(letters), unread_ = unread && !letters_.empty(), at_ = 0; }
    // `mission`: a campaign mission (the "Mission" button is there).
    void draw(Ui& ui, const TextArchive* texts, const TextArchive* names, int nation, bool mission, float sw, float sh);
    // What a click asks for beyond the window itself.
    struct Action {
        enum class Kind { GoTo, Mission, Save } kind;
        NodePos pos{};
    };
    std::optional<Action> click(float x, float y, bool mission, float sw, float sh, bool* inside);
    // A button by its number (0 first, 1 previous, 2 next, 3 last, 4 go to,
    // 5 delete), as the game's keys press them: the place for "go to".
    std::optional<NodePos> press(int button);
    // The game text of a letter (with '@' line breaks).
    static std::string text(const Letter& l, const TextArchive* texts, const TextArchive* names);

private:
    // The game's post office: 252 x 284 (window 0x0F).
    static constexpr float kW = 252, kH = 284;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}); }
    // The game's filters: all letters, or one category (military, the
    // geologists', economy, various).
    int filter_ = -1;
    bool shown(const Letter& l) const;
    std::vector<int> visible() const;  // indices of the letters the filter shows
    std::vector<Letter> letters_;
    int at_ = 0;  // position in visible()
    bool open_ = false, unread_ = false;
};

// Saving and loading: ten slots, each with the map and the game time it
// was saved at.
class SaveLoadWindow : public Movable {
public:
    struct Slot {
        bool used = false;
        std::string label;  // game text
        std::string name;   // shown instead of the slot's number (the autosave)
    };
    // `autosave`: the automatic save's choice (0 off, 1..4: 15, 30, 60, 120 minutes), shown when saving.
    void open(bool saving, std::vector<Slot> slots, int autosave = 0) {
        open_ = true, saving_ = saving, slots_ = std::move(slots), autosave_ = autosave;
    }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    bool saving() const { return saving_; }
    void draw(Ui& ui, const TextArchive* texts, float sw, float sh);
    // The slot clicked (loading: only a used one), or kAutosave + the
    // automatic save's new choice; `inside` as usual.
    static constexpr int kAutosave = 100;
    // On phones and tablets: a share button (the post's pigeon) by each used
    // slot when loading; a click on it gives kShare + the slot.
    static constexpr int kShare = 200;
    void setShare(bool on) { share_ = on; }
    SDL_FRect lastShareButton() const { return lastShare_; }  // where the share was asked from
    std::optional<int> click(float x, float y, float sw, float sh, bool* inside);

private:
    // The game's window: 250 x 320 (saving 340), the slots 218 x 20 from (16, 22), 22 apart.
    static constexpr float kW = 250;
    SDL_FRect frame(float sw, float sh) const {
        const float h = saving_ ? 340 : 320;
        return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - h) / 2), kW, h});
    }
    static SDL_FRect row(SDL_FRect f, int i) { return {f.x + 16, f.y + 22 + 22 * static_cast<float>(i), 218, 20}; }
    bool shares(int i) const { return share_ && !saving_ && i < static_cast<int>(slots_.size()) && slots_[static_cast<std::size_t>(i)].used; }
    SDL_FRect slotRow(SDL_FRect f, int i) const {
        SDL_FRect r = row(f, i);
        if (shares(i)) r.w -= 22;
        return r;
    }
    static SDL_FRect shareButton(SDL_FRect f, int i) { return {f.x + 16 + 218 - 20, f.y + 22 + 22 * static_cast<float>(i), 20, 20}; }
    SDL_FRect cancel(SDL_FRect f) const { return {f.x + 20, f.y + (saving_ ? 255.0f : 275.0f), 210, 20}; }
    static SDL_FRect autosaveButton(SDL_FRect f, int k) { return {f.x + 25 + 40 * static_cast<float>(k), f.y + 300, 40, 20}; }
    bool open_ = false, saving_ = false, share_ = false;
    int autosave_ = 0;
    std::vector<Slot> slots_;
    SDL_FRect lastShare_{};
};

// The end of a game: who won, then go on playing or back to the main menu.
class GameOverWindow : public Movable {
public:
    enum class Item { Continue, End };
    // `message`: a text instead of the winner (the world campaign's 581/582), or -1.
    void open(int winner, int message = -1) { open_ = true, winner_ = winner, message_ = message; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    // `leaders`: each player's leader (NAMES 250 + leader; -1 none), for the winners' portraits.
    void draw(Ui& ui, const Game& game, const std::array<int, 7>& leaders, const TextArchive* texts, float sw, float sh);
    std::optional<Item> click(float x, float y, float sw, float sh, bool* inside);

private:
    // The game's: 240 x 240.
    static constexpr float kW = 240, kH = 240;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}); }
    static SDL_FRect button(SDL_FRect f, int i) { return {f.x + 50, f.y + 170 + 24.0f * static_cast<float>(i), 140, 22}; }
    bool open_ = false;
    int winner_ = -1, message_ = -1;
};

// The game's CD player (F10) and MIDI player (F11): a button per audio track
// of the CD (up to 50) or per song (14), and for the CD the order to play
// them in; stop.
class MusicWindow : public Movable {
public:
    enum class Order { Single, Normal, Random };  // as the CD player names them
    struct Action {
        enum class Kind { Play, Order, Stop } kind = Kind::Stop;
        int index = 0;  // Play: the track's or song's place in the list
        Order order = Order::Single;
    };
    // `cd`: the CD player with the CD's track numbers; else the MIDI player.
    void open(bool cd, std::vector<int> tracks) { open_ = true, cd_ = cd, tracks_ = std::move(tracks); }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    bool cd() const { return cd_; }
    void setState(Order order, int playing) { order_ = order, playing_ = playing; }
    void draw(Ui& ui, const TextArchive* texts, float sw, float sh);
    std::optional<Action> click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 222;
    float height() const;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - height()) / 2), kW, height()}); }
    std::size_t count() const { return cd_ ? tracks_.size() : 14; }
    static SDL_FRect entry(SDL_FRect f, std::size_t i) { return {f.x + 11 + static_cast<float>(i % 5) * 40, f.y + 21 + static_cast<float>(i / 5) * 30, 40, 30}; }
    SDL_FRect modeButton(SDL_FRect f, int i) const;  // 0 single, 1 normal, 2 random, 3 stop
    bool open_ = false, cd_ = false;
    std::vector<int> tracks_;
    Order order_ = Order::Single;
    int playing_ = -1;  // the place in the list of what plays (-1 nothing)
};

// A text file of the game in a window (the keyboard layout, DATA/TXT2/KEYS.ENG,
// and the ReadMe), scrolled by the wheel or Page Up/Down.
class TextFileWindow : public Movable {
public:
    void open(std::string title, const Bytes& file);
    // The game's help texts: words wrapped to a window `width` wide, as
    // high as the text needs.
    void openHelp(std::string title, const Bytes& file, float width);
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, float sw, float sh);
    void click(float x, float y, float sw, float sh, bool* inside);
    // Lines up (negative) or down; true if the window is under (x, y).
    bool scroll(int lines, float x, float y, float sw, float sh);
    void page(int pages) { scrollBy(pages * (rows() - 1)); }

private:
    static constexpr float kW = 440, kH = 340, kLine = 14;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - w_) / 2), std::max(4.0f, (sh - h_) / 2), w_, h_}); }
    int rows() const { return static_cast<int>((h_ - Ui::kTitleHeight - Ui::kBottomHeight - 8) / kLine); }
    void scrollBy(int lines);
    float w_ = kW, h_ = kH;
    bool wrap_ = false;  // the lines still to be wrapped (on the first draw)
    bool open_ = false;
    std::string title_;
    std::vector<std::string> lines_;
    int top_ = 0;
};

// The game's help line (I, 554): a small window that shows the tooltip of
// whatever the pointer is over, where it stays.
class HelpLineWindow : public Movable {
public:
    void toggle() { open_ = !open_; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const TextArchive* texts, const std::string& text, float sw, float sh);
    void click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 280, kH = 50;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, sh - kH - 100), kW, kH}); }
    bool open_ = false;
};

// The inventory: wares or people in all of the player's storehouses
// together (the game's layout: 167 x 370, the items in blocks of nine, a
// row of four over a row of five; the help and wares/people buttons at the
// bottom over a help line).
class InventoryWindow : public Movable {
public:
    void open(int page = 0) { open_ = true, page_ = page; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void draw(Ui& ui, const Game& game, int viewer, const TextArchive* texts, const TextArchive* names, float sw, float sh);
    void click(float x, float y, float sw, float sh, bool* inside);
    // Where item `i` sits in the window (28 x 40, from its top-left).
    static SDL_FPoint item(int i);

private:
    static constexpr float kW = 167, kH = 370;
    SDL_FRect frame(float sw, float sh) const { return moved({std::max(4.0f, (sw - kW) / 2), std::max(4.0f, (sh - kH) / 2), kW, kH}); }
    static SDL_FRect pageButton(SDL_FRect f) { return {f.x + 50, f.y + f.h - 47, 64, 32}; }
    bool open_ = false;
    int page_ = 0;  // 0 wares, 1 people
};

// The player's buildings by type: how many (finished and under
// construction), or how productive each type is.
class BuildingsWindow : public Movable {
public:
    void open(bool productivity) { open_ = true, productivity_ = productivity; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    // `names`: NAMES.ENG (the productivity window's building names).
    void draw(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, const TextArchive* names, float sw, float sh);
    void click(float x, float y, float sw, float sh, bool* inside);

private:
    static constexpr float kW = 300, kH = 345;
    // The productivity window is the game's: 246 x 376.
    SDL_FRect frame(float sw, float sh) const {
        const float w = productivity_ ? 246 : 187, h = productivity_ ? 376 : 370;  // the game's sizes
        return moved({std::max(4.0f, (sw - w) / 2), std::max(4.0f, (sh - h) / 2), w, h});
    }
    void drawProductivity(Ui& ui, const Game& game, int viewer, int nation, const TextArchive* texts, SDL_FRect f);
    bool open_ = false;
    bool productivity_ = false;
};

}  // namespace s2

namespace s2 {

// The game's two questions: "Demolish?" (200 x 200: the building's picture
// and name; do it, cancel, go to) and "End game?" ("End chapter?" in a
// campaign; 240 x 100: do it, cancel, save first).
class ConfirmWindow : public Movable {
public:
    enum class Choice { None, DoIt, Cancel, GoTo, Save };
    void openDemolish(u16 building) { open_ = true, endGame_ = false, building_ = building; }
    void openEndGame(bool chapter) { open_ = true, endGame_ = true, chapter_ = chapter; }
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    bool endGame() const { return endGame_; }
    u16 building() const { return building_; }
    // `nationSprites`: each nation's building archive (in `palette`).
    void draw(Ui& ui, const Game& game, const std::array<int, 7>& nations, const std::array<const ItemArchive*, 4>& nationSprites,
              const Palette* palette, const TextArchive* names, const TextArchive* texts, float sw, float sh);
    // A press: what was chosen (the window closes itself on do it and cancel).
    Choice click(float x, float y, float sw, float sh, bool* inside);

private:
    SDL_FRect frame(float sw, float sh) const {
        const float w = endGame_ ? 240 : 200, h = endGame_ ? 100 : 200;
        return moved({std::max(4.0f, (sw - w) / 2), std::max(4.0f, (sh - h) / 2), w, h});
    }
    bool open_ = false, endGame_ = false, chapter_ = false;
    u16 building_ = 0xFFFF;
};

}  // namespace s2
