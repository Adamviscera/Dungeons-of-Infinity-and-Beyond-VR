#include "view/hd_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/vr_state.h"
#include "view/all_around.h"
#include "view/arcade_furniture.h"
#include "view/arcade_machines.h"
#include "view/chest_finds.h"
#include "view/flat_kinds.h"
#include "view/heights.h"
#include "view/kinds.h"
#include "view/laying.h"
#include "view/passed.h"
#include "view/read.h"
#include "view/shader_tools.h"
#include "view/threads.h"
#include "script/array.h"
#include "world/world.h"

namespace beyond {

namespace {
constexpr int kView = 1;       // the one that shows the room
constexpr float kOwnScale = 4;  // the game's own surfaces have so many units for one pixel of the room
constexpr uint32_t kBlack = 0xff000000;
constexpr const char* kFloorLayers[] = {"Tiles_Floor_Upper", "Tiles_Higher", "Tiles_Highest", "Tiles_Ceiling"};
constexpr double kBetweenFloors = 1400;  // the depth between the two
constexpr const char* kQualityNames[kQualities] = {"Low", "Medium", "High", "Best"};  // in the options
double mix(double a, double b, double part) { return a + (b - a) * part; }
}  // namespace

HdView::HdView(World& world, Drawing& drawing, Picture& picture, HdView* first)
    : world_(world), drawing_(drawing), graphics_(drawing.graphics), picture_(picture), own_shaders_(first ? nullptr : std::make_unique<ShaderSet>(drawing.graphics)),
      shaders_(first ? first->shaders_ : *own_shaders_), rooms_(world, drawing.graphics),
      games_(world.game), walker_(world.game), things_(world, rooms_, games_), lighting_(world, rooms_, &draughts_), staging_(world, rooms_, lighting_), stairwell_(drawing.graphics, shaders_, world, rooms_),
      hen_(world.game), pool_(world.game), ice_(world.game), effects_(world, drawing, rooms_, lighting_, &tossing_),
      scene_(drawing.graphics, shaders_, rooms_), workshop_(shaders_, rooms_, scene_.plants(), scene_.shades(), scene_.returned(), scene_.skins(), scene_.near_ground()), remembered_(drawing.graphics, rooms_), broken_(rooms_),
      lens_(drawing.graphics, shaders_), fringe_(drawing.graphics, shaders_), sides_(world.game),
      horizon_(drawing, shaders_, find_sprite(world.game, "sNovaPlace_Far")), wanted_(world.memory.names.number("NovaHDView")),
      wanted_quality_(world.memory.names.number("NovaHDQuality")), wanted_eye_(world.memory.names.number("NovaCamera")), motion_(world.memory.names.number("NovaRoomMotion")), blur_(world.memory.names.number("NovaHDBlur")),
      room_(world.memory.names.number("CurrentRoomIndex")), camera_x_(world.memory.names.number("X")),
      camera_y_(world.memory.names.number("Y")), passes_(world.memory.names.number("RoomTransition")),
      end_x_(world.memory.names.number("TransitionEndX")), end_y_(world.memory.names.number("TransitionEndY")), speed_(world.memory.names.number("MoveSpeed")), frame_(world.memory.names.number("NovaFrame")),
      shown_width_(world.memory.names.number("NovaShownWidth")), shown_height_(world.memory.names.number("NovaShownHeight")),
      shown_left_(world.memory.names.number("NovaShownLeft")), shown_top_(world.memory.names.number("NovaShownTop")), around_(world.memory.names.number("NovaAround")), extended_view_(world.memory.names.number("NovaExtendedView")), leaves_(world.memory.names.number("OutsideCameraDestroy")),
      curtain_(world.memory.names.number("DarkScreenAlpha")), width_(world.memory.names.number("W")), height_(world.memory.names.number("H")),
      palette_(world.memory.names.number("Palette")), third_(world.memory.names.number("NovaThird")),
      third_turn_(world.memory.names.number("NovaThirdTurn")), third_down_(world.memory.names.number("NovaThirdDown")),
      third_away_(world.memory.names.number("NovaThirdAway")), third_high_(world.memory.names.number("NovaThirdHigh")),
      third_view_(world.memory.names.number("NovaThirdView")), third_flight_(world.memory.names.number("NovaThirdFlight")),
      third_x_(world.memory.names.number("NovaThirdAtX")), third_y_(world.memory.names.number("NovaThirdAtY")),
      third_through_(world.memory.names.number("NovaThirdThrough")), third_door_(world.memory.names.number("NovaThirdDoor")),
      third_holds_(world.memory.names.number("NovaThirdHolds")), third_side_(world.memory.names.number("NovaSide")), third_talks_(world.memory.names.number("NovaThirdTalks")), third_off_(world.memory.names.number("NovaThirdOff")), third_shoulder_(world.memory.names.number("NovaShoulder")), vr_world_name_(world.memory.names.number("NovaVRWorld")), link_state_name_(world.memory.names.number("State")), pond_(find_object(world.game, "oGemPondWater")), menu_game_(find_object(world.game, "oMenu_Game")), inventory_(find_object(world.game, "oInventory")), map_obj_(find_object(world.game, "oMap")), dialogue_box_(find_object(world.game, "oDialogueBox")), chess_board_(find_object(world.game, "oChessBoard")), link_death_(find_object(world.game, "oLinkDeath")), fade_to_game_over_(world.memory.names.number("FadeToGameOver")), game_over_(world.memory.names.number("GameOver")), show_menu_(world.memory.names.number("ShowMenu")), facing_name_(world.memory.names.number("Facing")), in_door_facing_name_(world.memory.names.number("InDoor_Facing")), index_name_(world.memory.names.number("Index")), inventory_name_(world.memory.names.number("Inventory")), item_data_name_(world.memory.names.number("ItemData")), amount_name_(world.memory.names.number("Amount")), assists_name_(world.memory.names.number("NovaAssists")), bags_name_(world.memory.names.number("Bags")), slot_equiped_name_(world.memory.names.number("SlotEquiped")), slots_name_(world.memory.names.number("Slots")), item_class_name_(world.memory.names.number("ItemClass")), item_index_name_(world.memory.names.number("ItemIndex")), sword_sprite_(find_sprite(world.game, "sItem_Sword_Inventory") >= 0 ? find_sprite(world.game, "sItem_Sword_Inventory") : find_sprite(world.game, "sItem_Sword")), shield_sprite_(find_sprite(world.game, "sItem_Shield")), hud_heart_sprite_(find_sprite(world.game, "sHUD_Heart")), hud_rupee_sprite_(find_sprite(world.game, "sHUD_Icon_Rupees")), hud_key_sprite_(find_sprite(world.game, "sHUD_Icon_Keys")), forest_(drawing.graphics, shaders_), window_(drawing.graphics), between_(drawing.graphics) {
    game_view_.aim(1);
    scene_.camera = game_view_;
    watch_.on = true;
    picture.other = own_part();
}

Picture::Other HdView::own_part() {
    Picture::Other other;
    other.self = this;
    other.begin = [](void* self) { return static_cast<HdView*>(self)->begin_view(); };
    other.before = [](void* self, Layer& layer) { static_cast<HdView*>(self)->before(layer); };
    other.after = [](void* self, Layer& layer) { static_cast<HdView*>(self)->after(layer); };
    other.end = [](void* self) { static_cast<HdView*>(self)->end(); };
    other.element = [](void* self, Layer& layer, const Element& element) { return static_cast<HdView*>(self)->take(layer, element); };
    return other;
}

HdView::~HdView() {
    close();
    picture_.other = {};
}

double HdView::global(Name name, double otherwise) const { return read_number(world_.scripts.globals().find(name), otherwise); }

bool HdView::is_game_menu_open() const {
    // Route full-screen UI screens (pause, inventory, map, chess, and Game Over) to the floating VR quad layer.
    if (world_.first(menu_game_) || world_.first(inventory_) || world_.first(map_obj_) ||
        world_.first(chess_board_)) {
        return true;
    }
    if (Instance* const death = world_.first(link_death_)) {
        if (read_number(death->find(fade_to_game_over_), 0.0) > 0.5 ||
            read_number(death->find(game_over_), 0.0) > 0.5 ||
            read_number(death->find(show_menu_), 0.0) > 0.5) {
            return true;
        }
    }
    return false;
}

void HdView::sync_vr_globals() {
    const VrState& vr = VrState::get();
    if (!vr.active) return;
    Struct& globals = world_.scripts.globals();
    globals.set(wanted_eye_, Value(1.0));   // global.NovaCamera = 1 (Behind Link)
    globals.set(third_, Value(1.0));        // global.NovaThird = true so GML rotates movement & facing
    globals.set(third_flight_, Value(1.0)); // keep camera turn at full strength
    const double move_yaw = (vr.mode == VrCameraMode::kFirstPerson)
                                ? static_cast<double>(vr.eyes[0].yaw_deg)
                                : static_cast<double>(vr.snap_yaw_deg);
    const double norm_yaw = std::fmod(std::fmod(move_yaw, 360.0) + 360.0, 360.0);
    globals.set(third_turn_, Value(norm_yaw));
    const bool menu_open = is_game_menu_open();
    globals.set(vr_world_name_, Value((!menu_open) ? 1.0 : 0.0));

    // In first-person VR, keep Link's logical GML Facing aligned with the headset yaw so
    // backpedaling or strafing never turns Link around when carrying/throwing pots or attacking.
    if (vr.mode == VrCameraMode::kFirstPerson && !menu_open && !world_.first(link_death_)) {
        if (Instance* const link = world_.first(things_.link())) {
            if (read_number(link->find(in_door_facing_name_), 0.0) <= 0.5) {
                // GML macros: UP=1 (0 deg), RIGHT=4 (90 deg), DOWN=2 (180 deg), LEFT=3 (270 deg)
                const int cardinal = (norm_yaw >= 45.0 && norm_yaw < 135.0) ? 4
                                   : (norm_yaw >= 135.0 && norm_yaw < 225.0) ? 2
                                   : (norm_yaw >= 225.0 && norm_yaw < 315.0) ? 3
                                   : 1;
                link->set(facing_name_, Value(static_cast<double>(cardinal)));
            }
        }
    }

    // Sync player stats for VR haptics / Hybrid HUD pulse and extract native sword/shield sprites for 3D voxel extrusion.
    const Value* inv_val = globals.find(inventory_name_);
    Struct* inv = inv_val ? inv_val->structure() : nullptr;
    const Value* items_val = inv ? inv->find(item_data_name_) : nullptr;
    Array* items = items_val ? items_val->array() : nullptr;
    if (items && items->values.size() > 44) {
        VrState& vr_mut = VrState::get();
        if (Struct* heart = items->values[17].structure()) {
            const Value* hv_val = heart->find(amount_name_);
            if (hv_val && hv_val->is_number()) {
                vr_mut.player_hearts_q = std::max(0, static_cast<int>(std::lround(read_number(hv_val, 0.0) * 4.0)));
            }
        }
        if (Struct* heart_max = items->values[18].structure()) {
            const Value* hm_val = heart_max->find(amount_name_);
            if (hm_val && hm_val->is_number()) {
                vr_mut.player_hearts_max = static_cast<int>(std::lround(read_number(hm_val, -1.0)));
            }
        }
        if (Struct* magic = items->values[26].structure()) {
            const Value* mv_val = magic->find(amount_name_);
            if (mv_val && mv_val->is_number()) {
                vr_mut.player_magic = static_cast<int>(std::lround(read_number(mv_val, -1.0)));
            }
        }
        if (Struct* rupee = items->values[40].structure()) {
            const Value* rv_val = rupee->find(amount_name_);
            if (rv_val && rv_val->is_number()) {
                vr_mut.player_rupees = static_cast<int>(std::lround(read_number(rv_val, -1.0)));
            }
        }
        if (Struct* key = items->values[20].structure()) {
            const Value* kv_val = key->find(amount_name_);
            if (kv_val && kv_val->is_number()) {
                vr_mut.player_keys = static_cast<int>(std::lround(read_number(kv_val, -1.0)));
            }
        }
        if (sword_sprite_ >= 0) {
            int sword_idx = 0;
            if (Struct* sw = items->values[44].structure()) {
                sword_idx = std::max(0, static_cast<int>(std::lround(read_number(sw->find(index_name_), 0.0))));
            }
            if (sword_idx != cached_sword_index_) {
                Pixels px;
                if (drawing_.read_picture(sword_sprite_, static_cast<double>(sword_idx), px) && px.width > 0 && px.height > 0) {
                    vr_mut.voxel_sword.width = px.width;
                    vr_mut.voxel_sword.height = px.height;
                    vr_mut.voxel_sword.rgba = std::move(px.rgba);
                    vr_mut.voxel_sword.version++;
                    cached_sword_index_ = sword_idx;
                }
            }
        }
        if (shield_sprite_ >= 0) {
            int shield_idx = 0;
            if (Struct* sh = items->values[41].structure()) {
                shield_idx = std::max(0, static_cast<int>(std::lround(read_number(sh->find(index_name_), 0.0))));
            }
            if (shield_idx != cached_shield_index_) {
                Pixels px;
                if (drawing_.read_picture(shield_sprite_, static_cast<double>(shield_idx), px) && px.width > 0 && px.height > 0) {
                    vr_mut.voxel_shield.width = px.width;
                    vr_mut.voxel_shield.height = px.height;
                    vr_mut.voxel_shield.rgba = std::move(px.rgba);
                    vr_mut.voxel_shield.version++;
                    cached_shield_index_ = shield_idx;
                }
            }
        }
        // One-time native HUD sprite extraction (sHUD_Heart 0..4, sHUD_Icon_Rupees, sHUD_Icon_Keys) for diegetic VR HUD.
        if (!vr_mut.hud_sprites.loaded && hud_heart_sprite_ >= 0) {
            bool ok = true;
            for (int f = 0; f < 5; ++f) {
                Pixels px;
                if (drawing_.read_picture(hud_heart_sprite_, static_cast<double>(f), px) && px.width > 0 && px.height > 0) {
                    vr_mut.hud_sprites.hearts[f].width = px.width;
                    vr_mut.hud_sprites.hearts[f].height = px.height;
                    vr_mut.hud_sprites.hearts[f].rgba = std::move(px.rgba);
                    vr_mut.hud_sprites.hearts[f].version++;
                } else {
                    ok = false;
                }
            }
            if (hud_rupee_sprite_ >= 0) {
                Pixels px;
                if (drawing_.read_picture(hud_rupee_sprite_, 0.0, px) && px.width > 0 && px.height > 0) {
                    vr_mut.hud_sprites.rupee.width = px.width;
                    vr_mut.hud_sprites.rupee.height = px.height;
                    vr_mut.hud_sprites.rupee.rgba = std::move(px.rgba);
                    vr_mut.hud_sprites.rupee.version++;
                }
            }
            if (hud_key_sprite_ >= 0) {
                Pixels px;
                if (drawing_.read_picture(hud_key_sprite_, 0.0, px) && px.width > 0 && px.height > 0) {
                    vr_mut.hud_sprites.key.width = px.width;
                    vr_mut.hud_sprites.key.height = px.height;
                    vr_mut.hud_sprites.key.rgba = std::move(px.rgba);
                    vr_mut.hud_sprites.key.version++;
                }
            }
            if (ok) vr_mut.hud_sprites.loaded = true;
        }
        // Extract currently equipped inventory item sprite for native 3D voxel extrusion in Link's off-hand.
        int equip_class = -1;
        int equip_idx = 0;
        const Value* bags_val = inv ? inv->find(bags_name_) : nullptr;
        const Value* se_val = inv ? inv->find(slot_equiped_name_) : nullptr;
        Array* bags = bags_val ? bags_val->array() : nullptr;
        Array* se = se_val ? se_val->array() : nullptr;
        if (bags && se && se->values.size() >= 2) {
            const int bag_i = static_cast<int>(std::lround(read_number(&se->values[0], -1.0)));
            const int slot_i = static_cast<int>(std::lround(read_number(&se->values[1], -1.0)));
            if (bag_i >= 0 && static_cast<size_t>(bag_i) < bags->values.size()) {
                if (Struct* bag = bags->values[static_cast<size_t>(bag_i)].structure()) {
                    const Value* slots_val = bag->find(slots_name_);
                    if (Array* slots = slots_val ? slots_val->array() : nullptr) {
                        if (slot_i >= 0 && static_cast<size_t>(slot_i) < slots->values.size()) {
                            if (Struct* slot = slots->values[static_cast<size_t>(slot_i)].structure()) {
                                equip_class = static_cast<int>(std::lround(read_number(slot->find(item_class_name_), -1.0)));
                                equip_idx = std::max(0, static_cast<int>(std::lround(read_number(slot->find(item_index_name_), 0.0))));
                            }
                        }
                    }
                }
            }
        }
        // Sync semantic equipped item enum (drives lantern glow and fallback meshes).
        switch (equip_class) {
            case 5: vr_mut.equipped_item = VrEquippedItem::kBomb; break;
            case 6: vr_mut.equipped_item = VrEquippedItem::kBoomerang; break;
            case 7: vr_mut.equipped_item = VrEquippedItem::kBow; break;
            case 8: vr_mut.equipped_item = VrEquippedItem::kRod; break;
            case 19: vr_mut.equipped_item = VrEquippedItem::kHookshot; break;
            case 24: vr_mut.equipped_item = VrEquippedItem::kLantern; break;
            case 36: vr_mut.equipped_item = VrEquippedItem::kPotion; break;
            case 39: vr_mut.equipped_item = VrEquippedItem::kRod; break;
            default: vr_mut.equipped_item = VrEquippedItem::kDefault; break;
        }
        const int item_key = (equip_class >= 0 && equip_class != 41 && equip_class != 44) ? (equip_class * 256 + equip_idx) : -1;
        if (item_key != cached_item_key_) {
            cached_item_key_ = item_key;
            const char* obj_name = nullptr;
            switch (equip_class) {
                case 5: obj_name = "oItem_Bombs"; break;
                case 6: obj_name = "oItem_Boomerang"; break;
                case 7: obj_name = "oItem_Bow"; break;
                case 8: obj_name = "oItem_Cane"; break;
                case 9: obj_name = "oItem_Cape"; break;
                case 13: obj_name = "oItem_Food"; break;
                case 19: obj_name = "oItem_Hookshot"; break;
                case 24: obj_name = "oItem_Lamp"; break;
                case 30: obj_name = "oItem_Mirror"; break;
                case 35: obj_name = "oItem_Pop"; break;
                case 36: obj_name = "oItem_Potion"; break;
                case 37: obj_name = "oItem_Powder"; break;
                case 39: obj_name = "oItem_Rod"; break;
                case 43: obj_name = "oItem_Stopwatch"; break;
                case 48: obj_name = "oItem_Coupon"; break;
                default: break;
            }
            bool extracted = false;
            if (obj_name) {
                const int oid = find_object(world_.game, obj_name);
                if (oid >= 0 && static_cast<size_t>(oid) < world_.game.objects.size()) {
                    const int spr = world_.game.objects[static_cast<size_t>(oid)].sprite;
                    Pixels px;
                    if (spr >= 0 && drawing_.read_picture(spr, static_cast<double>(equip_idx), px) && px.width > 0 && px.height > 0) {
                        vr_mut.voxel_item.width = px.width;
                        vr_mut.voxel_item.height = px.height;
                        vr_mut.voxel_item.rgba = std::move(px.rgba);
                        vr_mut.voxel_item.version++;
                        extracted = true;
                    }
                }
            }
            if (!extracted) {
                vr_mut.voxel_item.width = 0;
                vr_mut.voxel_item.height = 0;
                vr_mut.voxel_item.rgba.clear();
                vr_mut.voxel_item.version++;
            }
        }
#if defined(BEYOND_VR_DEV_CHEATS)
        if (vr.comfort.cheat_infinite_hearts) {
            Struct* heart = items->values[17].structure();
            Struct* heart_max = items->values[18].structure();
            if (heart && heart_max) {
                const double cap = std::max(read_number(heart_max->find(amount_name_), 20.0), 3.0);
                heart->set(amount_name_, Value(cap));
            }
            const Value* assists_val = globals.find(assists_name_);
            if (Array* assists = assists_val ? assists_val->array() : nullptr) {
                if (!assists->values.empty()) assists->values[0] = Value(true);
            }
        }
        if (vr.comfort.cheat_infinite_items) {
            if (Struct* bombs = items->values[5].structure()) {
                if (const Value* bv = bombs->find(amount_name_)) {
                    if (Array* ba = bv->array(); ba && !ba->values.empty()) ba->values[0] = Value(99.0);
                }
            }
            if (Struct* arrows = items->values[1].structure()) {
                if (const Value* av = arrows->find(amount_name_)) {
                    if (Array* aa = av->array(); aa && !aa->values.empty()) aa->values[0] = Value(99.0);
                }
            }
            if (Struct* magic = items->values[26].structure()) {
                magic->set(amount_name_, Value(64.0));
            }
        }
        if (vr.comfort.cheat_max_rupees) {
            if (Struct* rupee = items->values[40].structure()) {
                rupee->set(amount_name_, Value(9999.0));
            }
        }
#endif
    }
}

// Nothing changes in front of somebody who can act: neither the quality nor the number of pixels, whatever has been found out about the computer. That waits
// until the rooms are in the dark, and comes then if its shaders are there. What the player chooses comes at once, and as long as those are missing the
// game stands still (Play::holds). In another window only the pixels change.
HdView::Step HdView::next_step(const Size& shown) {
    int own = std::clamp(static_cast<int>(global(wanted_quality_, 0)), 0, kQualities);
    if (VrState::get().active && own == 0) own = 4;  // Default to Quality::kBest for crisp anti-aliased Quest 3 VR
    const int window = steps_in(shown);
    const bool is_chosen = !on_ || own != own_, is_turned = window != std::exchange(window_scale_, window);
    sight_ = std::exchange(covered_, Workshop::Sight::kRooms);
    choice.be_careful(shaders_.are_slow());
    choice.begin(window, own);
    const bool vr_native = VrState::get().active;
    if (is_expecting_) {
        own_ = own;
        return {quality_, vr_native && is_full(quality_) ? window : choice.scale(quality_)};  // as the title has made it
    }
    const Quality best = choice.best();
    const Quality asked = is_chosen ? best : quality_;
    ask_around(asked);
    // No window in the forest from above. Once Behind Link is chosen, prepare the indoor variants too so entering the castle never waits again.
    if (rooms_.level().floor() == 0 && !goes_around_) shaders_.ask_for_forest(asked, false);
    else shaders_.ask_for(asked);
    const bool is_there = can_draw(best);
    if (is_there) own_ = own;
    if (!on_ || (is_there && (is_chosen || is_black()))) return {best, vr_native && is_full(best) ? window : choice.scale()};
    return {quality_, is_turned || is_black() ? (vr_native && is_full(quality_) ? window : choice.scale(quality_)) : scale_};
}

// What the eye behind the player needs besides is there before it flies, from the moment on in which somebody chooses it in the options.
void HdView::ask_around(Quality quality) {
    goes_around_ = (VrState::get().active || global(third_, 0) > 0.5 || global(wanted_eye_, 0) > 0.5) && follows();
    if (goes_around_) shaders_.see_around(horizon_.shaders(quality));
    else if (rooms_.floor() == 12 || rooms_.floor() == 13) shaders_.see_around();
}

// A test does not wait for anything.
bool HdView::can_draw(Quality quality) const { return !choice.on() || shaders_.ready(quality); }

const char* HdView::name_of(Quality quality) { return kQualityNames[static_cast<int>(quality)]; }

int HdView::wanted_quality() const {
    return global(wanted_, 0) < 0.5 ? -1 : std::clamp(static_cast<int>(global(wanted_quality_, 0)), 0, kQualities);
}

std::string HdView::looks() const {
    const int own = wanted_quality();
    if (own < 0) return "flat view";
    return own ? kQualityNames[own - 1] : std::string(kQualityNames[static_cast<int>(choice.best())]) + ", automatic";
}

std::string HdView::report() const {
    if (fitting_.scene.width == 0) return "the HD-2D view: no picture yet";
    const int own = static_cast<int>(global(wanted_quality_, 0));
    char text[160];
    std::snprintf(text, sizeof text, "the HD-2D view: %s quality, %s, %d x %d pixels shown as %d x %d, measured %.1f milliseconds for a picture",
                  kQualityNames[static_cast<int>(quality_)], own ? "as the player wants" : choice.on() ? "chosen by itself" : "as in every test",
                  fitting_.scene.width, fitting_.scene.height, fitting_.finished.width, fitting_.finished.height, choice.seconds() * 1000);
    return text + std::string(". ") + workshop_.report() + ". " + std::to_string(remembered_.count()) + " marks lie on its floors";
}

void HdView::go_with(const HdView& first) {
    choice.follow(first.choice);
    keep_still(first.keeps_still_);
    time_ = first.time_ - (on_ ? passed_since(last_, staging_.now()) : 1);  // as pass_time() goes on from there
    workshop_.go_with(first.workshop_, first.workshop_.last_portion());
    if (!rooms_.pictures().empty()) return;
    rooms_.learn(first.rooms_);
    remembered_.learn(first.remembered_);
}

void HdView::get_ready(const HdView& first, const Size& shown) {
    const bool is_wanted = first.on_ && ready() && world_.first(things_.camera()) && static_cast<int>(global(room_, -1)) != -1;
    const bool is_open = on_ || is_expecting_;
    if (!is_wanted || !world_.cameras.find(world_.room.views[kView].camera) || (is_open && quality_ != first.quality_)) {
        if (is_open) close();
        on_ = false;
        return;
    }
    pass_time();
    fitting_ = fit_to(shown, first.quality_, on_ ? scale_ : choice.scale(first.quality_));
    open_canvases(first.quality_, look_around(beside(shown)));
    fit_scene(shown);
    // Each of these is enough for one picture.
    if (!is_open) {
        is_expecting_ = true;
        learnt_ = 0;
        return;
    }
    if (is_expecting_ && learnt_ == 0) {
        scene_.learn(first.scene_);
        learnt_ = 1;
        return;
    }
    const TiltedCamera::Point at = place_of_camera();
    scene_.camera.look_at(at.x, at.y);
    scene_.atlas.look_at(at.x, at.y);
    lighting_.look_at_sky(time_, passed_);
    scene_.draw_plants_for(lighting_.rains());
    rooms_.slide(door_slide().moves());
    workshop_.begin(at.x, at.y, Workshop::Sight::kElsewhere, lighting_, passed_);
    workshop_.work(laid_out(), Workshop::Sight::kElsewhere);
    find_feet();
    remembered_.step({}, feet_, first.effects_.passed());  // It has heard what there is.
    remembered_.lay(scene_.structure(), scene_.soot());
    open_forest(rooms_.level().floor());
    if (workshop_.is_done()) forest_.prepare(true);
}

bool HdView::take_size(Size& scene) {
    scene = fitting_.scene;
    if (scene == told_) return false;
    told_ = scene;
    return true;
}

// How large the game shows the room. It says so from its second picture on, and once more in the first one of a window that has another size.
Size HdView::shown_size() const {
    const VrState& vr = VrState::get();
    if (vr.active && vr.eyes[0].width > 0 && vr.eyes[0].height > 0) {
        return {vr.eyes[0].width, vr.eyes[0].height};
    }
    if (travel_) return travel_->kept;
    Instance* const renderer = world_.first(things_.renderer());
    const auto told = [&](Name name) { return read_whole(renderer ? renderer->find(name) : nullptr, 0); };
    if (is_told() && told(shown_width_) > 0 && told(shown_height_) > 0) return {told(shown_width_), told(shown_height_)};
    if (expected_.shown.height > 0 && expected_.window == Size{picture_.whole().width, picture_.whole().height}) return expected_.shown;
    const int height = std::min(picture_.window_height(), picture_.window_width() * 3 / 4);
    return {static_cast<int>(std::lround(height * 4 / 3.0)), height};
}

// The game brings the finished picture to the window through two surfaces of a fixed size, which get as many pixels as that has.
void HdView::set_detail(Graphics::Detail detail) {
    detail_ = detail;
    fit(picture_.application_surface());
    Instance* const renderer = world_.first(things_.renderer());
    fit(read_whole(renderer ? renderer->find(frame_) : nullptr, 0));
}

void HdView::fit(int surface) {
    graphics_.set_fleeting(surface);
#if !defined(__3DS__)
    graphics_.set_detail(surface, detail_);  // the 3DS already chose the native flat size when making it
#endif
    graphics_.set_bright(surface, graphics_.is_bright(picture_.application_surface()));
}

// So much time has gone by since the last picture.
void HdView::pass_time() {
    passed_ = on_ ? passed_since(last_, staging_.now()) : 1;
    last_ = staging_.now();
    time_ += passed_;
}

// Another shape of the window only needs other canvases. What is painted for the rooms stays, so that nobody has to wait for it.
void HdView::open_canvases(Quality quality, bool is_other_shape) {
    if ((!on_ && !is_expecting_) || quality != quality_) {
        open(quality);
    } else if (is_other_shape) {
        scene_.fit_flat();
        scene_.lay_anew();
        lens_.fit(static_cast<int>(std::lround(scene_.camera.width())), static_cast<int>(std::lround(scene_.camera.height())));
    }
    if (shaders_.has_other_light() && can_draw(quality_)) shaders_.choose(quality_);
    chosen_ = shaders_.chosen();
}

// The canvases for this, in place of others.
void HdView::open(Quality quality) {
    scene_.close();
    lens_.close();
    jumped_ = true;
    quality_ = quality;
    shaders_.choose(quality_);
    rooms_.use(fineness());
    scene_.open(quality_);
    scene_.lay_anew();
    workshop_.clear();
    workshop_.measure(choice.on());
    effects_.open(quality_, shaders_.noise());
    remembered_.open(quality_);
    broken_.open(is_full(quality_));
    open_lens();
}

void HdView::open_lens() {
    // Behind him glow and halos are larger, so in the lighter qualities they are as soft on fewer pixels.
    const TiltedCamera& camera = scene_.camera;
    const VrState& vr = VrState::get();
    const int vr_div = vr.comfort.graphics_preset >= 1 ? 2 : 3;
    if (from_behind_) lens_.open(static_cast<int>(std::lround(Scene::kHeight * aspect_)), Scene::kHeight, vr.active ? vr_div : (is_full(quality_) ? 2 : 3));
    else lens_.open(static_cast<int>(std::lround(camera.width())), static_cast<int>(std::lround(camera.height())));
    last_vr_preset_ = vr.comfort.graphics_preset;
}

// The guest changes games without a picture of the title between them.
void HdView::leave_game() {
    remembered_.clear();
    broken_.clear();
    told_in_.reset();
    close();
    on_ = false;
}

void HdView::close() {
    drop_old_view();
    AllAround::set(false);
    from_behind_ = false;
    if (scene_.camera.is_around()) scene_.camera = game_view_;
    is_expecting_ = false;
    rooms_.clear();
    workshop_.clear();
    lighting_.clear();
    staging_.clear();
    effects_.clear();
    tossing_.clear();
    rocking_.clear();
    leaps_.clear();
    between_.clear();
    signs_.clear();
    stairwell_.close();
    scene_.close();
    lens_.close();
    horizon_.close();
    window_.close();
    forest_.close();
}

bool HdView::expect(const KeptFloor& kept, const RoomModels& rooms, const Scene& scene, const Size& shown, int left, int top) {
    const Quality quality = shaders_.quality();  // that of the title, which has the same shaders
    if (on_ || !ready() || !can_draw(quality)) return false;
    const bool is_wanted = global(wanted_, 0) > 0.5;
    if (is_expecting_ && (!is_wanted || quality_ != quality)) close();
    if (!is_wanted) return false;
    const Picture::Whole& whole = picture_.whole();
    expected_ = {{whole.width, whole.height}, left < 0 ? -1 : whole.left + left, whole.top + top, shown};
    // Each of these is enough for one picture on a slow device.
    if (!is_expecting_) {
        fitting_ = fit_to(shown, quality, choice.scale(quality));
        look_around(beside(shown));
        open_canvases(quality, false);  // Remember these shaders before Split can take them up on the very first picture.
        is_expecting_ = true;
        learnt_ = 0;
        return true;
    }
    if (learnt_ < 2) {
        if (learnt_++ == 0) rooms_.learn(rooms);
        else scene_.learn(scene);
        return true;
    }
    fitting_ = fit_to(shown, quality_, choice.scale(quality_));
    fit_scene(shown);
    const bool goes_on = world_.first(things_.camera()) && read_whole(rooms_.level().global(room_), -1) >= 0 && rooms_.level().floor() > 0;
    if (goes_on ? rooms_.expect_here() : rooms_.expect(world_, kept)) return true;
    // On Continue the flight still uses the title's programs. The inside of the walls can wait for the dark at its end.
    if (goes_on && choice.on() && shaders_.for_title()) return false;
    if ((goes_on && scene_.shades().prepare(lighting_)) || scene_.prepare(scene_.size())) return true;
    open_forest(goes_on ? rooms_.level().floor() : 0);
    return forest_.prepare(true);
}

// --- While the game draws its layers ---------------------------------------------------------------------------------

bool HdView::begin_view() {
    if (world_.room.current_view == 0) begin_picture();
    if (!on_ || world_.room.current_view != kView) return false;
    const Camera* const camera = world_.cameras.find(world_.room.views[kView].camera);
    const RoomModel* const here = rooms_.current();
    constexpr double kJump = 64;
    left_ = camera->x;
    top_ = camera->y;
    const TiltedCamera::Point at = place_of_camera();
    const TiltedCamera before = scene_.camera;
    if (before.is_around()) scene_.camera = game_view_;
    const double x = at.x, y = at.y;
    jumped_ = jumped_ || std::fabs(x - place_x_) + std::fabs(y - place_y_) > kJump;
    place_x_ = x;
    place_y_ = y;
    if (jumped_) {
        lighting_.clear();
        effects_.clear();
        draughts_.clear();
        scene_.hung().clear();
        tossing_.clear();
        rocking_.clear();
        leaps_.clear();
        between_.clear();
        signs_.clear();
    }
    find_heroes();
    const Instance* const link = from_behind_ ? world_.first(things_.link()) : nullptr;
    if (link) scene_.begin_around(rooms_.seen(), rooms_.laid_around(Atlas::around(is_full(quality_))), x, y, link->x, link->y, passed_);
    else scene_.begin(x, y, passed_);
    const RoomSlide slide = rooms_.slides() ? door_slide() : RoomSlide{};
    const double gone = slide.across != 0 ? slide.part(x, y) : 0;
    scene_.atlas.trim_sides = quality_ == Quality::kLight && !slide.fades && gone > 0 && gone < 1 && scene_.camera.sides() == TiltedCamera::Sides();
    if (link) look_ahead(*link, before);
    // The view begins at the upper edge of a wall. The more of a room's end is open, the less it is lifted there.
    if (here && fixed_rooms() && !here->place.is_outdoors) {
        scene_.camera.aim(RoomModels::rim(*here));
    } else {
        const double closed = here ? std::clamp(RoomModels::closed(*here, x) * 2 - 0.5, 0.0, 1.0) : 0;
        const double rim = here ? closed * std::clamp(1 - (y - here->top - 16) / 48, 0.0, 1.0) : 0;
        scene_.camera.aim(mix(scene_.camera.rim(), rim, jumped_ ? 1 : eased(0.15, passed_)));
    }
    staging_.shows_around = goes_on();
    staging_.lets_haze = is_full(quality_);
    staging_.lean = from_behind_ && before.is_around() ? SolidThings::leaning(before) : Staging::kLean;
    staging_.update(jumped_, lighting_.lamps(), scene_.flames_on_walls());
    // Start in the hall below, one row at a time, so that the clouds are there at the first sight of the roof.
    if (rooms_.floor() == 12 || rooms_.floor() == 13) horizon_.clouds().prepare(graphics_);
    scene_.prepare_roof(staging_.to_roof() >= 0, from_behind_);
    const Stage& stage = staging_.stage();
    scene_.draw_plants_for(lighting_.rains());
    game_view_ = scene_.camera;
    sides_.begin(jumped_);
    if (from_behind_) look_from_behind();
    else scene_.near_ground().let_go(rooms_);
    workshop_.share(can_glide());
    workshop_.work(laid_out(), stage.hides_rooms() ? Workshop::Sight::kNothing : sight_);
    remembered_.lay(scene_.structure(), scene_.soot());
    if (goes_around_ && workshop_.is_done() && !shaders_.are_missing()) horizon_.prepare(rooms_);
    shows_water_ = !stage.hides_rooms() && !scene_.water.is_dry();
    if (!shows_water_ && !world_.party.on()) shaders_.lay_beds();
    scene_.camera.come_near({}, 1);
    TiltedCamera::Point around = scene_.camera.project(stage.spot.at.x, stage.spot.at.y, stage.spot.at.z);
    around.y += (scene_.camera.height() - scene_.camera.sides().bottom - around.y) * stage.low;
    if (!from_behind_) scene_.camera.come_near(around, is_coarse() ? 1 : stage.near);  // where every pixel of a figure is one of the scene none can become a little larger
    if (!from_behind_ && stage.close.part > 0) go_close(stage.close);
    effects_.begin(last_, scene_.camera);
    for (int i = 0; i < 4; i++) floors_[i] = world_.layers.find(kFloorLayers[i]);
    if (Instance* const pond = world_.first(pond_)) {
        const double wide = read_number(pond->find(width_), 0), high = read_number(pond->find(height_), 0);
        const Rectangle place{static_cast<float>(pond->x), static_cast<float>(pond->y), static_cast<float>(pond->x + wide), static_cast<float>(pond->y + high)};
        scene_.water.add_pond(pond->depth <= kBetweenFloors, place, read_whole(pond->find(palette_), 0) ? Liquid::kGreen : Liquid::kBlue);
    }
    floor_ = Atlas::kLower;
    sky_ = false;
    stands_.clear();
    falls_.clear();
    over_.clear();
    return true;
}

bool HdView::wants_rooms() const {
    return ready() && global(wanted_, 0) > 0.5 && world_.first(things_.camera()) && static_cast<int>(global(room_, -1)) != -1;
}

void HdView::begin_picture() {
    const bool on = wants_rooms();
    pass_time();
    if (on_ && !on) {
        if (global(wanted_, 0) > 0.5) remembered_.clear(), broken_.clear();  // The adventure is over for now, and nobody has only chosen the other view.
        close();
    }
    if (!on) {
        on_ = false;
        told_in_.reset();
        set_detail({});
        if (ready() && global(wanted_, 0) > 0.5) ask_around(choice.best());  // The title waits for those, too, and no flight from there has to.
        return;
    }
    sync_vr_globals();
    const Size whole = shown_size();
    const Step step = next_step(whole);
    const bool from_behind = (VrState::get().active || global(third_, 0) > 0.5) && follows() && world_.first(things_.link()) && (from_behind_ || !on_ || can_draw(quality_));
    // Let the room take its usual first step back before extending it to the sides. Even one
    // extra step of a wider sky moves the rain and changes all the drops that follow.
    if (from_behind) behind_size_ = whole;
    const bool returning = from_behind_ && !from_behind && on_ && flown_ < 1 && !jumped_ && !shows_kinds_ && !is_hidden_;
    const Size shown = from_behind ? not_too_long(whole) : returning ? behind_size_ : whole;
    const double aspect = std::exchange(aspect_, static_cast<double>(shown.width) / std::max(shown.height, 1));
    if (!on_ && !can_draw(step.quality)) {
        if (VrState::get().active) VrState::get().loading_world = true;
        return;  // the flat picture stays a little longer (masked behind VR splash on Quest)
    }
    if (VrState::get().active && !from_behind) VrState::get().loading_world = true;
    // Another eye comes at once: all that is painted stays, and the scene only makes other flat pictures (Scene::fit_flat).
    const bool turns_over = from_behind != from_behind_;
    if (turns_over) {
        const double part = from_behind ? global(third_flight_, 1) : flown_;
        drop_old_view();
        if (on_ && part < 1 && !jumped_ && !shows_kinds_ && !is_hidden_) keep_old_view();
    }
    from_behind_ = from_behind;
    if (!from_behind_ && scene_.camera.is_around()) scene_.camera = game_view_;
    fitting_ = fit_to(shown, step.quality, step.scale);
    const TiltedCamera::Sides more = beside(whole);
    keep_sides_ = returning && old_view_ && more != TiltedCamera::Sides();
    open_canvases(step.quality, look_around(keep_sides_ ? TiltedCamera::Sides() : more) && !turns_over);
    is_hidden_ = is_expecting_ && expected_.shown.height > 0;  // One that got ready beside another is seen at once.
    is_expecting_ = false;
    scale_ = step.scale;
    fitting_ = fit_to(shown, quality_, scale_, from_behind_, is_fine_);
    if (from_behind_ && std::max(fitting_.scene.width, fitting_.scene.height) > graphics_.largest_texture()) fitting_.scene = fitting_.finished;
    const VrState& vr_pic = VrState::get();
    if (vr_pic.active && from_behind_) {
        const int vr_max_scene = vr_pic.comfort.graphics_preset >= 2 ? 2304
                               : vr_pic.comfort.graphics_preset == 1 ? 2048
                                                                     : 1792;
        if (fitting_.scene.width > vr_max_scene || fitting_.scene.height > vr_max_scene) {
            const double s = static_cast<double>(vr_max_scene) / static_cast<double>(std::max(fitting_.scene.width, fitting_.scene.height));
            fitting_.scene.width = std::max(1, static_cast<int>(std::lround(fitting_.scene.width * s)));
            fitting_.scene.height = std::max(1, static_cast<int>(std::lround(fitting_.scene.height * s)));
        }
    }
    AllAround::set(from_behind_);
    shaders_.go_around(from_behind_);
    // The pictures of plants for the lighter qualities show them from the south, so for this eye they have every leaf there, too.
    rooms_.use(fineness());
    if (turns_over) follower_.begin();
    if (turns_over || (from_behind_ && std::fabs(aspect - aspect_) > 0.01) || (vr_pic.active && vr_pic.comfort.graphics_preset != last_vr_preset_)) {
        lens_.close();
        open_lens();
    }
    if (from_behind_) {
        scene_.set_size(fitting_.scene, true);
        window_.close();
        forest_.close();
    } else {
        fit_scene(shown);
        open_forest(rooms_.level().floor());
        while (forest_.prepare() && !choice.on()) continue;
    }
    on_ = true;
    set_detail({static_cast<float>(fitting_.finished.width) / (Scene::kWidth * kOwnScale),
                static_cast<float>(fitting_.finished.height) / (Scene::kHeight * kOwnScale)});
    things_.begin(passed_);
    things_.hold_off(global(third_off_, 0));
    if (world_.cameras.find(world_.room.views[kView].camera)) {
        const TiltedCamera::Point at = place_of_camera();
        rooms_.slide(door_slide().moves());
        workshop_.begin(at.x, at.y, staging_.stage().hides_rooms() ? Workshop::Sight::kNothing : Workshop::Sight::kRooms, lighting_, passed_);  // as in the last one
    }
}

// A light only floats beside its friend.
void HdView::find_heroes() {
    heroes_ = {};
    world_.party.each_shown([&](int hero) {
        const Instance* const link = world_.first(things_.link());
        if (link && !world_.party.is_light(hero)) heroes_.add(hero, link->x, link->y);
    });
    lighting_.heroes = heroes_;
}

// The corner of the game's picture in the rooms. This is the one place that says where the eye is.
TiltedCamera::Point HdView::place_of_camera() const {
    const Camera* const camera = world_.cameras.find(world_.room.views[kView].camera);
    const TiltedCamera::Point more = ahead();
    return {camera->x + more.x, camera->y + more.y, 1};
}

void HdView::before(const Layer& layer) {
    if (floor_ == Atlas::kPlaces) return;
    for (int floor = Atlas::kUpper; floor <= Atlas::kRoof; floor++) {
        if (&layer == floors_[floor - 1]) floor_ = floor;
    }
    scene_.begin_flat(static_cast<Atlas::Place>(floor_));
}

void HdView::after(const Layer& layer) {
    if (floor_ == Atlas::kPlaces) return;
    scene_.end_flat();
    if (&layer != floors_[3]) return;
    // Everything above the ceiling waits until the scene is on the screen.
    floor_ = Atlas::kPlaces;
    graphics_.set_blend_mode(0);
    graphics_.begin_recording();
}

bool HdView::take(Layer& layer, const Element& element) {
    if (element.kind == Element::kTileMap && floor_ < Atlas::kPlaces) return take_tiles(layer, *element.tile_map);
    return element.kind == Element::kInstance && take_instance(layer, element);
}

bool HdView::take_tiles(const Layer& layer, TileMapThing& tiles) {
    const int map = rooms_.number_of(tiles);
    const float x = layer.x + tiles.x, y = layer.y + tiles.y;
    if (map < 0) {
        // The edges of pits, which are in no other map. This view has lava that ends at the walls by itself.
        if (!rooms_.has_lava()) return false;
        constexpr TileChoice kNoLava = {nullptr, [](const void*, int, int, uint32_t tile) { return Sheet::is_lava_edge(tile) ? 0u : tile; }, 0};
        scene_.tile_light().draw(tiles.map, x, y, picture_.time(), kNoLava);
        return true;
    }
    return Laying{graphics_, scene_, rooms_, picture_.time()}.lay(map, tiles.map, x, y, static_cast<Atlas::Place>(floor_));
}

// What a thing draws is kept until everything in the picture is known.
bool HdView::take_instance(Layer& layer, const Element& element) {
    if (inside_) return false;
    Instance& instance = *element.instance;
    const ThingType& type = things_.type_of(instance);
    if (type.kind == ThingType::kSorter) {
        // It runs the Draw events of other things, which come here one by one, and draws nothing itself.
        picture_.draw_element(layer, element);
        return true;
    }
    const DrawnFor moment(world_.party, instance);  // of whoever wears it, holds it or lights it
    if (instance.object == things_.intro()) {
        // It lays the night and the lightning over the whole picture. This view has its own light for both.
        record(layer, element);
        draw_curtain(instance);
        return true;
    }
    if (type.kind == ThingType::kHidden || type.kind == ThingType::kFall || things_.is_out_of_sight(instance, layer)) {
        record(layer, element);
        if (type.kind == ThingType::kFall) falls_.push_back(things_.fall_of(instance));
        return true;
    }
    const float stays = type.flies && window_.is_there() ? staying(instance, type) : 1;
    const bool is_elsewhere = stays == 1 && rooms_.is_elsewhere(instance.x, instance.y);
    const Layer* const own = world_.layers.find(instance.lies_on);
    Stand stand;
    if (!own || !things_.find_stand(instance, *own, stand)) {
        if (is_elsewhere) {
            const Graphics::Recording drawing = record(layer, element);
            if (is_on_stage(drawing)) graphics_.draw_recording(drawing, {});
            else graphics_.draw_elsewhere(drawing);
            return true;
        }
        for (const Rectangle& part : things_.sunk_parts(instance)) {
            scene_.water.add_plate(floor_ == Atlas::kUpper, part);
            // The stones below must not show through.
            if (floor_ < Atlas::kPlaces) scene_.leave(static_cast<Atlas::Place>(floor_), part, rooms_.is_ground(part, floor_ == Atlas::kLower) ? GroundStyle::kSunk : GroundStyle::kNothing);
        }
        // A floor that moves lies on the stones of the room. They must not show through, or nobody sees that it moves, and where to.
        if (type.kind == ThingType::kPainted && floor_ < Atlas::kPlaces) {
            const Atlas::Place place = static_cast<Atlas::Place>(floor_);
            FloorPiece piece;
            const bool is_piece = things_.find_piece(instance, piece);
            if (is_piece) broken_.keep_off(piece.part);
            if ((place == Atlas::kLower || place == Atlas::kUpper) && is_piece) {
                // A visible warp on water tiles stays open in the water so its gold diamond and dark rim stay legible.
                if (piece.kind == GroundStyle::kWarp && instance.visible && instance.active && instance.image_alpha > 0 && rooms_.has_liquid(piece.part, place == Atlas::kLower)) {
                    scene_.water.add_plate(place == Atlas::kUpper, piece.part);
                }
                if (rooms_.is_ground(piece.part, place == Atlas::kLower)) {
                    lay_piece(layer, element, piece);
                    return true;
                }
            }
            const Things::Size size = things_.size_of(instance);
            const float left = static_cast<float>(instance.x - size.left), top = static_cast<float>(instance.y - size.top);
            scene_.leave(place, {left, top, left + static_cast<float>(size.width), top + static_cast<float>(size.height)});
        }
        return !effects_.see_at_rest(instance);
    }
    const int under = join(stand);
    if (type.hero || type.held || stand.borne) stand.hero = static_cast<int8_t>(world_.party.now());
    if (!type.hero && !stand.borne) stand.there = stays * rooms_.shown_at(stand.middle, stand.spot.y).there;
    Stand guest;
    guest_ = things_.find_guest(instance, stand, guest);
    cutting_ = things_.cut_at_switch(instance);
    // He turns himself in his own event, with all that he holds. 3D modeled solid forms (`stand.form`) keep their own meshes, while standing billboard actors (villagers, enemies) remap their directional sprites via Sides.
    const Instance* const holder = type.held ? world_.first(things_.link()) : &instance;
    quarter_ = from_behind_ && !type.hero && type.kind == ThingType::kStanding && !stand.form && holder ? quarter_of(holder->id, holder->x, holder->y) : 0;
    const auto draw = [&] {
        type_ = &type;
        const Graphics::Recording last = record(layer, element);
        type_ = nullptr;
        pieces_.push_back({last, Things::kItself});
    };
    draw();
    if (is_elsewhere && std::none_of(pieces_.begin(), pieces_.end(), [&](const Drawn& drawn) { return is_on_stage(drawn.drawing); })) {
        for (const Drawn& drawn : pieces_) graphics_.draw_elsewhere(drawn.drawing);
        pieces_.clear();
        guest_ = -1;
        return true;
    }
    if (type.hero && mark_.half <= 0 && pieces_.size() == 1 && pieces_[0].drawing.count == 0 && things_.unhide(instance)) {
        pieces_.clear();
        draw();
        things_.hide(instance);
        stand.blinks = true;
    }
    const bool is_sky = type.kind == ThingType::kSky;
    sky_ = sky_ || is_sky;
    const Things::Size size = things_.size_of(instance);
    const bool is_below = size.height > 0 && instance.y - size.top > scene_.camera.floor() + 2;
    constexpr float kFaint = 0.5f;  // It has no light around it any more.
    const bool wanted = stays < kFaint || effects_.see(instance, stand);
    const bool on_stair = type.hero && stair() != 0;
    if (wanted && (on_stair || from_behind_ || stand.inside <= Stand::kGone) && (!is_below || from_behind_) && !is_sky) {
        stand.mark = mark_;
        if (ripple_.sprite >= 0) things_.set_wading(ripple_.sprite, ripple_.y, stand);
        for (const Drawn& drawn : pieces_) {
            // Who hides draws nothing, and must not be given away by a shadow. The game's own shadow may be there before its owner is.
            if (drawn.drawing.count == 0 && (mark_.half <= 0 || guest_ >= 0 || pieces_.size() > 1)) continue;
            Stand& whose = drawn.piece == Things::kGuest ? guest : stand;
            whose.drawing = drawn.drawing;
            whose.over = under + static_cast<int>(&drawn - pieces_.data());
            if (drawn.piece == Things::kItself) things_.add(instance, stand, stands_);
            else if (drawn.piece == Things::kLink) things_.add_link(stand, drawn.sprite, drawn.x, drawn.y, drawn.below, stands_);
            else if (drawn.piece == Things::kPart) things_.add_part(instance, stand, drawn.sprite, drawn.x, drawn.y, stands_);
            else if (drawn.piece == Things::kGuest) stands_.push_back(guest);
            else things_.add_gear(stand, drawn.piece, stands_);
        }
    }
    pieces_.clear();
    guest_ = -1;
    quarter_ = 0;
    return true;
}

// Whether somebody whose place is in another room (RoomModels::is_elsewhere) shows himself here all the same, by the foot of what he draws. The player's
// death and messages have no place of their own, and lie at 0, 0. Whoever runs around on the screen of a machine has one there, and only draws on that.
bool HdView::is_on_stage(const Graphics::Recording& drawing) const {
    const Rectangle part = graphics_.extent_of(drawing).part;
    return part.right > part.left && !rooms_.is_elsewhere((part.left + part.right) / 2, part.bottom);
}

// Two things at the same place are one picture, like a cart and what it carries. They keep the game's order. Answers how many pictures are there already.
int HdView::join(Stand& stand) const {
    const auto is_part = [&](const Stand& other) {
        return other.x == stand.x && other.y == stand.y && other.level == stand.level && other.type->kind == ThingType::kStanding && !other.raised;
    };
    if (stand.type->kind != ThingType::kStanding || stand.raised) return 0;
    const auto found = std::find_if(stands_.begin(), stands_.end(), is_part);
    if (found != stands_.end()) stand.spot = found->spot;
    return static_cast<int>(std::count_if(found, stands_.end(), is_part));
}

// The game draws a dark spot under many things and a ring around who wades. This view has better shadows and better water.
bool HdView::leave_out(int sprite, double x, double y) {
    double half = 0;
    if (things_.is_shadow(sprite, half)) {
        if (guest_ < 0) mark_ = {half, x, y};
        return true;
    }
    if (things_.is_ripple(sprite)) {
        ripple_ = {sprite, y};
        return true;
    }
    if (effects_.hides(sprite)) return true;
    if (!type_) return false;
    if (type_->strung || type_->hovers) turn_to(Things::kLink, sprite, x, y);
    else if (things_.is_part(*type_, sprite)) turn_to(Things::kPart, sprite, x, y);
    else turn_to(guest_ >= 0 && sprite == guest_ ? Things::kGuest : things_.gear_of(*type_, sprite));
    return draw_cutting() && sprite == guest_;
}

// With the shader that the game has set for its own picture. False if there is none, or none any more.
bool HdView::draw_cutting() {
    const Things::Cutting one = cutting_;
    cutting_ = {};
    if (one.sprite < 0) return false;
    if (one.wide == 0) drawing_.sprite(one.sprite, one.picture, one.x, one.y);
    else drawing_.sprite_part(one.sprite, one.picture, one.left, one.top, one.wide, one.tall, one.x, one.y);
    return true;
}

// Who plays at an arcade is drawn by the machine, and stands in front of it here. So does the player's shield in front of him, and every
// link of a chain and every part with a body of its own where it is.
void HdView::turn_to(Things::Piece piece, int sprite, double x, double y) {
    if (piece == piece_.piece && piece != Things::kLink && piece != Things::kPart) return;
    end_piece();
    piece_ = {{}, piece, sprite, x, y, mark_.y};
}

void HdView::end_piece() {
    piece_.drawing = graphics_.end_recording();
    pieces_.push_back(piece_);
    graphics_.begin_recording();
}

// Above the ceiling everything is being recorded already. That goes on in a new piece afterwards.
Graphics::Recording HdView::record(Layer& layer, const Element& element) {
    inside_ = true;
    mark_ = {};
    ripple_ = {};
    drawing_.filter = {[](void* self, int sprite, double x, double y) { return static_cast<HdView*>(self)->leave_out(sprite, x, y); }, this, nullptr};
    if (quarter_) {
        drawing_.filter.instead = [](void* self, int sprite) {
            HdView& view = *static_cast<HdView*>(self);
            return view.sides_.seen(sprite, view.quarter_);
        };
    }
    if (floor_ == Atlas::kPlaces) over_.push_back(graphics_.end_recording());
    graphics_.begin_recording();
    picture_.draw_element(layer, element);
    turn_to(Things::kItself);
    const Graphics::Recording drawing = graphics_.end_recording();
    drawing_.filter = {};
    if (floor_ == Atlas::kPlaces) graphics_.begin_recording();
    inside_ = false;
    return drawing;
}

// A piece of the floor is drawn where the game draws its own, in the middle of that. So what darkens the game's in a dark room darkens ours too.
void HdView::lay_piece(Layer& layer, const Element& element, const FloorPiece& piece) {
    struct Laid {
        HdView& view;
        const FloorPiece& piece;
    } laid{*this, piece};
    inside_ = true;
    drawing_.filter = {[](void* self, int, double, double) {
        const Laid& one = *static_cast<Laid*>(self);
        one.view.scene_.lay(static_cast<Atlas::Place>(one.view.floor_), one.piece);
        return true;
    }, &laid};
    picture_.draw_element(layer, element);
    drawing_.filter = {};
    inside_ = false;
}

// The black from which the first picture in the rain appears.
void HdView::draw_curtain(Instance& intro) {
    if (floor_ == Atlas::kPlaces) darken(std::clamp(read_number(intro.find(curtain_), 0), 0.0, 1.0));
}

void HdView::darken(double much) {
    if (much <= 0) return;
    const Graphics::Plain plain = graphics_.plain();
    put_part(graphics_, plain.texture, own_picture(), {plain.u, plain.v, plain.u, plain.v}, static_cast<uint32_t>(std::lround(much * 255)) << 24);
}

// The place of the finished picture in the game's room
Rectangle HdView::own_picture() const {
    const float left = static_cast<float>(left_), top = static_cast<float>(top_);
    return {left, top, left + Scene::kWidth, top + Scene::kHeight};
}

// --- The picture -----------------------------------------------------------------------------------------------------

void HdView::end() {
    if (floor_ == Atlas::kPlaces) over_.push_back(graphics_.end_recording());
    covers_.clear();
    if (window_.is_there()) {
        for (const Graphics::Recording& drawing : over_) graphics_.add_covers(drawing, own_picture(), covers_);
    }
    raise_finds(stands_, scene_.camera);
    hen_.sit(drawing_, rooms_, things_, world_.first(things_.link()), effects_.passed(), stands_);
    pool_.follow(world_, passed_, stands_);
    ice_.follow(world_, drawing_);
    if (part_.glides || from_behind_) Between::number(stands_);  // Thinning, too, tells them apart by that
    if (from_behind_) show_side();
    tossing_.move(stands_, scene_.camera, effects_.passed());
    leaps_.follow(stands_, effects_.passed());
    std::stable_sort(stands_.begin(), stands_.end(), [](const Stand& a, const Stand& b) {
        return a.level != b.level ? a.level < b.level : a.spot.order < b.spot.order;
    });
    effects_.end(stands_, heroes_, time_);
    remember();
    lighting_.guests = effects_.lamps();
    {
        const VrState& vr_lamp = VrState::get();
        if (vr_lamp.active && vr_lamp.mode == VrCameraMode::kFirstPerson && rooms_.current()) {
            if (const Instance* const link = world_.first(things_.link())) {
                const Lighting::Room& cur_room = lighting_.room_at(link->x, link->y);
                const bool holding_lantern = (vr_lamp.equipped_item == VrEquippedItem::kLantern);
                const bool dark_indoor = cur_room.closed && (cur_room.dark || cur_room.open < 0.35f);
                const bool dark_outdoor = !cur_room.closed && (cur_room.dark || cur_room.dusk > 0.25f);
                const bool emit_lantern = (cur_room.closed && holding_lantern) || dark_indoor || (dark_outdoor && holding_lantern);
                if (emit_lantern) {
                    const float flicker = 0.94f + 0.06f * std::sin(static_cast<float>(time_) * 0.21f) * std::cos(static_cast<float>(time_) * 0.37f);
                    const float gain = (holding_lantern ? 0.68f : 0.50f) * flicker;
                    const float floor_z = static_cast<float>(rooms_.is_low(link->x, link->y) ? kLowerFloor : 0.0);
                    Lamp lantern{};
                    lantern.x = static_cast<float>(link->x);
                    lantern.y = static_cast<float>(link->y);
                    lantern.z = floor_z + 13.0f;
                    lantern.reach = holding_lantern ? 108.0f : 84.0f;
                    lantern.colour = {0.96f * gain, 0.64f * gain, 0.30f * gain};
                    lantern.halo = holding_lantern ? 0.04f : 0.02f;
                    lantern.flame = false;  // Keep flame=false so ambient dungeon moths (Wings) do not swarm Link
                    lantern.worn = 0;       // Owned by player 0 so Link never casts a dark shadow wedge on himself
                    lantern.burns = 1.0f;
                    lighting_.guests.push_back({-201, lantern, holding_lantern ? 0.62f : 0.48f, 0.0f});
                }
            }
        }
    }
    lighting_.see_over(game_view_.rim());
    lighting_.turn_to(from_behind_ ? scene_.camera.turn() : 0);
    lighting_.update(place_x_, place_y_, time_, staging_.stage(), passed_);
    if (VrState::get().active) {
        if (const Instance* const link = world_.first(things_.link())) {
            const Lighting::Room& cur = lighting_.room_at(link->x, link->y);
            const Mood& m = cur.mood;
            const float open_f = std::clamp(cur.open, 0.15f, 1.0f);
            VrHandLighting hl;
            hl.amb_r = std::clamp(m.ambient.red * (0.48f + 0.32f * open_f), 0.10f, 0.65f);
            hl.amb_g = std::clamp(m.ambient.green * (0.48f + 0.32f * open_f), 0.10f, 0.65f);
            hl.amb_b = std::clamp(m.ambient.blue * (0.48f + 0.32f * open_f), 0.12f, 0.72f);
            const float sun_scale = cur.closed ? (0.35f * open_f) : (0.72f * (1.0f - 0.45f * cur.dusk));
            hl.key_r = std::clamp(cur.sun.red * sun_scale + m.ambient.red * 0.25f, 0.12f, 0.85f);
            hl.key_g = std::clamp(cur.sun.green * sun_scale + m.ambient.green * 0.25f, 0.12f, 0.85f);
            hl.key_b = std::clamp(cur.sun.blue * sun_scale + m.ambient.blue * 0.25f, 0.14f, 0.88f);
            float wr = 0.0f, wg = 0.0f, wb = 0.0f;
            const auto accum_lamp = [&](const Lamp& lp) {
                if (lp.reach <= 1.0f || lp.burns <= 0.01f) return;
                const float dx = lp.x - static_cast<float>(link->x);
                const float dy = lp.y - static_cast<float>(link->y);
                const float dist = std::hypot(dx, dy);
                if (dist >= lp.reach * 1.4f) return;
                const float att = std::clamp(1.0f - dist / (lp.reach * 1.4f), 0.0f, 1.0f);
                const float w = att * att * lp.burns;
                wr += lp.colour.red * w;
                wg += lp.colour.green * w;
                wb += lp.colour.blue * w;
            };
            for (const Lamps::Known& k : lighting_.lamps().all()) accum_lamp(k.lamp);
            for (const Lighting::Guest& g : lighting_.guests) accum_lamp(g.lamp);
            hl.warm_r = std::clamp(wr * 0.75f, 0.0f, 0.85f);
            hl.warm_g = std::clamp(wg * 0.75f, 0.0f, 0.65f);
            hl.warm_b = std::clamp(wb * 0.75f, 0.0f, 0.45f);
            VrState::get().hand_lighting = hl;
        }
    }
    rooms_.each([&](const RoomModel& model) {
        const double wave = effects_.sand_wave(model.index);
        if (wave > 0) lighting_.shade_openings(model.index, SandWave::sunlight(wave));
    });
    lighting_.find_watcher(scene_.camera);
    constexpr float kByLamplight = 0.4f;  // the sun outshines a screen more than lamps do
    lighting_.screens.update(stands_, static_cast<double>(time_), lighting_.open() * (lighting_.is_last_evening() ? kByLamplight : 1));
    focus();
    jumped_ = false;
    if (!part_.glides) between_.clear();
    else if (!between_.learn(stands_, scene_.camera, staging_.stage(), passed_)) signs_.clear();  // What is written there goes with the rooms.
    signs_.begin(passed_, static_cast<double>(shown_size().height) / Scene::kHeight);

    const double now = Stopwatch::now();
    if (!driver_busy_) choice.pass(now - last_picture_ - part_.waits);
    last_picture_ = now;
    constexpr int kEvery = 15;  // waiting for the graphics processor costs time by itself
    if (SteadyTime* const times = std::exchange(asked_, nullptr)) {
        constexpr double kAtOnce = 0.05;  // seconds
        for (double spent = 0; !times->is_known() && spent < kAtOnce;) {
            const double seconds = draw_timed();
            times->add(seconds);
            spent += seconds;
        }
    } else if (shows_kinds_) {
        draw_picture();
    } else if (staging_.stage().is_black() || is_hidden_) {
        draw_picture();  // it takes no time, and would say nothing about the others
    } else if (!VrState::get().active && !driver_busy_ && choice.wants_time() && !staging_.linger.goes_on() && ++untimed_ >= kEvery) {
        untimed_ = 0;
        is_timed_behind_ = from_behind_;
        const Rectangle game = window_.game_part();
        choice.add(quality_, scale_, draw_timed(), 1.0 - static_cast<double>((game.right - game.left) * (game.bottom - game.top)));
    } else {
        draw_picture();
    }
    if (part_.goes_on && can_glide()) {
        place_ = graphics_.settings();
        rest_ = graphics_.keep_rest();
    }
    VrState& vr = VrState::get();
    const bool menu_open = vr.active && is_game_menu_open();
    const bool dialogue_open = vr.active && (world_.first(dialogue_box_) != nullptr);
    if (vr.active) {
        vr.in_game_menu = menu_open;
        vr.in_dialogue = dialogue_open;
    }
    for (const Graphics::Recording& drawing : over_) graphics_.draw_recording(drawing, {});
    graphics_.release_recordings();
}

// --- Pictures between two steps --------------------------------------------------------------------------------------

void HdView::show_part(const ShownPart& part) {
    part_ = part;
    is_drawn_around_ = false;
    effects_.keep(part.glides);
}

bool HdView::shows_rooms() const { return on_ && !shows_kinds_ && !is_hidden_ && !staging_.stage().hides_rooms() && !staging_.linger.goes_on(); }

bool HdView::draw_less() {
    if (!on_ || !from_behind_ || !is_fine_ || !(fit_to(fitting_.finished, quality_, scale_, true, false) != fitting_)) return false;
    is_fine_ = false;
    return true;
}

int HdView::strains() const {
    constexpr double kBehind = 1.3, kHalf = 0.026;  // what a picture from there takes beside one from above (docs/VIEW.md), and the most seconds for thirty of them
    const double seconds = choice.takes(Quality::kSmallest, choice.scale(Quality::kSmallest)) * (is_timed_behind_ ? 1 : kBehind);
    return seconds > kHalf ? 2 : seconds > QualityChoice::kMost ? 1 : 0;
}

bool HdView::draw_again(double much) {
    if (!graphics_.has_rest() || !place_) return false;
    const Graphics::Settings before = graphics_.settings();
    graphics_.set_settings(*place_);
    part_.much = much;
    again_ = true;
    draw_picture();
    again_ = false;
    if (VrState::get().active) {
        VrState::get().in_game_menu = is_game_menu_open();
        VrState::get().in_dialogue = (world_.first(dialogue_box_) != nullptr);
    }
    graphics_.draw_rest(rest_, signs_.look_back(early()));
    graphics_.set_settings(before);
    return true;
}

// After the last picture of a step, while the chip draws it, there is time for what the player does not see yet.
void HdView::work_ahead(double seconds) {
    const Graphics::Settings before = graphics_.settings();
    workshop_.work_ahead(laid_out(), seconds);
    graphics_.set_settings(before);
    place_.reset();  // the rooms are not those of this step any more
}

// The part of the engine's room that the flat pictures reach
Rectangle HdView::laid_out() const {
    const Atlas& atlas = scene_.atlas;
    return {atlas.x, atlas.y, atlas.x + static_cast<float>(atlas.part.width), atlas.y + static_cast<float>(atlas.part.height)};
}

// Everything that moves is where it was so many steps before the newest one, or with 0 where that has it.
void HdView::look_back(float early) {
    between_.look_back(early, stands_, scene_.camera);
    lighting_.look_back(early);
    effects_.look_back(early);
    pool_.look_back(early);
}

// Also in rooms that are not in this picture: whatever a friend pushes aside there lies aside for everybody.
void HdView::find_feet() {
    feet_.clear();
    world_.party.each_hero([&](int hero) {
        const Instance* const link = world_.first(things_.link());
        if (!link || world_.party.is_light(hero)) return;
        const RoomModel* const room = rooms_.room_at(link->x, link->y);
        feet_.push_back({room ? room->index : -1, rooms_.is_low(link->x, link->y), link->x, link->y});
    });
}

// The pieces of what has broken, and a pot that comes down on its foot
bool HdView::hear(BrokenThings::Clink& clink) {
    constexpr double kLoud = 0.5;  // softer than nearly all pieces
    if (!on_) return false;
    const Rocking::Knock knock = rocking_.heard();
    if (broken_.hear(clink)) return true;
    if (knock.hard <= 0) return false;
    clink.which = BrokenThings::Clink::kWholePot;
    clink.loud = static_cast<float>(kLoud * (0.35 + 0.65 * knock.hard));
    clink.pitch = static_cast<float>(knock.rings);
    return true;
}

// The pots that stand there answer to what touches and shakes them.
void HdView::rock() {
    constexpr double kOfPot = 40, kOfDoor = 56;  // pixels: so far around it one feels that something falls there
    std::vector<Rocking::Fall> falls;
    for (const BrokenPot& pot : effects_.broken()) falls.push_back({pot.foot.x, pot.foot.y, kOfPot, pot.is_low});
    for (const Happening& one : staging_.slams()) falls.push_back({static_cast<double>(one.x), static_cast<double>(one.y), kOfDoor, one.low});
    rocking_.step(stands_, feet_, effects_.happenings(), falls, effects_.passed());
}

// What the effects have seen goes on: on the floors, and through the air to what hangs there.
void HdView::remember() {
    const bool is_alone = !world_.party.on();
    find_feet();
    remembered_.look_after(is_alone ? -1 : rooms_.level().here(), is_alone ? -1 : rooms_.level().next());
    remembered_.step(effects_.happenings(), feet_, effects_.passed());
    broken_.step(effects_.broken(), effects_.happenings(), feet_, stands_, effects_.passed());
    effects_.sink(broken_.sunk());
    rock();
    if (const RoomModel* const here = rooms_.current()) {
        const Rectangle room{static_cast<float>(here->left), static_cast<float>(here->top), static_cast<float>(here->right), static_cast<float>(here->bottom)};
        for (const Happening& one : effects_.happenings()) draughts_.add(one, room);
        for (const Happening& one : staging_.slams()) draughts_.add(one, room);
    }
    draughts_.step(effects_.passed());
    scene_.hung().step(draughts_, effects_.passed());
}

void HdView::focus() {
    if (heroes_.empty() || from_behind_) return;
    const auto row_of = [&](double x, double y) { return (scene_.camera.project(x, y - 8, 0).y - scene_.camera.sides().top) / Scene::kHeight; };
    double boss = 1;
    for (const Stand& stand : stands_) {
        if (stand.type->boss) boss = std::min(boss, row_of(stand.middle, stand.spot.y));
    }
    double first = 1, last = 0;
    for (const Heroes::Place& hero : heroes_) first = std::min(first, row_of(hero.x, hero.y)), last = std::max(last, row_of(hero.x, hero.y));
    if (staging_.stage().close.part > 0.3f) first = 0, last = 1;  // What the picture goes to is all of it, and the stage makes the rest soft.
    lens_.focus(first, last, boss, lighting_.between_walls(), jumped_ ? 1 : eased(0.2, passed_));
}

// The eye goes to right before that place, and all of the picture gets larger around the one that brings it into the middle. Where a pixel of a figure is one of the scene each of them becomes
// some whole ones.
void HdView::go_close(const Stage::Close& close) {
    TiltedCamera& camera = scene_.camera;
    camera.come_near({}, 1);
    camera.go_before(close.at.x, close.at.y, static_cast<double>(close.part));
    const TiltedCamera::Point at = camera.project(close.at.x, close.at.y, close.at.z);
    const double times = is_coarse() ? std::floor(close.times) : close.times;
    if (times <= 1) return;
    const double x = camera.sides().left + camera.own_width() / 2, y = camera.sides().top + camera.own_height() / 2;
    // Stop at the front of the ice table, before the bright sign of the next machine.
    double middle = y;
    if (close.south > 0) {
        const auto edge = camera.project(close.at.x, close.at.y + close.south, 0);
        middle += camera.own_height() / 2 - (edge.y - at.y) * times;
    }
    camera.come_near({at.x - (x - at.x) / (times - 1), at.y - (middle - at.y) / (times - 1), 1}, mix(1, times, static_cast<double>(close.part)));
}

// An eye behind him sees another side of him than the one that he has in the room (NovaThird_Turn), and on that one are his hands.
void HdView::show_side() {
    constexpr int8_t kAcross[] = {0, 1, 0, -1}, kDown[] = {-1, 0, 1, 0};  // his back, his right, his face, his left
    Instance* const link = world_.first(things_.link());
    const int side = link ? read_whole(link->find(third_side_), -1) : -1;
    if (side < 0 || side > 3) return;
    for (Stand& stand : stands_) {
        if (stand.type->hero && stand.lifting.picture >= 0) stand.lifting.x = kAcross[side], stand.lifting.y = kDown[side];
    }
}

// Whether a stand's 3D body (or its reflection below the floor) can touch any pixel of the camera.
bool is_screen_seen(const Stand& stand, const SolidThings& bodies, const TiltedCamera& camera, bool can_slide, bool mirrored) {
    if (can_slide || camera.leaning().most() > 0) return true;
    float low[3], top[3];
    bodies.bounds(stand, camera, mirrored, low, top);
    if (!camera.is_around()) return camera.may_show(low, top);
    unsigned edges = 31;
    for (int i = 0; i < 8 && edges; i++) {
        const TiltedCamera::Position p{i & 1 ? top[0] : low[0], i & 2 ? top[1] : low[1], i & 4 ? top[2] : low[2]};
        TiltedCamera::Projected c;
        camera.project_corners(&p, &c, 1, 1.0);
        edges &= c.outside;
    }
    return edges == 0;
}

// What runs on the machines that are in the picture, and their painted glass. On another floor that is the place of whoever walks by over the walls.
void HdView::play_games() {
    uint32_t scenes = 0, looks = 0, fronts = 0;
    const bool slides = rooms_.slides(), mirrored = is_full(quality_);
    for (const Stand& stand : stands_) {
        if (!stand.form || stand.cell.width == 0) continue;
        const ThingShape shape = stand.form->shape;
        const int front = shape == ThingShape::kClawMachine ? 0 : shape == ThingShape::kPopMachine ? 1 : shape == ThingShape::kDanceStage ? 2 : shape == ThingShape::kBellTower ? 3 : -1;
        const bool has_screen = stand.form->frame >= 0 && shape != ThingShape::kClawMachine && (is_arcade_machine(shape) || is_arcade_furniture(shape));
        if (front < 0 && !has_screen) continue;
        if (!is_screen_seen(stand, scene_.bodies(), scene_.camera, slides, mirrored)) continue;
        if (front >= 0 && !(fronts >> front & 1)) {
            fronts |= 1u << front;
            ArcadeScenes::lay_front(graphics_, stand.drawing, stand.left, stand.top, shape, is_full(quality_));
        }
        if (!has_screen) continue;
        scenes |= 1u << (stand.form->frame & 15);
        if (has_glass(shape)) looks |= 1u << (stand.form->frame >> 4);
    }
    if (looks) games_.lay_glass(drawing_, looks);
    if (scenes) games_.lay(drawing_, scenes, static_cast<double>(time_), things_.beats(), staging_.dance());
    walker_.lay(drawing_, lighting_.moment());
}

// Near the top of the flight the two eyes almost coincide, but the lens, reflections and even
// the trees change together. Keep the last room through its own lens, without the status or menus.
// Doing this once, before the canvases change size, costs nothing on ordinary pictures.
void HdView::keep_old_view() {
    const int scene = scene_.last_picture();
    if (!scene || graphics_.is_blank(scene)) return;
    const Size size = fitting_.finished;
    const Rectangle all = window_.is_there() ? window_.all() : Rectangle{0, 0, static_cast<float>(size.width), static_cast<float>(size.height)};
    const Rectangle part = window_.game_part();
    old_view_ = graphics_.add_surface(static_cast<int>(all.right), static_cast<int>(all.bottom));
    graphics_.set_bright(old_view_, shaders_.are_bright());
    if (!graphics_.set_target(old_view_)) return drop_old_view();
    if (window_.is_there()) {
        // The middle and the two sides were drawn separately. They travel as one picture.
        const Graphics::Settings before = graphics_.settings();
        graphics_.set_matrix(Graphics::kWorld, {});
        graphics_.set_shader(-1);
        graphics_.set_blending(false);
        window_.show(all, window_.placing());
        graphics_.set_settings(before);
    }
    finish(scene, scene_.camera, lighting_, staging_.stage(),
           {part.left * all.right, part.top * all.bottom, part.right * all.right, part.bottom * all.bottom});
    graphics_.reset_target();
    changed_view_ = time_;
}

void HdView::drop_old_view() {
    if (old_view_) graphics_.remove_texture(old_view_);
    old_view_ = 0;
}

void HdView::show_old_view(const Rectangle& to, float early) {
    constexpr double kSteps = 6;
    const double passed = static_cast<double>(time_ - changed_view_) + 1 - early;
    if (passed >= kSteps || graphics_.is_blank(old_view_)) return drop_old_view();
    const auto alpha = static_cast<uint32_t>(std::lround(255 * (1 - passed / kSteps)));
    const Graphics::Settings before = graphics_.settings();
    graphics_.set_matrix(Graphics::kWorld, {});
    graphics_.set_shader(-1);
    graphics_.set_filter(true);
    graphics_.set_blending(true);
    graphics_.set_blend_mode(0);
    graphics_.set_colour_writes(true, true, true, false);
    const auto show = [&](const Rectangle& place, const Rectangle& from) { put_part(graphics_, old_view_, place, from, (alpha << 24) | 0xffffff); };
    // When the room still ends at the sides of the stage, the last view fills the window behind it.
    if (keep_sides_) {
        window_.fit(placing(shown_size()), fitting_.finished, true, graphics_.is_bright(picture_.application_surface()));
        window_.begin();
        graphics_.set_colour_writes(true, true, true, true);
        graphics_.set_blending(false);
        put_part(graphics_, old_view_, window_.all(), {0, 0, 1, 1}, 0xffffffff);
        graphics_.set_blending(true);
        graphics_.set_colour_writes(true, true, true, false);
        window_.end();
    }
    show(to, window_.game_part());
    if (!keep_sides_ && window_.is_there()) {
        window_.begin();
        window_.each_piece(show);
        window_.end();
    }
    graphics_.set_settings(before);
}

void HdView::finish(int scene, const TiltedCamera& camera, const Lighting& lighting, const Stage& stage, const Rectangle& to, float early, float light) {
    // The lighter qualities blur the rows that are far away from above. From behind him rows say nothing of that, and all of the picture is sharp.
    const double rows_tell = from_behind_ && !is_full(quality_) ? 1 - flown_ : 1;
    const double vr_blur = VrState::get().active ? 0.0 : global(blur_, 5) / 10 * rows_tell;
    Lens::Sources from{scene, camera, lighting, stage, time_, vr_blur};
    from.depths = camera.is_around() ? scene_.depths() : 0;
    if (from.depths && !sky_ && Horizon::is_there(rooms_)) {
        const Horizon::Air air = Horizon::air(lighting, rooms_, camera);
        from.air = air.light;
        from.far = {air.begins, air.thicker, air.most};
    }
    from.early = early;
    from.light = light;
    if (is_coarse()) {
        from.enlarged = {static_cast<float>(fitting_.finished.width) / static_cast<float>(fitting_.scene.width),
                         static_cast<float>(fitting_.finished.height) / static_cast<float>(fitting_.scene.height)};
    }
    if (!old_view_ || graphics_.target() != old_view_) from.around = &window_;
    from.full_view = is_full_view();
    from.strikes = &strikes_;
    // An eye that goes around finds out itself what hides a lamp.
    size_t count = camera.is_around() ? from.pillars.size() : 0;
    rooms_.each([&](const RoomModel& room) {
        if (room.above < 1 || room.rises < 1) return;
        for (const UpperStorey::Pillar& pillar : room.storey.pillars) {
            const UpperStorey::Run& run = room.storey.runs[pillar.run];
            if (count < from.pillars.size() && UpperStorey::is_seen(run.side, run.at, static_cast<double>(camera.eye().x), room.passes)) from.pillars[count++] = pillar;
        }
    });
    lens_.draw(from, to);
}

// So many steps before the newest one lies the present picture.
float HdView::early() const { return can_glide() ? static_cast<float>(std::clamp(1 - part_.much, 0.0, 1.0)) : 0; }

void HdView::draw_picture() {
    const float early = this->early();
    if (early > 0) look_back(early);
    draw_rooms(early);
    if (early > 0) look_back(0);
}

void HdView::draw_rooms(float early) {
    const Stage& stage = early > 0 ? between_.stage() : staging_.stage();
    Scene::Contents contents{stands_, falls_, lighting_, stage, effects_, time_, sky_, heroes_};
    contents.screens = {this, [](void* self) { static_cast<HdView*>(self)->play_games(); }};
    contents.again = again_;
    if (rooms_.slides()) contents.slide = door_slide();
    contents.early = early;
    for (Heroes::Place& hero : contents.heroes) {
        const Between::Way& left = between_.left_for_player(hero.hero);
        hero.seen_x -= left.across, hero.seen_y -= left.down;
    }
    contents.last = lens_.blurred();
    contents.broken = &broken_;
    contents.pool = &pool_;
    contents.ice = &ice_;
    contents.horizon = &horizon_;
    contents.grove = forest_.grove();
    contents.air = Heights::air(lighting_.night(), lighting_.fireworks());
    const TiltedCamera& camera = scene_.camera;
    const Rectangle own = own_picture();
    if (shows_kinds_) {
        contents.kinds = kinds_.get();
        kinds_->begin();
        kinds_->show(scene_.draw(contents), own, camera.own_part());
        kinds_->end();
        return;
    }
    double dark = 0;
    if (contents.slide.fades) {
        const TiltedCamera::Point at = game_camera();
        Instance* const walking = world_.first(things_.camera());
        const double speed = walking ? read_number(walking->find(speed_), 4) : 4;
        dark = contents.slide.darkness(contents.slide.part(at.x, at.y), speed, early);
    }
    if (stage.is_black() || is_hidden_ || dark >= 1 - 0.5 / 255) {
        VrState& vr = VrState::get();
        if (vr.active && vr.should_render && vr.callbacks.begin_eye && from_behind_) {
            const uint32_t prev_fb = graphics_.window_framebuffer();
            const int prev_w = graphics_.window_width();
            const int prev_h = graphics_.window_height();
            for (int eye = 0; eye < 2; ++eye) {
                int ew = 0, eh = 0;
                const uint32_t eye_fb = vr.callbacks.begin_eye(vr.callbacks.user, eye, &ew, &eh);
                if (!eye_fb || ew <= 0 || eh <= 0) continue;
                graphics_.push_external_target(eye_fb, ew, eh);
                graphics_.clear(kBlack);
                graphics_.pop_external_target(prev_fb, prev_w, prev_h);
                vr.callbacks.end_eye(vr.callbacks.user, eye);
            }
            vr.rendered_world = true;
            vr.in_title_menu = false;
            return;
        }
        darken(1);
        window_.cover(kBlack);
        return;
    }
    if (stage.stair.light > 0) {
        // From behind him the picture is as wide as the window.
        const double wider = (aspect_ * 3 / 4 - 1) * TiltedCamera::kWidth / 2;
        stairwell_.look(stage, stands_, time_, lighting_.burning().steady(), from_behind_ ? TiltedCamera::Sides{wider, 0, wider, 0} : camera.sides());
        finish(scene_.draw_stair(stairwell_, time_), stairwell_.camera(), stairwell_.lighting(), stairwell_.stage(), own);
    } else {
        const TiltedCamera game = camera;
        std::vector<Stand> saved;
        if (staging_.to_roof() >= 0 && rooms_.current()) {
            const double at = staging_.to_roof();
            const auto ease = [](double x) { x = std::clamp(x, 0.0, 1.0); return x*x*(3-2*x); };
            const auto& room = rooms_.current()->place;
            const double x = (room.x+room.right())/2, y = (room.y+room.bottom())/2;
            TiltedCamera::Follow from{x+120,y+70,-60,990-74*ease(at),18,(game.is_around() ? 66.0 : 70.0)-8*ease(at),55,aspect_,1,room.x,room.y,room.right(),room.bottom()};
            TiltedCamera first;
            first.take(from);
            // Approach from above the parapet. The focus travels to the stair as the eye loses height.
            // Distance shrinks throughout the turn. Only the angle peaks as we look down the open well.
            const double move = ease((at-0.33)/0.67);
            const double over = ease((at-0.31)/0.38) * (1-ease((at-0.69)/0.31));
            if (game.is_around()) {
                auto to = game.as_follow(aspect_);
                to.turn = game.turn();
                to.wide = 1;  // as_follow converts the overhead 4:3 picture. This one already fills the window.
                auto shot = TiltedCamera::between(from,to,move);
                shot.down += 37*over;
                const double aim = ease((at-0.32)/0.42);
                shot.x = from.x+(to.x-from.x)*aim + 14*over;
                shot.y = from.y+(to.y-from.y)*aim + 22*over;
                shot.z = from.z+(to.z-from.z)*aim - 8*over;
                scene_.camera.take(shot);
            } else {
                scene_.camera = TiltedCamera::between(first,game,move);
            }
            // On the last bend he is already walking north. Keep the game at its door until the view
            // has caught up with him. The treads have the same proportion as those in the well.
            const double steps = std::clamp((0.93-at)*33,0.0,7.0);
            if (steps > 0) {
                saved = stands_;
                const double angle = steps * 0.1745329252;
                const double rise = std::floor(steps) + ease((steps-std::floor(steps)-0.25)/0.70);
                for (Stand& stand : stands_) {
                    if (!stand.type->hero && !stand.type->held && !stand.borne) continue;
                    stand.spot.aside += 34*(1-std::cos(angle));
                    stand.spot.y += 34*std::sin(angle);
                    stand.spot.z -= 2.5*rise;
                    stand.there *= static_cast<float>(ease((at-0.62)/0.12));
                }
            }
        } else if (stage.morning > 0 && rooms_.floor() == 13 && rooms_.current()) {
            // The ending owns the clock. Rise out of the arena as the storm opens below.
            const auto& room = rooms_.current()->place;
            const double x = (room.x+room.right())/2, y = (room.y+room.bottom())/2;
            TiltedCamera dawn;
            dawn.take(TiltedCamera::Follow{x+160,y+186,-90,1050,23,61,55,aspect_,1,room.x,room.y,room.right(),room.bottom()});
            scene_.camera = TiltedCamera::between(game, dawn, stage.morning);
        }
        // The two flights use depth even for a player who normally looks straight down.
        const bool flight = !from_behind_ && camera.is_around() && rooms_.floor() == 13;
        if (flight) shaders_.go_around(true);
        VrState& vr = VrState::get();
        if (vr.active && vr.should_render && vr.callbacks.begin_eye && from_behind_) {
            Instance* const link_inst = world_.first(things_.link());
            const int link_state = link_inst ? static_cast<int>(read_number(link_inst->find(link_state_name_), 0)) : 0;
            const bool chest_scene = (link_state == 8 || link_state == 9);  // kOpensChest / kHoldsUp
            const bool is_fp = (vr.mode == VrCameraMode::kFirstPerson);
            const bool hide_hero_fp = is_fp && (link_state != 9);  // Show Link holding up treasure during kHoldsUp
            const uint32_t prev_fb = graphics_.window_framebuffer();
            const int prev_w = graphics_.window_width();
            const int prev_h = graphics_.window_height();
            // Human-scale 6DoF calibration: 15.0 game units/m in FP (~1.60m Link height) and 18.5 units/m in 3P
            // for natural sword-reach stereo depth perception and grand medieval castle proportions.
            const double world_scale = is_fp ? 15.0 : 18.5;
            const TiltedCamera::Follow base_follow = follower_.eye();
            const double pi = std::acos(-1.0);
            const double rad_to_deg = 180.0 / pi;
            const double deg_to_rad = pi / 180.0;
            // Resolve the wall-safe 3D camera rig anchor. In First-Person VR, lock directly to Link's exact world
            // position (bypassing Follower inertia/coasting) so hitting a barrier stops the camera immediately.
            // During chest-opening / item-obtain scenes, gently step back ~1.4m south so the glowing chest and
            // rising treasure frame cleanly in front of the player with the transparent in-world dialog box.
            const double rig_turn = base_follow.turn * deg_to_rad;
            const double rig_down = base_follow.down * deg_to_rad;
            const double rig_back = base_follow.away * std::cos(rig_down);
            Instance* const fp_link = is_fp ? link_inst : nullptr;
            const double chest_back_y = (is_fp && chest_scene) ? 22.0 : 0.0;
            const double chest_up_z = (is_fp && chest_scene) ? 4.0 : 0.0;
            double target_rig_x = fp_link ? fp_link->x : (base_follow.x - rig_back * std::sin(rig_turn));
            double target_rig_y = fp_link ? (fp_link->y + chest_back_y) : (base_follow.y + rig_back * std::cos(rig_turn));
            // Smoothly center first-person VR along the doorway centerline when approaching or walking through a doorway.
            double door_center_w = 0.0;
            bool door_is_across = false;
            bool door_is_lower = false;
            if (fp_link && !chest_scene) {
                for (const Door& door : rooms_.doors()) {
                    if (door.status != Door::kOpen && door.status != Door::kEntrance && door.status != Door::kExit &&
                        door.status != Door::kMainEntrance && door.status != Door::kFound) continue;
                    const double aside = door.aside_of(target_rig_x, target_rig_y);
                    if (aside < 2.0 || aside > static_cast<double>(Door::kWide) - 2.0) continue;
                    const double deep = door.deep_of(target_rig_x, target_rig_y);
                    const double len = door.length();
                    constexpr double kLead = 16.0;
                    if (deep <= -kLead || deep >= len + kLead) continue;
                    const double t_in = std::clamp((deep + kLead) / kLead, 0.0, 1.0);
                    const double t_out = std::clamp((len + kLead - deep) / kLead, 0.0, 1.0);
                    const double t = std::min(t_in, t_out);
                    const double w = t * t * (3.0 - 2.0 * t);
                    if (w > door_center_w) {
                        door_center_w = w;
                        door_is_across = (door.across != 0);
                        door_is_lower = door.lower;
                        const Door::Middle mid = door.middle();
                        if (door_is_across) target_rig_y += (mid.y - target_rig_y) * w;
                        else target_rig_x += (mid.x - target_rig_x) * w;
                    }
                }
            }
            double fp_floor_z = scene_.around_z;
            if (fp_link) {
                const bool on_lower = things_.is_on_lower(*fp_link);
                double way_deep = 0.0;
                const Door* const in_way = rooms_.find_way(fp_link->x, fp_link->y, way_deep);
                if (in_way) {
                    fp_floor_z = in_way->lower ? kLowerFloor : 0.0;
                } else if (door_center_w > 0.05) {
                    fp_floor_z = door_is_lower ? kLowerFloor : 0.0;
                } else if (on_lower) {
                    fp_floor_z = rooms_.is_wall(fp_link->x, fp_link->y) ? kLowerFloor : rooms_.height_at(fp_link->x, fp_link->y, true);
                } else {
                    fp_floor_z = rooms_.is_wall(fp_link->x, fp_link->y) ? 0.0 : rooms_.floor_at(fp_link->x, fp_link->y);
                }
            }
            const double target_rig_z = fp_link ? (fp_floor_z + 18.0 + chest_up_z) : std::max(base_follow.z + base_follow.away * std::sin(rig_down), scene_.around_z + 10.0);
            // Tight, wall-safe camera tracking (instant lock in normal FP, smooth glide for chest scenes, 3P, and doorways).
            Instance* const cam_inst = world_.first(things_.camera());
            const bool in_room_transition = cam_inst && read_number(cam_inst->find(passes_), 0) != 0;
            const double delta_dist = vr_rig_init_ ? std::hypot(target_rig_x - vr_rig_x_, target_rig_y - vr_rig_y_) : 999.0;
            const bool smooth_chest_return = is_fp && (chest_scene || (delta_dist > 1.5 && delta_dist < 32.0));
            if (!vr_rig_init_ || delta_dist > 96.0 || (is_fp && !in_room_transition && !smooth_chest_return)) {
                vr_rig_x_ = target_rig_x;
                vr_rig_y_ = target_rig_y;
                vr_rig_z_ = target_rig_z;
                vr_rig_init_ = true;
            } else {
                const double smooth_xy = chest_scene ? 0.16 : (in_room_transition ? (is_fp ? 0.65 : 0.45) : (is_fp ? 0.25 : 0.42));
                const double smooth_z = chest_scene ? 0.16 : (in_room_transition ? 0.45 : 0.35);
                vr_rig_x_ += (target_rig_x - vr_rig_x_) * smooth_xy;
                vr_rig_y_ += (target_rig_y - vr_rig_y_) * smooth_xy;
                vr_rig_z_ += (target_rig_z - vr_rig_z_) * smooth_z;
            }
            const double rig_x = vr_rig_x_;
            const double rig_y = vr_rig_y_;
            const double rig_z = vr_rig_z_;
            // Frustum & distance culling for actors, items, and props (zero-alloc reuse via vr_stands_).
            const double head_yaw = static_cast<double>(vr.eyes[0].yaw_deg) * deg_to_rad;
            const double fwd_x = std::sin(head_yaw);
            const double fwd_y = -std::cos(head_yaw);
            const double right_x = std::cos(head_yaw);
            const double right_y = std::sin(head_yaw);
            const bool is_outdoors = rooms_.current() && rooms_.current()->place.is_outdoors;
            const double max_dist = is_outdoors ? 820.0 : 480.0;
            const double max_dist_sq = max_dist * max_dist;
            vr_stands_.clear();
            vr_stands_.reserve(stands_.size());
            for (const Stand& s : stands_) {
                if (hide_hero_fp && s.type && s.type->hero) continue;
                const bool always_keep = (s.chest >= 0) || (s.rises >= 0) || (s.type && (s.type->hero || s.type->held || s.type->boss));
                if (!always_keep) {
                    const double dx = s.middle - rig_x;
                    const double dy = s.spot.y - rig_y;
                    const double d2 = dx * dx + dy * dy;
                    if (d2 > max_dist_sq) continue;
                    const double depth = dx * fwd_x + dy * fwd_y;
                    if (depth < -52.0) continue;
                    const double lat = std::fabs(dx * right_x + dy * right_y);
                    if (lat > std::max(depth, 0.0) * 1.65 + 72.0) continue;
                }
                vr_stands_.push_back(s);
            }
            stands_.swap(vr_stands_);
            const double head_off_x = 0.5 * (static_cast<double>(vr.eyes[0].world_offset_x) + static_cast<double>(vr.eyes[1].world_offset_x)) * world_scale;
            const double head_off_y = 0.5 * (static_cast<double>(vr.eyes[0].world_offset_y) + static_cast<double>(vr.eyes[1].world_offset_y)) * world_scale;
            double adj_head_x = head_off_x;
            double adj_head_y = head_off_y;
            if (door_center_w > 0.0) {
                // Keep full stereo IPD intact while damping lateral 6DoF drift inside narrow stone doorways.
                const double keep = 1.0 - 0.85 * door_center_w;
                if (door_is_across) adj_head_y = std::clamp(head_off_y * keep, -2.5, 2.5);
                else adj_head_x = std::clamp(head_off_x * keep, -2.5, 2.5);
            }
            if (fp_link && !is_outdoors && !chest_scene) {
                // Keep 6DoF head translation from poking through indoor walls while preserving stereo IPD and wall sliding.
                const auto hits_wall = [&](double px, double py) -> bool {
                    double wd = 0.0;
                    if (rooms_.find_way(px, py, wd)) return false;
                    constexpr double kPad = 4.5;
                    return rooms_.is_wall(px, py) ||
                           rooms_.is_wall(px + kPad, py) || rooms_.is_wall(px - kPad, py) ||
                           rooms_.is_wall(px, py + kPad) || rooms_.is_wall(px, py - kPad);
                };
                if (hits_wall(rig_x + adj_head_x, rig_y + adj_head_y)) {
                    double lo = 0.0, hi = 1.0;
                    for (int it = 0; it < 6; ++it) {
                        const double mid = 0.5 * (lo + hi);
                        if (hits_wall(rig_x + adj_head_x * mid, rig_y + adj_head_y * mid)) hi = mid;
                        else lo = mid;
                    }
                    const double safe_x = adj_head_x * lo;
                    const double safe_y = adj_head_y * lo;
                    if (!hits_wall(rig_x + adj_head_x, rig_y + safe_y)) {
                        adj_head_y = safe_y;
                    } else if (!hits_wall(rig_x + safe_x, rig_y + adj_head_y)) {
                        adj_head_x = safe_x;
                    } else {
                        adj_head_x = safe_x;
                        adj_head_y = safe_y;
                    }
                }
                if (hits_wall(rig_x + adj_head_x, rig_y + adj_head_y)) {
                    Walls::Place safe;
                    const double cx = rig_x + adj_head_x, cy = rig_y + adj_head_y;
                    if (rooms_.stand_off(cx, cy, rooms_.is_low(cx, cy), safe)) {
                        adj_head_x = safe.x - rig_x;
                        adj_head_y = safe.y - rig_y;
                    }
                }
            }
            for (int eye = 0; eye < 2; ++eye) {
                int ew = 0, eh = 0;
                const uint32_t eye_fb = vr.callbacks.begin_eye(vr.callbacks.user, eye, &ew, &eh);
                if (!eye_fb || ew <= 0 || eh <= 0) continue;
                const VrEyePose& ep = vr.eyes[eye];
                TiltedCamera::Follow ef = base_follow;
                // Zero-latency in-place OpenXR head rotation around the player's own eye position.
                ef.away = 0.01;
                ef.turn = static_cast<double>(ep.yaw_deg);
                ef.down = std::clamp(static_cast<double>(ep.pitch_deg), -72.0, 72.0);
                ef.aspect = static_cast<double>(ew) / static_cast<double>(eh);
                const double vfov = static_cast<double>(ep.fov.angle_up - ep.fov.angle_down) * rad_to_deg;
                if (vfov > 40.0 && vfov < 130.0) ef.view = vfov;
                // Full 6DoF physical head translation (leaning, peeking, crouching, stepping) + exact 3D stereo IPD.
                const double eye_ipd_x = static_cast<double>(ep.world_offset_x) * world_scale - head_off_x;
                const double eye_ipd_y = static_cast<double>(ep.world_offset_y) * world_scale - head_off_y;
                ef.x = rig_x + adj_head_x + eye_ipd_x;
                ef.y = rig_y + adj_head_y + eye_ipd_y;
                if (fp_link && !is_outdoors && !chest_scene) {
                    double ewd = 0.0;
                    if (!rooms_.find_way(ef.x, ef.y, ewd) && rooms_.is_wall(ef.x, ef.y)) {
                        ef.x = rig_x + adj_head_x;
                        ef.y = rig_y + adj_head_y;
                    }
                }
                ef.z = std::max(rig_z + static_cast<double>(ep.world_offset_z) * world_scale, (fp_link ? fp_floor_z : scene_.around_z) + 6.0);
                TiltedCamera eye_cam = game;
                eye_cam.take(ef);
                eye_cam.lean(follower_.leaning());
                TiltedCamera::XrEye xr_eye;
                xr_eye.active = true;
                xr_eye.tan_left = std::tan(static_cast<double>(ep.fov.angle_left));
                xr_eye.tan_right = std::tan(static_cast<double>(ep.fov.angle_right));
                xr_eye.tan_up = std::tan(static_cast<double>(ep.fov.angle_up));
                xr_eye.tan_down = std::tan(static_cast<double>(ep.fov.angle_down));
                xr_eye.roll_deg = static_cast<double>(ep.roll_deg);
                eye_cam.set_xr_eye(xr_eye);
                scene_.camera = eye_cam;
                contents.reuse_world_passes = (eye == 1);
                const int rendered_scene = scene_.draw(contents);
                graphics_.push_external_target(eye_fb, ew, eh);
                graphics_.clear(kBlack);
                const Rectangle eye_rect{0.0f, 0.0f, static_cast<float>(ew), static_cast<float>(eh)};
                finish(rendered_scene, scene_.camera, lighting_, stage, eye_rect, early, static_cast<float>(1 - dark));
                graphics_.pop_external_target(prev_fb, prev_w, prev_h);
                vr.callbacks.end_eye(vr.callbacks.user, eye);
            }
            contents.reuse_world_passes = false;
            vr.rendered_world = true;
            vr.in_title_menu = false;
            stands_.swap(vr_stands_);
        } else {
            finish(scene_.draw(contents), camera, lighting_, stage, own, early, static_cast<float>(1 - dark));
            if (old_view_) show_old_view(own, early);
        }
        if (flight) shaders_.go_around(false);
        if (!saved.empty()) stands_.swap(saved);
        scene_.camera = game;
        if (from_behind_) return;  // It has no edges that would need mist, and nothing around it
        const TiltedCamera::Point spot = camera.project(stage.spot.at.x, stage.spot.at.y, stage.spot.at.z);
        constexpr int kBars = 16;  // two that are too thin to be seen (NovaSides_Light)
        const Size shown = shown_size();
        const bool has_bars = !window_.is_there(), beside = has_bars && picture_.window_width() - shown.width >= kBars, above = has_bars && picture_.window_height() - shown.height >= kBars;
        fringe_.draw({stage.edges, camera, lighting_, window_, static_cast<float>(time_ % 100000) - early, beside, above, again_ ? 0 : passed_}, static_cast<float>(spot.x / camera.width()),
                     static_cast<float>(spot.y / camera.height()), own);
    }
    for (const uint32_t colour : covers_) window_.cover(colour);
}

// In the flat view this one has no part, so there somebody else takes its place.
void HdView::show_kinds(bool on) {
    if (!kinds_) {
        kinds_ = std::make_unique<Kinds>(graphics_, shaders_, world_.game);
        flat_kinds_ = std::make_unique<FlatKinds>(world_, drawing_, picture_, things_, *kinds_);
    }
    shows_kinds_ = on;
    picture_.other = on && !on_ ? flat_kinds_->other() : own_part();
}

// Gives how long it took. Reading a pixel waits until the graphics processor is through with everything that was drawn before.
double HdView::draw_timed() {
    const auto wait = [&] {
        uint8_t pixel[4];
        graphics_.read(picture_.application_surface(), {0, 0, 1, 1}, pixel);
    };
    const double begun = Stopwatch::now();
    wait();
    {
        const Stopwatch::Lap lap(watch_);
        draw_picture();
        wait();
    }
    measuring_ += Stopwatch::now() - begun;
    return watch_.take();
}

// The eye behind the player, in place of the game's.
// The game draws its floors before that eye goes where it goes. But it stays behind him, turned as the hand has it now, and all else about it changes slowly.
// So most of what it is not going to see can be left out.
void HdView::look_ahead(const Instance& link, const TiltedCamera& before) {
    constexpr float kMore = 56, kAbove = 112;  // What stands or hangs somewhere has its picture north of its foot, as high as it is.
    if (VrState::get().active || jumped_ || !before.is_around() || flown_ < 1 || global(third_flight_, 1) < 1 || global(third_through_, 0) > 0.5 || global(third_x_, 0) > 0) return;
    TiltedCamera::Follow eye = follower_.eye();
    eye.turn = global(third_turn_, eye.turn);
    eye.x += link.x - stood_x_;
    eye.y += link.y - stood_y_;
    TiltedCamera next = before;
    next.take(eye);
    const Rectangle floor = next.floor_seen(kLowerFloor, scene_.atlas.above);
    scene_.atlas.see({floor.left - kMore, floor.top - kAbove, floor.right + kMore, floor.bottom + kMore});
}

void HdView::look_from_behind() {
    Instance* const link = world_.first(things_.link());
    if (!link) return;
    stood_x_ = link->x;
    stood_y_ = link->y;
    Follower::Wish wish;
    wish.turn = global(third_turn_, wish.turn);
    wish.down = global(third_down_, wish.down);
    wish.away = global(third_away_, wish.away);
    wish.high = global(third_high_, wish.high);
    // The shorter side of a window has this angle. One that is higher than it is wide shows more over him and before his feet.
    const double half = std::acos(-1.0) / 360;
    wish.view = std::atan(std::tan(global(third_view_, wish.view) * half) / std::min(aspect_, 1.0)) / half;
    wish.door = global(third_door_, wish.door);
    wish.holds = global(third_holds_, 0);
    wish.talks = global(third_talks_, 0);
    const double shoulder = global(third_shoulder_, -1.0);
    wish.shoulder = shoulder < -0.5 ? -1 : (shoulder >= 0.5 ? 1 : 0);
    // A scene can let it go around something else, straight through walls.
    wish.through = global(third_through_, 0) > 0.5;
    if (VrState::get().active) {
        const VrState& vr = VrState::get();
        // Rig orbits Link only via Right-Stick snap/smooth yaw; live HMD rotation pivots in place in draw_rooms().
        wish.turn = static_cast<double>(vr.snap_yaw_deg);
        wish.centered = true;  // Stay centered behind Link (bypass Follower's over-the-shoulder offset)
        const double rad_to_deg = 180.0 / std::acos(-1.0);
        const double vr_vfov = static_cast<double>(vr.eyes[0].fov.angle_up - vr.eyes[0].fov.angle_down) * rad_to_deg;
        if (vr_vfov > 40.0 && vr_vfov < 130.0) wish.view = vr_vfov;
        if (vr.mode == VrCameraMode::kFirstPerson) {
            wish.down = 0.0;
            wish.away = 0.01;
            wish.high = 18.0;
            wish.through = true;
        } else {
            constexpr double kAwayPresets[3] = {46.0, 60.0, 76.0};
            constexpr double kHighPresets[3] = {14.0, 16.5, 19.0};
            const int dist_idx = std::clamp(vr.comfort.camera_distance, 0, 2);
            wish.down = 12.5;
            wish.away = kAwayPresets[dist_idx];
            wish.high = kHighPresets[dist_idx];
        }
    }
    const double other_x = global(third_x_, 0), other_y = global(third_y_, 0);
    double x = other_x > 0 ? other_x : link->x, y = other_x > 0 ? other_y : link->y - global(third_off_, 0);
    if (Walls::Place before; other_x <= 0 && rooms_.stand_off(x, y, rooms_.is_low(x, y), before)) x = before.x, y = before.y;
    // He goes into the castle through a hole in its wall. The eye waits before that.
    double deep = 0;
    if (const Door* const way = rooms_.find_way(x, y, deep); other_x <= 0 && way && way->hole) y += deep;
    const ModelRooms rooms(rooms_, other_x <= 0 && things_.is_on_lower(*link));
    scene_.around_z = rooms.floor_at(x, y);
    follower_.update(rooms, x, y, scene_.around_z, wish, aspect_, jumped_, passed_);
    scene_.opens = follower_.in_wall();
    scene_.around_x = x;
    scene_.around_y = y;
    scene_.near_ground().go_to(rooms_, x, y, passed_);
    scene_.passage = follower_.way();
    scene_.walk = follower_.walk();
    // When the earth shakes it does so half as much here, where the whole picture is nearer.
    constexpr double kShakes = 0.5, kMost = 3;
    TiltedCamera::Follow eye = follower_.eye();
    // The stair at the south end of the bridge has no wall or door behind it. Let the eye
    // hang beyond the parapet here, then hand it back as he walks away or looks across it.
    if (rooms_.floor() == 13 && rooms_.current() && rooms_.current()->index == 0 && other_x <= 0 && !wish.through) {
        const double near = std::clamp((link->y - rooms_.current()->place.bottom() + 145) / 85, 0.0, 1.0);
        const double north = std::clamp((std::cos(wish.turn * 2 * half) - 0.40) / 0.38, 0.0, 1.0);
        const double open = near * near * (3 - 2 * near) * north * north * (3 - 2 * north);
        eye.x += (link->x - eye.x) * open;
        eye.y += (link->y - eye.y) * open;
        eye.z += (scene_.around_z + wish.high - eye.z) * open;
        eye.away += (wish.away - eye.away) * open;
        eye.down += (wish.down - eye.down) * open;
    }
    const TiltedCamera::Point still = game_camera();
    const double aside = std::clamp(left_ - still.x, -kMost, kMost) * kShakes, turned = eye.turn * std::acos(-1.0) / 180;
    eye.x += std::cos(turned) * aside;
    eye.y += std::sin(turned) * aside;
    eye.z -= std::clamp(top_ - still.y, -kMost, kMost) * kShakes;
    // On its way to him it begins where today's view has it, which shows the same part of the room on the wider picture.
    const double flown = flown_ = std::clamp(global(third_flight_, 1), 0.0, 1.0);
    if (jumped_) strikes_.clear();
    strikes_.update(eye, flown, passed_);
    scene_.camera.take(flown >= 1 ? eye : TiltedCamera::between(game_view_.as_follow(aspect_), eye, flown * flown * (3 - 2 * flown)));
    // Over the wall of a room it comes in, so that wall lies down before it and rises while it sinks.
    Leaning walls = follower_.leaning();
    if (flown < 1 && walls.there) {
        constexpr double kBefore = 4;
        const TiltedCamera::Way from = scene_.camera.eye();
        const double fx = static_cast<double>(from.x), fy = static_cast<double>(from.y), up = static_cast<double>(from.z) - walls.foot;
        const double pad = kBefore * (1 - flown);
        for (int side = 0; side < Leaning::kSides; side++) {
            const double beyond = walls.past_side(side, fx, fy);
            if (beyond <= 0) continue;
            const double need_low = walls.needed_low(beyond + pad, up);
            walls.sides[side] = std::max(walls.sides[side], need_low);
            walls.above[side] = std::max({walls.above[side], walls.sides[side], walls.needed_above(beyond + pad, up, walls.sides[side])});
        }
    }
    scene_.camera.lean(walls);
    scene_.look_through_doors();
}

// --- For the game's scripts ------------------------------------------------------------------------------------------

void HdView::strike(int who, double x, double y, double near, bool shines) {
    constexpr double kChest = 10;
    if (on_ && from_behind_) strikes_.tell({who, x, y, rooms_.floor_at(x, y) + kChest, static_cast<float>(near), shines});
}

// Nor does one hear from where somebody is whom one does not see.
double HdView::side_of(const Instance& who) const {
    constexpr double kDegree = 3.14159265358979323846 / 180, kFar = 220, kAside = 110, kMost = 0.75;
    const Instance* const link = on_ && from_behind_ ? world_.first(things_.link()) : nullptr;
    if (!link || link == &who) return 0;
    const double x = who.x - link->x, y = who.y - link->y, turn = global(third_turn_, 0) * kDegree;
    return std::hypot(x, y) > kFar ? 0 : std::clamp((x * std::cos(turn) + y * std::sin(turn)) / kAside, -1.0, 1.0) * kMost * shown_at(who.x, who.y);
}

TiltedCamera::Point HdView::game_camera() const {
    Instance* const camera = world_.first(things_.camera());
    return {read_number(camera ? camera->find(camera_x_) : nullptr, 0), read_number(camera ? camera->find(camera_y_) : nullptr, 0), 1};
}

RoomSlide HdView::door_slide() const {
    const Level& level = rooms_.level();
    if (level.next() < 0 || !fixed_rooms()) return {};
    Instance* const camera = world_.first(things_.camera());
    if (!camera || read_number(camera->find(passes_), 0) == 0) return {};
    Level::Room from, to;
    if (!level.find_room(level.here(), from) || !level.find_room(level.next(), to) || from.is_outdoors || to.is_outdoors || from.is_house || to.is_house) return {};
    const TiltedCamera::Point game = game_camera();
    return RoomSlide::through(game.x, game.y, read_number(camera->find(end_x_), game.x), read_number(camera->find(end_y_), game.y), global(motion_, 0) == 1);
}

TiltedCamera::Point HdView::ahead() const {
    constexpr double kAcross = 256, kDown = 240;  // from one room to the next
    Instance* const camera = world_.first(things_.camera());
    if (!camera || read_number(camera->find(passes_), 0) == 0) return {0, 0, 1};
    const RoomSlide slide = door_slide();
    if (slide.moves()) {
        const TiltedCamera::Point game = game_camera();
        const double t = slide.part(game.x, game.y);
        const double more = (slide.fades ? (t < 0.5 ? 0 : 1) : RoomSlide::ease(t)) - t;
        return {slide.across * more, slide.down * more, 1};
    }
    const auto pass = [&](double now, Name end, double whole) {
        const double left = read_number(camera->find(end), now) - now;
        return left - std::copysign(whole, left) * (1 - TiltedCamera::passage(std::clamp(1 - std::fabs(left) / whole, 0.0, 1.0)));
    };
    const TiltedCamera::Point game = game_camera();
    return {pass(game.x, end_x_, kAcross), pass(game.y, end_y_, kDown), 1};
}

// Where the upper floor is open, one stands on the lower one, unless a bridge leads over it. The plate of a pot down there is none.
bool HdView::is_low(double x, double y) const {
    Spot bridge;
    return rooms_.is_low(x, y) && !(rooms_.find_spot(x, y, false, bridge) && bridge.z > kLowerFloor / 2);
}

TiltedCamera::Point HdView::point(double x, double y) const {
    const TiltedCamera::Point camera = game_camera();
    if (!on_) return {x - camera.x, y - camera.y, 1};
    return on_stage(x, y, is_low(x, y) ? kLowerFloor : 0);
}

TiltedCamera::Point HdView::on_stage(double x, double y, double height) const {
    if (from_behind_) {
        const TiltedCamera::Point at = scene_.camera.project(x, y, height);
        return {at.x * narrow(), at.y, at.size};
    }
    const TiltedCamera::Point camera = game_camera();
    const RoomSlide slide = door_slide();
    if (slide.moves() && rooms_.current() && rooms_.next()) {
        const bool next = slide.enters(x, y);
        const double gone = RoomSlide::ease(slide.part(camera.x, camera.y));
        const TiltedCamera eye = slide.eye(scene_.camera, next, gone, RoomModels::rim(next ? *rooms_.next() : *rooms_.current()));
        return eye.in_game(eye.x + eye.sides().left, eye.y + eye.sides().top, x, y, height);
    }
    const TiltedCamera::Point more = ahead();
    return scene_.camera.in_game(camera.x + more.x, camera.y + more.y, x, y, height);
}

TiltedCamera::Point HdView::follow(double x, double y) const {
    if (!on_) return {0, 0, 1};
    const TiltedCamera::Point camera = game_camera();
    const TiltedCamera::Point at = on_stage(x, y, rooms_.height_at(x, y, is_low(x, y)));
    return {at.x - (x - camera.x) * at.size, at.y - (y - camera.y) * at.size, at.size};
}

Matrix HdView::shift(double x, double y) const {
    const TiltedCamera::Point camera = game_camera(), by = follow(x, y);
    const float size = static_cast<float>(by.size);
    return {{size, 0, 0, 0, 0, size, 0, 0, 0, 0, 1, 0, static_cast<float>(by.x + camera.x * (1 - by.size)),
             static_cast<float>(by.y + camera.y * (1 - by.size)), 0, 1}};
}

TiltedCamera::Point HdView::beside(double x, double y) const {
    Instance* const link = world_.first(things_.link());
    if (!on_ || !link) return {x, y, 1};
    const TiltedCamera::Point camera = game_camera(), by = follow(link->x, link->y);
    return {camera.x + (x - camera.x) * by.size + by.x, camera.y + (y - camera.y) * by.size + by.y, by.size};
}

void HdView::tie(int whose, int which, const Signs::Box& box) {
    if (can_glide()) graphics_.tie(signs_.add(whose, which, box, early()));
}

void HdView::untie() {
    if (can_glide()) graphics_.untie();
}

double HdView::stair() const {
    const Stage::Stair& stair = staging_.stage().stair;
    return on_ && stair.light > 0 ? static_cast<double>(stair.side) * (1 + static_cast<double>(stair.walked)) : 0;
}

double HdView::light_beside(bool is_beside) const {
    if (!on_) return 1;
    const Stage& stage = staging_.stage();
    const Spotlight& spot = stage.spot;
    const TiltedCamera::Point at = scene_.camera.project(spot.at.x, spot.at.y, spot.at.z);
    const double way = is_beside ? std::min(at.x, Scene::kWidth - at.x) : std::min(at.y, Scene::kHeight - at.y) / static_cast<double>(spot.high);
    return static_cast<double>(stage.beside(static_cast<float>(way / std::max(static_cast<double>(spot.reach) * at.size, 1.0))));
}

void HdView::cover() {
    if (!inside_) return;
    end_piece();
}

void HdView::uncover() {
    if (!inside_) return;
    over_.push_back(graphics_.end_recording());
    graphics_.begin_recording();
}

}  // namespace beyond
