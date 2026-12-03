#include "CheckFunction_Dlg.h"
#include"CspData.h"
#include"DUI/CatDuiThread.h"

#include"TA_HSV.h"
#include"TA_ColorBalance.h"
#include"TA_ToneCurve.h"
#include"LevelsPreview.h"
#include"FreeTransform.h"
#include "SimplifyLayerPalette.h"
#include"TimeLapseExport.h"
#include"ScriptAction_ApplyEffects.h"
#include"AppSettings.h"
#ifdef CSPMOD_PRIVATE
#include "CSPHelper.h"
#include "OklabCurves.h"
#include "OklabHueSaturation.h"
#include "PaintColor.h"
#include "duilib/Image/ImageDecoder_SVG.h"
#include <cstdio>

namespace
{
class FeatureLockIcon final : public ui::Control
{
public:
    using Control::Control;

protected:
    void PaintBkImage(ui::IRender* render) override
    {
        const auto color = CspColorTable::GetContentColor();
        if (!image || color != imageColor)
        {
            char stroke[8];
            std::snprintf(stroke, sizeof(stroke), "#%06X", color & 0xffffffu);
            const std::string svg =
                R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><path d="M8 10V7a4 4 0 0 1 8 0v3M6 10h12a1 1 0 0 1 1 1v8a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1v-8a1 1 0 0 1 1-1Zm6 4v2" fill="none" stroke-width="1.8" stroke-linecap="round" stroke=")" +
                std::string(stroke) + R"("/></svg>)";
            ui::ImageDecodeParam params;
            params.m_pFileData = std::make_shared<std::vector<uint8_t>>(svg.begin(), svg.end());
            const auto decoded = ui::ImageDecoder_SVG().LoadImageData(params);
            image = decoded ? decoded->GetImageSvg() : nullptr;
            imageColor = color;
        }
        const auto position = GetPos();
        const int size = Dpi().GetScaleInt(24);
        const int x = (position.left + position.right - size) / 2;
        const int y = (position.top + position.bottom - size) / 2;
        if (const auto bitmap = image ? image->GetBitmap(ui::UiSize(size, size)) : nullptr)
            render->DrawImage(GetPaintRect(), bitmap.get(), ui::UiRect(x, y, x + size, y + size),
                ui::UiRect(0, 0, size, size), static_cast<uint8_t>(color >> 24));
    }

private:
    std::shared_ptr<ui::ISvgImage> image;
    uint32_t imageColor = 0;
};
}
#endif

ui::Control* CheckFunction_Dlg::CreateControl(const DString& controlClass)
{
    if (controlClass == L"FeatureLockIcon")
    {
#ifdef CSPMOD_PRIVATE
        return new FeatureLockIcon(this);
#else
        return new ui::Control(this);
#endif
    }
    return __super::CreateControl(controlClass);
}

void CheckFunction_Dlg::ShowModalDlg()
{
    //没有使用原始的domodal函数，所以需要new
    CheckFunction_Dlg* dialog = new CheckFunction_Dlg();
    dialog->DoModalNative(CspData::GetNativeWindowHandle());
    return;
}





CheckFunction_Dlg::CheckFunction_Dlg()
{

}

CheckFunction_Dlg::~CheckFunction_Dlg()
{
}

DString CheckFunction_Dlg::GetSkinFolder()
{
    return L"cspHelper_default";
}

DString CheckFunction_Dlg::GetSkinFile()
{
    return L"CheckFunction_Dlg.xml";
}



