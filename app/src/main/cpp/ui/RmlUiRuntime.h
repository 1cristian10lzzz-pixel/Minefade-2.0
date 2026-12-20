#pragma once

#include "RmlUiOpenGLES.h"

#include <RmlUi/Core.h>
#include <RmlUi/Core/FileInterface.h>
#include <cstddef>
#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <functional>
#include <unordered_map>
#include <cstdint>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace minefade {

class RmlUiRuntime {
public:
    using ActionCallback = std::function<void(const std::string&)>;

    bool Initialise(int width, int height, float displayDensity, ActionCallback callback);
    void Shutdown();
    void Resize(int width, int height);
    void SetBlockAtlas(const std::uint8_t* pixels, std::size_t bytes, int width, int height);
    void SetModResourceRoots(const std::vector<std::filesystem::path>& roots);
    bool OpenModDocument(const std::filesystem::path& path);
    void CloseModDocument();
    void SetModUiDocuments(const std::vector<std::string>& labels);
    bool Touch(int action, int pointerId, float x, float y);
    bool IsInMovementPad(float x, float y) const;
    bool MovementVectorAt(float x, float y, float& moveX, float& moveY) const;
    bool CrouchButtonAt(float x, float y) const;
    void UpdateAndRender();
    void SetStatus(const std::string& status);
    void SetVitals(float health, float hunger, int armorPieces, std::uint32_t level, float xpProgress);
    void SetLeftHanded(bool enabled);
    void SetControlMode(int mode);
    void SetHudControlLayout(const std::array<float, 12>& values);
    void SetStatusVisible(bool visible) {
        showStats_ = visible;
        if (document_ != nullptr) {
            if (Rml::Element* element = document_->GetElementById("stats"))
                element->SetProperty("display", visible ? "block" : "none");
        }
    }
    void SetTargetBlock(const std::string& name, float progress);
    void SetPickupToast(const std::string& text);
    void SetSelectedItem(const std::string& markup);
    void SetPerspectiveEnabled(bool enabled);
    void SetCrouchEnabled(bool enabled);
    void SetChestContents(const std::string& markup);
    void SetChatMessage(const std::string& message);
    void SetMinimap(const std::string& gridData, const std::string& coordinates);
    void SetMinimapCoordinates(const std::string& coordinates);
    void SetMapFacing(const std::string& glyph);
    void SetWorldMap(const std::string& gridMarkup, const std::string& coordinates);
    void SetWorldMapCoordinates(const std::string& coordinates);
    void SetMinimapShape(int shape);
    void SetMinimapVisible(bool visible);
    void SetMinimapPosition(int position);
    void SetRenderDistanceChunks(int chunks);
    void SetMapExpanded(bool expanded);
    void ToggleMap();
    bool IsMapExpanded() const noexcept { return mapExpanded_; }
    bool IsOverlayPanelVisible() const noexcept { return !overlayPanelsVisible_.empty(); }
    void SetChestButtonVisible(bool visible);
    void SetQuickbarSlot(int slot, const std::string& label, bool selected);
    void SetInventoryContents(const std::string& markup);
    void SetCraftingContents(const std::string& markup);
    std::string GetCraftingSearchValue() const;
    void SetCraftingAvailableOnly(bool enabled);
    void SetCraftingFavoritesOnly(bool enabled);
    void SetCraftingInputContents(const std::string& markup);
    void SetInventoryCatalogContents(const std::string& markup);
    void SetEquipmentContents(const std::string& markup);
    void SetPanelVisible(const char* elementId, bool visible);
    bool IsReady() const { return ready_; }
    const std::string& LastError() const { return lastError_; }

private:
    class AndroidSystemInterface final : public Rml::SystemInterface {
    public:
        double GetElapsedTime() override;
        bool LogMessage(Rml::Log::Type type, const Rml::String& message) override;
    };

