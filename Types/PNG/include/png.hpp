#pragma once

#include "GView.hpp"

namespace GView
{
namespace Type
{
    namespace PNG
    {
        // keys of the panels (configurable from the "Keyboard shortcuts" window)
        inline GView::StandardPanelKeys PANEL_KEYS;

        constexpr uint8 SIGNATURE[8]     = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
        constexpr uint32 CHUNK_OVERHEAD  = 12; // length (4) + type (4) + CRC (4)
        constexpr uint32 MAX_CHUNK_SIZE  = 0x7FFFFFFF;
        constexpr uint32 IHDR_SIZE       = 13;
        constexpr uint32 MAX_TEXT_SIZE   = 0x10000; // text chunks larger than this are not decoded
        constexpr uint32 MAX_TEXT_LENGTH = 1024;    // characters shown for a text value
        constexpr uint64 MAX_IMAGE_PIXELS = 1ULL << 26; // 64M pixels (256 MB) is the largest image decoded for the viewer

#pragma pack(push, 1)
        struct IHDR {
            uint32 width;
            uint32 height;
            uint8 bitDepth;
            uint8 colorType;
            uint8 compression;
            uint8 filter;
            uint8 interlace;
        };
#pragma pack(pop)

        struct Chunk {
            uint64 offset; // offset of the length field
            uint32 length; // size of the data field
            char type[5];
            uint32 crc;         // stored in the file
            uint32 computedCrc; // over the type and data fields
            bool truncated;     // the chunk goes past the end of the file

            std::string_view Type() const
            {
                return { type, 4 };
            }
            bool IsCritical() const
            {
                return (type[0] & 0x20) == 0; // bit 5 of the first byte: 0 = critical, 1 = ancillary
            }
        };

        struct TextEntry {
            std::string chunk; // tEXt, zTXt or iTXt
            std::string keyword;
            std::string text;
        };

        class PNGFile : public TypeInterface, public View::ImageViewer::LoadImageInterface
        {
            uint32 ComputeCRC(uint64 offset, uint64 size);
            void ParseChunk(const Chunk& c);
            void ValidateHeader();

          public:
            IHDR ihdr{};
            std::vector<Chunk> chunks;
            std::vector<std::pair<std::string, std::string>> metadata; // decoded ancillary chunks
            std::vector<TextEntry> texts;
            std::vector<std::string> issues;
            uint32 idatCount{ 0 };
            uint64 idatSize{ 0 };
            uint64 trailingOffset{ 0 }; // data after IEND
            uint64 trailingSize{ 0 };

            Reference<GView::Utils::SelectionZoneInterface> selectionZoneInterface;

          public:
            PNGFile() = default;
            ~PNGFile() override = default;

            bool Update();

            std::string_view GetTypeName() override
            {
                return "PNG";
            }
            void RunCommand(std::string_view) override
            {
            }
            bool UpdateKeys(KeyboardControlsInterface* interface) override
            {
                PANEL_KEYS.Register(interface, true, false);
                return true;
            }

            bool LoadImageToObject(Image& img, uint32 index) override;

            uint32 GetSelectionZonesCount() override
            {
                CHECK(selectionZoneInterface.IsValid(), 0, "");
                return selectionZoneInterface->GetSelectionZonesCount();
            }

            TypeInterface::SelectionZone GetSelectionZone(uint32 index) override
            {
                static auto d = TypeInterface::SelectionZone{ 0, 0 };
                CHECK(selectionZoneInterface.IsValid(), d, "");
                CHECK(index < selectionZoneInterface->GetSelectionZonesCount(), d, "");

                return selectionZoneInterface->GetSelectionZone(index);
            }

            GView::Utils::JsonBuilderInterface* GetSmartAssistantContext(const std::string_view& prompt, std::string_view displayPrompt) override;
        };

        std::string_view ColorTypeName(uint8 colorType);

        namespace Panels
        {
            class Information : public AppCUI::Controls::TabPage
            {
                Reference<GView::Type::PNG::PNGFile> png;
                Reference<AppCUI::Controls::ListView> general;

              public:
                Information(Reference<GView::Type::PNG::PNGFile> png);

                void Update();
            };

            class Chunks : public AppCUI::Controls::TabPage
            {
                Reference<GView::Type::PNG::PNGFile> png;
                Reference<GView::View::WindowInterface> win;
                Reference<AppCUI::Controls::ListView> list;

                void GoToSelectedChunk();
                void SelectCurrentChunk();

              public:
                Chunks(Reference<GView::Type::PNG::PNGFile> png, Reference<GView::View::WindowInterface> win);
                bool OnUpdateCommandBar(AppCUI::Application::CommandBar& commandBar) override;
                bool OnEvent(Reference<Control> ctrl, Event evnt, int controlID) override;
                void Update();
            };
        }; // namespace Panels
    } // namespace PNG
} // namespace Type
} // namespace GView
