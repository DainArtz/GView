#include "png.hpp"

using namespace GView::Type::PNG;
using namespace AppCUI::Controls;
using namespace AppCUI::Input;

constexpr uint32 PNG_CHUNKS_GOTO   = 1;
constexpr uint32 PNG_CHUNKS_SELECT = 2;

Panels::Chunks::Chunks(Reference<GView::Type::PNG::PNGFile> _png, Reference<GView::View::WindowInterface> _win) : TabPage("&Chunks")
{
    png  = _png;
    win  = _win;
    list = Factory::ListView::Create(
          this,
          "d:c",
          { "n:Type,w:6", "n:Kind,w:10", "n:Offset,a:r,w:12", "n:Size,a:r,w:12", "n:CRC,w:10", "n:Status,w:30" },
          ListViewFlags::None);

    Update();
}

void Panels::Chunks::GoToSelectedChunk()
{
    auto c = list->GetCurrentItem().GetData<Chunk>();
    if (c.IsValid())
        win->GetCurrentView()->GoTo(c->offset);
}

void Panels::Chunks::SelectCurrentChunk()
{
    auto c = list->GetCurrentItem().GetData<Chunk>();
    if (c.IsValid())
        win->GetCurrentView()->Select(c->offset, std::min<uint64>(c->length + static_cast<uint64>(CHUNK_OVERHEAD), png->obj->GetData().GetSize() - c->offset));
}

void Panels::Chunks::Update()
{
    LocalString<128> tmp;

    list->DeleteAllItems();
    for (auto& c : png->chunks) {
        auto item = list->AddItem({ c.Type(), c.IsCritical() ? "Critical" : "Ancillary" });
        item.SetText(2, tmp.Format("0x%llX", c.offset));
        item.SetText(3, tmp.Format("%u", c.length));
        if (c.truncated) {
            item.SetText(5, "Truncated");
            item.SetType(ListViewItem::Type::ErrorInformation);
        } else {
            item.SetText(4, tmp.Format("%08X", c.crc));
            if (c.crc == c.computedCrc)
                item.SetText(5, "OK");
            else {
                item.SetText(5, tmp.Format("Bad CRC (expected %08X)", c.computedCrc));
                item.SetType(ListViewItem::Type::ErrorInformation);
            }
        }
        item.SetData<Chunk>(&c);
    }
}

bool Panels::Chunks::OnUpdateCommandBar(AppCUI::Application::CommandBar& commandBar)
{
    commandBar.SetCommand(Key::Enter, "GoTo", PNG_CHUNKS_GOTO);
    commandBar.SetCommand(PANEL_KEYS.Select.Key, "Select", PNG_CHUNKS_SELECT);
    return true;
}

bool Panels::Chunks::OnEvent(Reference<Control> ctrl, Event evnt, int controlID)
{
    if (TabPage::OnEvent(ctrl, evnt, controlID))
        return true;
    if (evnt == Event::ListViewItemPressed) {
        GoToSelectedChunk();
        return true;
    }
    if (evnt == Event::Command) {
        switch (controlID) {
        case PNG_CHUNKS_GOTO:
            GoToSelectedChunk();
            return true;
        case PNG_CHUNKS_SELECT:
            SelectCurrentChunk();
            return true;
        }
    }
    return false;
}
