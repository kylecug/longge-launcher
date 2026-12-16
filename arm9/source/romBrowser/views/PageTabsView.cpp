#include "common.h"
#include <string.h>
#include "gui/GraphicsContext.h"
#include "gui/Alignment.h"
#include "gui/Render2D.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "core/mini-printf.h"
#include "../viewModels/RomBrowserAppBarViewModel.h"
#include "PageTabsView.h"

static const char* const kPageNames[(int)BrowserPage::Count] =
    { "Favorites", "NDS SD", "GBA SD", "GBA NOR" };

PageTabsView::PageTabsView(RomBrowserAppBarViewModel* viewModel,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _viewModel(viewModel), _materialColorScheme(materialColorScheme)
{
    // 256 px wide, in the 32 px cells of a sprite label
    _label = Label2DView::CreateShared(256, 16, 64, fontRepository->GetFont(FontType::Medium7_5));
    _label->SetHorizontalAlignment(Alignment::Center);
    _label->SetText("");
    AddChildTail(_label.GetPointer());
}

void PageTabsView::Update()
{
    const BrowserPage current = _viewModel->GetPage();
    const bool marking = _viewModel->IsMultiSelect() || _viewModel->GetMarkedCount() != 0;
    const u32 marked = _viewModel->GetMarkedCount();
    u32 key = (u32)current | (marking ? 0x100u : 0) | (marked << 16);
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        if (_viewModel->IsPageAvailable((BrowserPage)i))
            key |= 0x1000u << i;
    }
    if (key != _textKey)
    {
        _textKey = key;
        _text[0] = 0;
        size_t used = 0;
        for (int i = 0; i < (int)BrowserPage::Count; i++)
        {
            if (!_viewModel->IsPageAvailable((BrowserPage)i))
                continue;
            const bool active = (BrowserPage)i == current;
            int written = mini_snprintf(_text + used, sizeof(_text) - used, active ? "%s[%s]" : "%s%s",
                used ? "   " : "", kPageNames[i]);
            if (written > 0)
                used += (size_t)written;
        }
        if (marking)
            mini_snprintf(_text + used, sizeof(_text) - used, "   %d marked", (int)marked);
        _label->SetText(_text);
    }
    // two lines down: the palette of a sprite that starts on the first line is not loaded in
    // time, which left a row of colored dots there
    _label->SetPosition(0, _position.y + 2);
    ViewContainer::Update();
}

void PageTabsView::Draw(GraphicsContext& graphicsContext)
{
    const auto& scheme = *_materialColorScheme;
    _label->SetBackgroundColor(Render2D::GroundAt(HEIGHT / 2, scheme.inverseOnSurface));
    _label->SetForegroundColor(scheme.primary);
    _label->Draw(graphicsContext);
}