void CheckFunction_Dlg::OnInitWindow()
{
    __super::OnInitWindow();

#ifdef CSPMOD_PRIVATE
    const bool licensed = CSPHelper::isProUser();
    int visiblePaidRows = 0;
    const auto setPaidFeature = [this, licensed, &visiblePaidRows](const wchar_t* row, const wchar_t* check,
        const wchar_t* lock, bool supported) {
        FindControl(row)->SetVisible(supported);
        FindControl(check)->SetVisible(supported && licensed);
        FindControl(lock)->SetVisible(supported && !licensed);
        visiblePaidRows += supported;
    };
    setPaidFeature(L"row_colorWheel", L"supportedIcon_colorWheel", L"lockedIcon_colorWheel",
        licensed ? PaintColor::IsColorWheelAvailable() : PaintColor::IsColorWheelSupported());
    setPaidFeature(L"row_okHueSat", L"supportedIcon_okHueSat", L"lockedIcon_okHueSat",
        CustomAdjustmentLayer::SupportsCreation(OklabHueSaturation::Type));
    setPaidFeature(L"row_okCurves", L"supportedIcon_okCurves", L"lockedIcon_okCurves",
        CustomAdjustmentLayer::SupportsCreation(OklabCurves::Type));
    if (visiblePaidRows)
    {
        ui::UiRect bounds;
        GetWindowRect(bounds);
        const int rowHeight = Dpi().GetScaleInt(36) + Dpi().GetScaleInt(1);
        Resize(bounds.Width(), bounds.Height() + visiblePaidRows * rowHeight, true, false);
    }
#endif

    //寻找目标控件
    auto supportedIcon_hsv = static_cast<ui::Control*>(FindControl(L"supportedIcon_hsv"));
    auto supportedIcon_colorbalance = static_cast<ui::Control*>(FindControl(L"supportedIcon_colorbalance"));
    auto supportedIcon_tonecurve = static_cast<ui::Control*>(FindControl(L"supportedIcon_tonecurve"));
    auto supportedIcon_plugin_gaussblur = static_cast<ui::Control*>(FindControl(L"supportedIcon_plugin_gaussblur"));
    auto supportedIcon_plugin_motionblur = static_cast<ui::Control*>(FindControl(L"supportedIcon_plugin_motionblur"));
    auto supportedIcon_timelapseexport = static_cast<ui::Control*>(FindControl(L"supportedIcon_timelapseexport"));
    auto supportedIcon_applyeffects = static_cast<ui::Control*>(FindControl(L"supportedIcon_applyeffects"));
    auto supportedIcon_hideNavigatorViewIndicator = static_cast<ui::Control*>(FindControl(L"supportedIcon_hideNavigatorViewIndicator"));
    
    if (supportedIcon_hsv && TA_HSV::Available())supportedIcon_hsv->SetVisible(true);
    if (supportedIcon_colorbalance && TA_ColorBalance::Available())supportedIcon_colorbalance->SetVisible(true);
    if (supportedIcon_tonecurve && TA_ToneCurve::Available())supportedIcon_tonecurve->SetVisible(true);
    if (supportedIcon_plugin_gaussblur &&  CspData::GetStrData("SmoothFilter_GaussBlur",nullptr))
        supportedIcon_plugin_gaussblur->SetVisible(true);
    if (supportedIcon_plugin_motionblur && CspData::GetStrData("SmoothFilter_MotionBlur", nullptr))
        supportedIcon_plugin_motionblur->SetVisible(true);
    if (supportedIcon_timelapseexport && TimeLapseExport_hook::Available())supportedIcon_timelapseexport->SetVisible(true);
    if (supportedIcon_applyeffects && ScriptAction_ApplyEffects::Available())supportedIcon_applyeffects->SetVisible(true);
    if (supportedIcon_hideNavigatorViewIndicator && CspData::GetHideNavigatorViewIndicatorAvaliable())supportedIcon_hideNavigatorViewIndicator->SetVisible(true);



    //checkBox控件
    checkBox_hsv = static_cast<ui::CheckBox*>(FindControl(L"checkBox_hsv"));
    checkBox_colorbalance = static_cast<ui::CheckBox*>(FindControl(L"checkBox_colorbalance"));
    checkBox_tonecurve = static_cast<ui::CheckBox*>(FindControl(L"checkBox_tonecurve"));
    
    checkBox_timelapseexport = static_cast<ui::CheckBox*>(FindControl(L"checkBox_timelapseexport"));
    checkBox_applyeffects = static_cast<ui::CheckBox*>(FindControl(L"checkBox_applyeffects"));

    checkBox_hideNavigatorViewIndicator= static_cast<ui::CheckBox*>(FindControl(L"checkBox_hideNavigatorViewIndicator"));
    //设置主题
    if (CspColorTable::GetTheme() == CspColorTable::Light)
    {
        checkBox_hsv->SetClass(L"CF_Checkbox_light");
        checkBox_colorbalance->SetClass(L"CF_Checkbox_light");
        checkBox_tonecurve->SetClass(L"CF_Checkbox_light");

        checkBox_timelapseexport->SetClass(L"CF_Checkbox_light");
        checkBox_applyeffects->SetClass(L"CF_Checkbox_light");
        checkBox_hideNavigatorViewIndicator->SetClass(L"CF_Checkbox_light");
    }
    //设置可见性
    {
        if(!TA_HSV::Available())checkBox_hsv->SetVisible(false);
        if (!TA_ColorBalance::Available())checkBox_colorbalance->SetVisible(false);
        if (!TA_ToneCurve::Available()) checkBox_tonecurve->SetVisible(false);
        if (!TimeLapseExport_hook::Available())checkBox_timelapseexport->SetVisible(false);
        if (!ScriptAction_ApplyEffects::Available())checkBox_applyeffects->SetVisible(false);
        if (!CspData::GetHideNavigatorViewIndicatorAvaliable())checkBox_hideNavigatorViewIndicator->SetVisible(false);
    }
    
    checkBox_hsv->SetSelected(AppSettings::GetFunctionEnableHSV());
    checkBox_colorbalance->SetSelected(AppSettings::GetFunctionEnableColorBalance());
    checkBox_tonecurve->SetSelected(AppSettings::GetFunctionEnableToneCurve());
    checkBox_timelapseexport->SetSelected(AppSettings::GetFunctionEnableTimeLapseExport());
    checkBox_applyeffects->SetSelected(AppSettings::GetFunctionEnableScript_ApplyEffects());
    checkBox_hideNavigatorViewIndicator->SetSelected(AppSettings::GetFunctionEnableHideNavigatorViewIndicator());
    //设置回调
    checkBox_hsv->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_colorbalance->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_tonecurve->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_timelapseexport->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_applyeffects->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_hideNavigatorViewIndicator->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    
    checkBox_hsv->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_colorbalance->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_tonecurve->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_timelapseexport->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_applyeffects->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
    checkBox_hideNavigatorViewIndicator->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));

    const auto initFeatureCheckbox = [this](const wchar_t* checkboxName, const wchar_t* iconName,
        bool available, bool selected) {
        if (auto* icon = FindControl(iconName))
            icon->SetVisible(available);
        auto* checkbox = static_cast<ui::CheckBox*>(FindControl(checkboxName));
        if (checkbox)
        {
            if (CspColorTable::GetTheme() == CspColorTable::Light)
                checkbox->SetClass(L"CF_Checkbox_light");
            checkbox->SetVisible(available);
            checkbox->SetSelected(selected);
            checkbox->AttachSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
            checkbox->AttachUnSelect(UiBind(&CheckFunction_Dlg::OnCheckBoxClick, this, std::placeholders::_1));
        }
        return checkbox;
    };
    checkBox_levels = initFeatureCheckbox(L"checkBox_levels", L"supportedIcon_levels",
        LevelsPreview::Available(), AppSettings::GetFunctionEnableLevelsPreview());
    checkBox_freetransform = initFeatureCheckbox(L"checkBox_freetransform", L"supportedIcon_freetransform",
        FreeTransform::Available(), AppSettings::GetFunctionEnableFreeTransformPreview());
    checkBox_simplifyLayerPalette = initFeatureCheckbox(L"checkBox_simplifyLayerPalette",
        L"supportedIcon_simplifyLayerPalette", SimplifyLayerPalette::Available(),
        AppSettings::GetFunctionEnableSimplifyLayerPalette());


    //其他UI控件
    ui::Button* pBtn_Close = static_cast<ui::Button*>(FindControl(L"btn_Close"));
    if (pBtn_Close)
    {
        pBtn_Close->AttachClick(UiBind(&CheckFunction_Dlg::OnButtonClick, this, std::placeholders::_1));
    }
}

