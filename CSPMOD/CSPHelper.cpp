#include "CSPHelper.h"
#include "AddressTable.h"
#include "CSPMOD.h"
#include "CspData.h"
#include "DUI/Dialog/About_Dlg.h"
#include "DUI/Dialog/ApplyEffects_Dlg.h"
#include "DUI/Dialog/CheckFunction_Dlg.h"
#include "ScriptAction_ApplyEffects.h"
#include "duilib/duilib.h"
#include <algorithm>
#ifdef CSPMOD_PRIVATE
#include "DUI/Dialog/ColWheelWnd.h"
#include "PaintColor.h"
#endif

namespace
{
struct MenuItem
{
    const wchar_t* name;
    void (*invoke)();
    bool (*isEnabled)() = nullptr;
    bool (*isVisible)() = nullptr;

    bool Enabled() const { return !isEnabled || isEnabled(); }
    bool Visible() const { return !isVisible || isVisible(); }
};

const MenuItem items[] = {
    {L"helperMenu_applyEffects", [] { ApplyEffects_Dlg::Start(); }, ScriptAction_ApplyEffects::IsEnabled},
    {L"helperMenu_checkFunctions", [] { CheckFunction_Dlg::ShowModalDlg(); }},
#ifdef CSPMOD_PRIVATE
    {L"helperMenu_colorWheel", [] { ColWheelWnd::ShowForm(); }, nullptr,
        [] { return CSPHelper::isProUser() && PaintColor::IsColorWheelAvailable(); }},
#endif
    {L"helperMenu_about", [] { About_Dlg::ShowModalDlg(); }},
#ifdef CSPMOD_PRIVATE
    {L"helperMenu_license", CSPHelper::ShowLicenseDialog, nullptr, [] { return !CSPHelper::isPaid(); }},
#endif
};


class HelperMenu final : public ui::Menu
{
public:
    explicit HelperMenu(HWND owner) : ui::Menu(nullptr), owner(owner) {}

protected:
    void OnInitWindow() override
    {
        // ui::Menu positions and activates the popup after creating its window.
        ::SetWindowLongPtrW(NativeWnd()->GetHWND(), GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));

        int32_t width = 0;
        for (const auto& item : items)
        {
            auto* control = static_cast<ui::MenuItem*>(FindControl(item.name));
            if (!control)
                continue;
            control->SetVisible(item.Visible());
            control->SetEnabled(item.Enabled());
            if (!control->IsVisible())
                continue;
            width = (std::max)(width, control->EstimateSize({9999, 9999}).cx.GetInt32());
            const auto* command = &item;
            control->AttachClick([command](const ui::EventArgs&) {
                if (command->Visible() && command->Enabled())
                    command->invoke();
                return true;
            });
        }
        for (const auto& item : items)
            if (auto* control = FindControl(item.name))
                control->SetFixedWidth(ui::UiFixedInt(width), true, false);
    }

    LRESULT OnWindowMessage(UINT message, WPARAM wParam, LPARAM lParam, bool& handled) override
    {
        // Capture prevents canvas hover from taking input while the menu is open.
        // A button press outside the popup still dismisses it.
        switch (message)
        {
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_XBUTTONDOWN:
        {
            RECT bounds{};
            POINT cursor{};
            if (::GetWindowRect(NativeWnd()->GetHWND(), &bounds) &&
                ::GetCursorPos(&cursor) && !::PtInRect(&bounds, cursor))
            {
                handled = true;
                CloseMenu();
                return 0;
            }
            break;
        }
        }
        return ui::Menu::OnWindowMessage(message, wParam, lParam, handled);
    }

    LRESULT OnMouseMoveMsg(const ui::UiPoint& point, uint32_t modifiers, bool fromNonClient,
        const ui::NativeMsg& message, bool& handled) override
    {
        // Duilib skips hover hit-testing while captured. The popup also keeps
        // capture between clicks, so update the row highlight in that case.
        if (IsCaptured() && !GetEventClick())
        {
            const auto* hovered = FindControl(point);
            for (const auto& item : items)
            {
                auto* row = FindControl(item.name);
                if (!row)
                    continue;
                if (row == hovered && row->IsEnabled() && row->GetState() == ui::kControlStateNormal)
                    row->SetState(ui::kControlStateHot);
                else if (row != hovered && row->IsHotState())
                    row->SetState(ui::kControlStateNormal);
            }
        }
        return ui::Menu::OnMouseMoveMsg(point, modifiers, fromNonClient, message, handled);
    }

    LRESULT OnMouseLButtonUpMsg(const ui::UiPoint& point, uint32_t modifiers,
        const ui::NativeMsg& message, bool& handled) override
    {
        const auto lifetime = GetWeakFlag();
        const LRESULT result = ui::Menu::OnMouseLButtonUpMsg(point, modifiers, message, handled);
        // Duilib releases capture on button-up, including clicks on inactive rows.
        if (!lifetime.expired() && ::GetForegroundWindow() == NativeWnd()->GetHWND())
            SetCapture();
        return result;
    }

private:
    const HWND owner;
};

void ShowMenu(POINT position)
{
    const auto owner = reinterpret_cast<HWND>(CspData::GetNativeWindowHandle());
    if (!owner || !IsWindowEnabled(owner) ||
        GetWindowThreadProcessId(owner, nullptr) != GetCurrentThreadId())
        return;

    auto* menu = new HelperMenu(owner);
    const auto lifetime = menu->GetWeakFlag();
    menu->SetSkinFolder(L"cspHelper_default");
    menu->ShowMenu(L"HelperMenu.xml", {position.x - 10, position.y + 4});
    if (!lifetime.expired() && ::GetForegroundWindow() == menu->NativeWnd()->GetHWND())
        menu->SetCapture();
}
}

void CSPHelper::Init()
{
    if (auto* entrance = AddressTable::GetAddress("CSPHelper_Entrance"))
        CSPMOD::Hook(entrance, OnClickEntrance, reinterpret_cast<void**>(&orig_OnClickEntrance));
}

bool CSPHelper::QueueMenu()
{
    POINT position{};
    if (!GetCursorPos(&position))
        return false;

    // Both the Help menu and the command bar can still be dispatching input.
    return ui::GlobalManager::Instance().Thread().PostTask(ui::kThreadUI,
        [position] { ShowMenu(position); }) != 0;
}

void CSPHelper::OnClickEntrance()
{
    QueueMenu();
}