    // The native HUD is loaded from memory, so it installs an explicit
    // read-only file interface instead of relying on an optional stdio backend.
    class MemoryOnlyFileInterface final : public Rml::FileInterface {
    public:
        void SetAllowedRoots(const std::vector<std::filesystem::path>& roots);
        bool SetActiveRootForPath(const std::filesystem::path& path);
        void ClearActiveRoot() noexcept { activeRoot_.clear(); }
        bool IsAllowedPath(const std::filesystem::path& path) const;
        bool ReadRgbaTexture(const std::string& source, std::vector<std::uint8_t>& pixels,
                             int& width, int& height) const;
        Rml::FileHandle Open(const Rml::String& path) override;
        void Close(Rml::FileHandle file) override;
        std::size_t Read(void* buffer, std::size_t size, Rml::FileHandle file) override;
        bool Seek(Rml::FileHandle file, long offset, int origin) override;
        std::size_t Tell(Rml::FileHandle file) override;
    private:
        struct FileData {
            std::ifstream stream;
            std::size_t size{0u};
        };
        bool ResolveAllowedPath(const std::filesystem::path& path,
                                std::filesystem::path& resolved) const;
        std::vector<std::filesystem::path> allowedRoots_;
        std::filesystem::path activeRoot_;
        std::unordered_map<Rml::FileHandle, std::unique_ptr<FileData>> openFiles_;
        Rml::FileHandle nextFileHandle_{1u};
    };

    class ActionListener final : public Rml::EventListener {
    public:
        ActionListener(ActionCallback callback, std::string action)
            : callback_(std::move(callback)), action_(std::move(action)) {}
        void ProcessEvent(Rml::Event& event) override;
    private:
        ActionCallback callback_;
        std::string action_;
    };

    void AttachAction(const char* elementId, const char* action);
    void AttachHoldAction(const char* elementId, const char* beginAction, const char* endAction);
    void ApplyResponsiveLayout();
    void FinalizeModDocumentClose();
    void UpdateMinimapDisplay();

    RmlUiOpenGLES renderer_;
    AndroidSystemInterface system_;
    MemoryOnlyFileInterface fileInterface_;
    Rml::Context* context_{nullptr};
    Rml::ElementDocument* document_{nullptr};
    Rml::ElementDocument* activeModDocument_{nullptr};
    bool modDocumentClosePending_{false};
    ActionCallback callback_;
    // Core HUD controls use a pointer-owned direct touch route. Dynamic inventory
    // and recipe controls retain RmlUi's virtual mouse/event dispatch.
    std::unordered_map<std::string, std::string> touchActionByElementId_;
    std::vector<std::string> holdActionElementIds_;
    std::string touchCapturedAction_;
    std::string touchCapturedElementId_;
    int touchActionPointerId_{-1};
    bool directTouchCaptured_{false};
    std::vector<std::unique_ptr<ActionListener>> listeners_;
    std::vector<std::unique_ptr<ActionListener>> holdListeners_;
    std::vector<std::unique_ptr<ActionListener>> inventoryListeners_;
    std::vector<std::unique_ptr<ActionListener>> inventoryCatalogListeners_;
    std::vector<std::unique_ptr<ActionListener>> craftingFavoriteListeners_;
    std::vector<std::unique_ptr<ActionListener>> craftingTransferListeners_;
    std::vector<std::unique_ptr<ActionListener>> inventoryFavoriteListeners_;
    std::vector<std::unique_ptr<ActionListener>> inventoryTransferListeners_;
    std::vector<std::filesystem::path> hudOverridePaths_;
    bool hudOverrideActiveRoot_{false};
    std::vector<std::unique_ptr<ActionListener>> craftingListeners_;
    std::vector<std::unique_ptr<ActionListener>> containerListeners_;
    std::vector<std::unique_ptr<ActionListener>> modListListeners_;
    std::vector<std::unique_ptr<ActionListener>> modDocumentListeners_;
    std::vector<Rml::byte> fontData_;
    std::vector<std::uint8_t> blockAtlasPixels_;
    int blockAtlasWidth_{0};
    int blockAtlasHeight_{0};
    int width_{1};
    int height_{1};
    float density_{1.0f};
    bool ready_{false};
    bool mapExpanded_{false};
    bool minimapVisible_{true};
    std::vector<std::string> overlayPanelsVisible_;
    int minimapPosition_{1};
    bool rmlInitialised_{false};
    bool mouseCaptured_{false};
    int mousePointerId_{-1};
    bool leftHanded_{false};
    int controlMode_{0};
    int minimapShape_{0};
    bool showStats_{true};
    std::string lastRenderedMinimapData_;
    std::string lastRenderedMinimapCoordinates_;
    std::string lastRenderedMapFacing_;
    std::string lastRenderedWorldMapMarkup_;
    std::string lastRenderedWorldMapCoordinates_;
    std::array<float, 12> hudControlLayout_{{
        0.02f, 0.60f, 0.91f, 0.73f, 0.34f, 0.90f,
        0.66f, 0.02f, 0.86f, 0.10f, 0.02f, 0.86f
    }};
    std::string lastError_;
};

} // namespace minefade
