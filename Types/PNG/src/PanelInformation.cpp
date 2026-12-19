#include "png.hpp"

using namespace GView::Type::PNG;
using namespace AppCUI::Controls;

Panels::Information::Information(Reference<GView::Type::PNG::PNGFile> _png) : TabPage("&Information")
{
    png     = _png;
    general = Factory::ListView::Create(this, "d:c", { "n:Field,w:24", "n:Value,w:100" }, ListViewFlags::None);

    this->Update();
}

void Panels::Information::Update()
{
    LocalString<256> tmp;
    NumericFormatter n;
    const auto& h = png->ihdr;

    general->DeleteAllItems();
    general->AddItem("File").SetType(ListViewItem::Type::Category);
    general->AddItem({ "Size", tmp.Format("%s bytes", n.ToString(png->obj->GetData().GetSize(), { NumericFormatFlags::None, 10, 3, ',' }).data()) });
    general->AddItem({ "Chunks", tmp.Format("%u", static_cast<uint32>(png->chunks.size())) });
    general->AddItem({ "Image data (IDAT)", tmp.Format("%u chunks, %llu bytes", png->idatCount, png->idatSize) });

    general->AddItem("Header (IHDR)").SetType(ListViewItem::Type::Category);
    general->AddItem({ "Dimensions", tmp.Format("%u x %u", h.width, h.height) });
    general->AddItem({ "Bit depth", tmp.Format("%u", h.bitDepth) });
    general->AddItem({ "Color type", tmp.Format("%s (%u)", ColorTypeName(h.colorType).data(), h.colorType) });
    general->AddItem({ "Compression", h.compression == 0 ? "Deflate (0)" : tmp.Format("Unknown (%u)", h.compression) });
    general->AddItem({ "Filter", h.filter == 0 ? "Adaptive (0)" : tmp.Format("Unknown (%u)", h.filter) });
    general->AddItem({ "Interlace", h.interlace == 0 ? "None (0)" : (h.interlace == 1 ? "Adam7 (1)" : tmp.Format("Unknown (%u)", h.interlace)) });

    if (!png->metadata.empty()) {
        general->AddItem("Metadata").SetType(ListViewItem::Type::Category);
        for (const auto& [field, value] : png->metadata)
            general->AddItem({ field, value });
    }

    if (!png->texts.empty()) {
        general->AddItem("Text").SetType(ListViewItem::Type::Category);
        for (const auto& t : png->texts) {
            auto item = general->AddItem(tmp.Format("%s (%s)", t.keyword.c_str(), t.chunk.c_str()));
            if (t.chunk == "iTXt") // UTF-8, the others are Latin-1
                item.SetText(1, std::u8string_view(reinterpret_cast<const char8_t*>(t.text.data()), t.text.size()));
            else
                item.SetText(1, t.text);
        }
    }

    if (!png->issues.empty()) {
        general->AddItem("Issues").SetType(ListViewItem::Type::Category);
        for (const auto& issue : png->issues)
            general->AddItem({ "", issue }).SetType(ListViewItem::Type::WarningInformation);
    }
}
