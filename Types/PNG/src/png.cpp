#include "png.hpp"

using namespace AppCUI;
using namespace AppCUI::Utils;
using namespace AppCUI::Application;
using namespace AppCUI::Controls;
using namespace GView::Utils;
using namespace GView::Type;
using namespace GView;
using namespace GView::View;

GVIEW_PLUGIN_ENTRY_POINTS
{
    PLUGIN_EXPORT bool Validate(const AppCUI::Utils::BufferView& buf, const std::string_view& extension)
    {
        // only the signature: a corrupted PNG (bad CRC, missing IHDR, ...) must still open in this plugin, its panels show the issues
        return buf.GetLength() >= sizeof(PNG::SIGNATURE) && memcmp(buf.GetData(), PNG::SIGNATURE, sizeof(PNG::SIGNATURE)) == 0;
    }

    PLUGIN_EXPORT TypeInterface* CreateInstance()
    {
        return new PNG::PNGFile;
    }

    void CreateBufferView(Reference<GView::View::WindowInterface> win, Reference<PNG::PNGFile> png)
    {
        BufferViewer::Settings settings;
        const ColorPair ancillary[] = { ColorPair{ Color::Teal, Color::DarkBlue }, ColorPair{ Color::Yellow, Color::DarkBlue } };
        uint32 ancillaryIndex       = 0;
        LocalString<64> name;

        settings.AddZone(0, sizeof(PNG::SIGNATURE), ColorPair{ Color::Magenta, Color::DarkBlue }, "Signature");
        for (const auto& c : png->chunks) {
            const auto t = c.Type();
            ColorPair color;
            if (t == "IDAT")
                color = ColorPair{ Color::Red, Color::DarkBlue };
            else if (t == "IHDR" || t == "IEND")
                color = ColorPair{ Color::Magenta, Color::DarkBlue };
            else if (c.IsCritical())
                color = ColorPair{ Color::Olive, Color::DarkBlue };
            else
                color = ancillary[(ancillaryIndex++) % 2];
            const auto size = std::min<uint64>(c.length + static_cast<uint64>(PNG::CHUNK_OVERHEAD), png->obj->GetData().GetSize() - c.offset);
            settings.AddZone(c.offset, size, color, name.Format("%s%s", c.type, c.truncated ? " (truncated)" : ""));
        }
        if (png->trailingSize > 0)
            settings.AddZone(png->trailingOffset, png->trailingSize, ColorPair{ Color::Gray, Color::DarkBlue }, "Data after last chunk");

        png->selectionZoneInterface = win->GetSelectionZoneInterfaceFromViewerCreation(settings);
    }

    void CreateImageView(Reference<GView::View::WindowInterface> win, Reference<PNG::PNGFile> png)
    {
        GView::View::ImageViewer::Settings settings;
        settings.SetLoadImageCallback(png.ToBase<View::ImageViewer::LoadImageInterface>());
        settings.AddImage(0, png->obj->GetData().GetSize());
        win->CreateViewer(settings);
    }

    PLUGIN_EXPORT bool PopulateWindow(Reference<GView::View::WindowInterface> win)
    {
        auto png = win->GetObject()->GetContentType<PNG::PNGFile>();
        png->Update();

        // add viewers
        CreateImageView(win, png);
        CreateBufferView(win, png);

        // add panels
        win->AddPanel(Pointer<TabPage>(new PNG::Panels::Information(png)), true);
        win->AddPanel(Pointer<TabPage>(new PNG::Panels::Chunks(png, win)), false);

        return true;
    }

    PLUGIN_EXPORT void RegisterPlugin([[maybe_unused]] Reference<GView::PluginRegistry> registry)
    {
        // static metadata of the plugin: no HDF vocabulary yet (see docs/source/hdf.rst)
    }

    PLUGIN_EXPORT void UpdateSettings(IniSection sect)
    {
        sect["Pattern"]     = "magic:89 50 4E 47 0D 0A 1A 0A";
        sect["Priority"]    = 1;
        sect["Description"] = "Portable Network Graphics image file (*.png)";
    }
}
