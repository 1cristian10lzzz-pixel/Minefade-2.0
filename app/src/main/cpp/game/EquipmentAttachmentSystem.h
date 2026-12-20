#pragma once

#include "Player.h"
#include "../blocks/BlockRegistry.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace minefade {

enum class EquipmentSocket : std::uint8_t {
    LeftHand, RightHand, Head, Torso, Belt, Back, LeftFoot, RightFoot
};

struct EquipmentVisualProfile {
    std::uint16_t itemId{0u};
    const BlockDefinition* definition{nullptr};
    std::array<float, 3> material{{0.55f, 0.43f, 0.30f}};
    std::string_view key{};
    bool valid{false};
};

class EquipmentRegistry final {
public:
    static bool ResolveArmor(const Inventory* inventory, std::size_t slot,
                             EquipmentVisualProfile& output) noexcept {
        output = {};
        if (inventory == nullptr || slot >= inventory->equippedArmor.size()) return false;
        const std::uint16_t id = inventory->equippedArmor[slot];
        const BlockDefinition* definition = id == 0u
            ? nullptr : GetBlockDefinition(static_cast<BlockId>(id));
        if (definition == nullptr || ArmorSlot(*definition) != static_cast<int>(slot)) return false;
        output.itemId = id;
        output.definition = definition;
        output.key = definition->key != nullptr ? std::string_view(definition->key) : std::string_view{};
        output.material = MaterialColor(output.key);
        output.valid = true;
        return true;
    }

    static bool ResolveHeldWeapon(const Inventory* inventory,
                                  EquipmentVisualProfile& output) noexcept {
        output = {};
        if (inventory == nullptr) return false;
        const std::uint16_t id = inventory->SelectedItemId();
        const BlockDefinition* definition = id == 0u
            ? nullptr : GetBlockDefinition(static_cast<BlockId>(id));
        if (definition == nullptr || definition->key == nullptr) return false;
        const std::string_view key(definition->key);
        if (!IsWeaponKey(key)) return false;
        output.itemId = id;
        output.definition = definition;
        output.key = key;
        output.material = MaterialColor(key);
        output.valid = true;
        return true;
    }

    static bool ResolveStowedSword(const Inventory* inventory,
                                   EquipmentVisualProfile& output) noexcept {
        output = {};
        if (inventory == nullptr) return false;
        for (std::size_t slot = 0; slot < 9u; ++slot) {
            if (slot == inventory->selectedSlot) continue;
            const std::uint16_t id = static_cast<std::uint16_t>(inventory->counts[slot] / 1000u);
            const BlockDefinition* definition = id == 0u
                ? nullptr : GetBlockDefinition(static_cast<BlockId>(id));
            if (definition == nullptr || definition->key == nullptr) continue;
            const std::string_view key(definition->key);
            if (key.find("_sword") == std::string_view::npos) continue;
            output.itemId = id;
            output.definition = definition;
            output.key = key;
            output.material = MaterialColor(key);
            output.valid = true;
            return true;
        }
        return false;
    }

    static bool HasEquippedArmor(const Inventory* inventory) noexcept {
        if (inventory == nullptr) return false;
        for (std::size_t slot = 0; slot < inventory->equippedArmor.size(); ++slot) {
            EquipmentVisualProfile profile;
            if (ResolveArmor(inventory, slot, profile)) return true;
        }
        return false;
    }

    static bool IsWeaponKey(std::string_view key) noexcept {
        return key.find("_sword") != std::string_view::npos ||
               key.find("_pickaxe") != std::string_view::npos ||
               key.find("_axe") != std::string_view::npos ||
               key.find("_shovel") != std::string_view::npos ||
               key.find("_hoe") != std::string_view::npos;
    }

    static std::array<float, 3> MaterialColor(std::string_view key) noexcept {
        if (key.find("_diamond_") != std::string_view::npos) return {{0.18f, 0.78f, 0.88f}};
        if (key.find("_emerald_") != std::string_view::npos) return {{0.16f, 0.72f, 0.42f}};
        if (key.find("_gold_") != std::string_view::npos) return {{0.96f, 0.73f, 0.20f}};
        if (key.find("_iron_") != std::string_view::npos) return {{0.73f, 0.79f, 0.84f}};
        if (key.find("_copper_") != std::string_view::npos) return {{0.77f, 0.42f, 0.24f}};
        if (key.find("_stone_") != std::string_view::npos) return {{0.56f, 0.60f, 0.64f}};
        if (key.find("_leather_") != std::string_view::npos) return {{0.48f, 0.29f, 0.16f}};
        if (key.find("_wooden_") != std::string_view::npos) return {{0.60f, 0.40f, 0.22f}};
        return {{0.55f, 0.58f, 0.63f}};
    }

private:
    static int ArmorSlot(const BlockDefinition& definition) noexcept {
        if (definition.armorSlot < 4u) return static_cast<int>(definition.armorSlot);
        const std::string_view key(definition.key != nullptr ? definition.key : "");
        if (key.find("_helmet") != std::string_view::npos) return 0;
        if (key.find("_chestplate") != std::string_view::npos) return 1;
        if (key.find("_leggings") != std::string_view::npos) return 2;
        if (key.find("_boots") != std::string_view::npos) return 3;
        return -1;
    }
};

class AttachmentSystem final {
public:
    static constexpr Vec3 Socket(EquipmentSocket socket) noexcept {
        switch (socket) {
            case EquipmentSocket::LeftHand: return {-0.43f, 0.68f, 0.0f};
            case EquipmentSocket::RightHand: return {0.43f, 0.68f, 0.0f};
            case EquipmentSocket::Head: return {0.0f, 1.63f, 0.015f};
            case EquipmentSocket::Torso: return {0.0f, 1.08f, 0.0f};
            case EquipmentSocket::Belt: return {0.25f, 0.77f, -0.02f};
            case EquipmentSocket::Back: return {0.0f, 1.13f, -0.235f};
            case EquipmentSocket::LeftFoot: return {-0.17f, 0.10f, 0.025f};
            case EquipmentSocket::RightFoot: return {0.17f, 0.10f, 0.025f};
        }
        return {};
    }
    static constexpr Vec3 LeftArmPivot() noexcept { return {-0.43f, 1.38f, 0.0f}; }
    static constexpr Vec3 RightArmPivot() noexcept { return {0.43f, 1.38f, 0.0f}; }
    static constexpr Vec3 LeftLegPivot() noexcept { return {-0.17f, 0.80f, 0.0f}; }
    static constexpr Vec3 RightLegPivot() noexcept { return {0.17f, 0.80f, 0.0f}; }
};

} // namespace minefade