bool CheckFunction_Dlg::OnButtonClick(const ui::EventArgs& args)
{
    DString controlName = args.GetSender()->GetName();
    if (controlName == L"btn_Close" || controlName == L"btn_Cancel")
    {
        this->CloseWnd();
        return true;
    }
    return true;
}

bool CheckFunction_Dlg::OnCheckBoxClick(const ui::EventArgs& args)
{
    if (args.GetSender() == checkBox_hsv)
    {
        AppSettings::SetFunctionEnableHSV(checkBox_hsv->IsSelected());
        return true;
    }
    if (args.GetSender() == checkBox_colorbalance)
    {
        AppSettings::SetFunctionEnableColorBalance(checkBox_colorbalance->IsSelected());
        return true;
    }
    if (args.GetSender() == checkBox_tonecurve)
    {
        AppSettings::SetFunctionEnableToneCurve(checkBox_tonecurve->IsSelected());
        return true;
    }
    if (checkBox_levels && args.GetSender() == checkBox_levels)
    {
        AppSettings::SetFunctionEnableLevelsPreview(checkBox_levels->IsSelected());
        return true;
    }
    if (checkBox_freetransform && args.GetSender() == checkBox_freetransform)
    {
        AppSettings::SetFunctionEnableFreeTransformPreview(checkBox_freetransform->IsSelected());
        return true;
    }
    if (checkBox_simplifyLayerPalette && args.GetSender() == checkBox_simplifyLayerPalette)
    {
        AppSettings::SetFunctionEnableSimplifyLayerPalette(checkBox_simplifyLayerPalette->IsSelected());
        return true;
    }
    if (args.GetSender() == checkBox_timelapseexport)
    {
        AppSettings::SetFunctionEnableTimeLapseExport(checkBox_timelapseexport->IsSelected());
        return true;
    }
    if (args.GetSender() == checkBox_applyeffects)
    {
        AppSettings::SetFunctionEnableScript_ApplyEffects(checkBox_applyeffects->IsSelected());
         return true;
    }
    if (args.GetSender() == checkBox_hideNavigatorViewIndicator)
    {
        AppSettings::SetFunctionEnableHideNavigatorViewIndicator(checkBox_hideNavigatorViewIndicator->IsSelected());
         return true;
    }
    

    return true;
}
