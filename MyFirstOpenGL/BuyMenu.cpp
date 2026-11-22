#include "BuyMenu.h"
#include "Scene.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace {
constexpr ImU32 Gold=IM_COL32(201,184,116,255),Bright=IM_COL32(232,215,151,255);
constexpr ImU32 Muted=IM_COL32(154,153,127,255),Red=IM_COL32(222,139,112,255);
constexpr ImU32 Border=IM_COL32(100,103,94,190);
constexpr float ThumbnailAspect=512.f/176.f;
ImVec2 Add(ImVec2 a,float x,float y) { return {a.x+x,a.y+y}; }
void Text(ImDrawList& draw,ImVec2 position,const std::string& text,ImU32 color,float size) {
    draw.AddText(ImGui::GetFont(),size,position,color,text.c_str());
}
float TextWidth(const std::string& text,float size) {
    return ImGui::GetFont()->CalcTextSizeA(size,10000,0,text.c_str()).x;
}
void RightText(ImDrawList& draw,ImVec2 right,const std::string& text,ImU32 color,float size) {
    Text(draw,Add(right,-TextWidth(text,size),0),text,color,size);
}
float WrappedText(ImDrawList& draw,ImVec2 position,const std::string& text,ImU32 color,float size,float width) {
    draw.AddText(ImGui::GetFont(),size,position,color,text.c_str(),nullptr,width);
    return ImGui::GetFont()->CalcTextSizeA(size,10000,width,text.c_str()).y;
}
std::string Money(int amount) { return "$"+std::to_string(amount); }
std::string Numbered(size_t index,const std::string& name) {
    return (index<9?std::to_string(index+1)+"  ":"   ")+name;
}
// Mouse and ImGui navigation use the same controls as the numbered menu.
bool Option(const char* id,const std::string& label,ImVec2 position,ImVec2 size,float scale,
            bool selected=false,bool enabled=true,bool* hovered=nullptr) {
    ImGui::SetCursorScreenPos(position);ImGui::BeginDisabled(!enabled);
    const bool clicked=ImGui::InvisibleButton(id,size,ImGuiButtonFlags_EnableNav);
    const bool active=ImGui::IsItemHovered()||(ImGui::IsItemFocused()&&ImGui::GetIO().NavVisible);
    if(hovered)*hovered=active;
    auto& draw=*ImGui::GetWindowDrawList();
    if(active||selected) {
        draw.AddRectFilled(position,Add(position,size.x,size.y),IM_COL32(53,54,42,135));
        draw.AddRect(position,Add(position,size.x,size.y),Border);
    }
    const float fontSize=13*scale;
    draw.PushClipRect(Add(position,5*scale,0),Add(position,size.x-5*scale,size.y),true);
    Text(draw,Add(position,8*scale,(size.y-fontSize)*.5f-1),label,
         !enabled?Muted:active||selected?Bright:Gold,fontSize);
    draw.PopClipRect();
    if(active&&TextWidth(label,fontSize)>size.x-16*scale)ImGui::SetTooltip("%s",label.c_str());
    ImGui::EndDisabled();return clicked;
}
int PressedNumber() {
    if(ImGui::GetIO().WantTextInput)return -1;
    for(int number=0;number<=9;++number)
        if(ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0+number),false)||
           ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_Keypad0+number),false))return number;
    return -1;
}
}
BuyMenu::BuyMenu(BuySession& s,AssetManager& a):session(s),assets(a) {
    for(const auto& item:session.Catalog().items) {
        const auto object=Scene::LoadPrefab(assets.Path(item.prefab));
        for(const auto& path:{object.mesh,object.texture,item.thumbnail})
            if(path.empty()||!std::filesystem::is_regular_file(assets.Path(path)))
                throw std::runtime_error("Missing shop asset: "+path);
    }
    inspected=session.Catalog().items.front().id;
}
void BuyMenu::ChooseCategory(const ShopCategory& value) {
    category=value.id;
    for(const auto& item:session.Catalog().items)if(item.category==category){inspected=item.id;break;}
}
void BuyMenu::Back() {
    if(category.empty())Close();else category.clear();
}
void BuyMenu::HandleNumbers() {
    const int number=PressedNumber();if(number<0)return;
    if(number==0){Back();return;}
    const auto& catalog=session.Catalog();
    if(category.empty()) {
        if(static_cast<size_t>(number)<=catalog.categories.size())ChooseCategory(catalog.categories[number-1]);
    } else {
        int index=0;
        for(const auto& item:catalog.items)if(item.category==category&&++index==number){Purchase(item);break;}
    }
}
void BuyMenu::Purchase(const ShopItem& item) {
    inspected=item.id;
    if(session.Owns(item.id)) {
        session.Equip(item.id);feedback="Equipped: "+item.name;feedbackError=false;
    } else {
        const auto result=session.Buy(item.id);feedbackError=result!=PurchaseResult::Ready;
        feedback=feedbackError?PurchaseMessage(result):"Purchased: "+item.name;
    }
}
void BuyMenu::Details(const ShopItem& item,ImVec2 position,ImVec2 size,float scale) {
    auto& draw=*ImGui::GetWindowDrawList();
    Text(draw,position,item.name,Bright,14*scale);
    const float imageY=25*scale,imageHeight=126*scale;
    draw.AddRectFilled(Add(position,0,imageY),Add(position,size.x,imageY+imageHeight),IM_COL32(0,0,0,84));
    draw.AddRect(Add(position,0,imageY),Add(position,size.x,imageY+imageHeight),Border);
    const float imageWidth=std::min(size.x-18*scale,(imageHeight-14*scale)*ThumbnailAspect);
    const float height=imageWidth/ThumbnailAspect;
    const float x=(size.x-imageWidth)*.5f,y=imageY+(imageHeight-height)*.5f;
    draw.AddImage(static_cast<ImTextureID>(assets.GetTexture(item.thumbnail,false)),Add(position,x,y),Add(position,x+imageWidth,y+height));
    const auto* slot=session.Catalog().Slot(item.slot);
    const float infoY=163*scale;
    Text(draw,Add(position,0,infoY),"PRICE",Muted,11*scale);
    Text(draw,Add(position,93*scale,infoY),Money(item.price),Gold,12*scale);
    Text(draw,Add(position,0,infoY+20*scale),"SLOT",Muted,11*scale);
    Text(draw,Add(position,93*scale,infoY+20*scale),slot?slot->name:"",Gold,12*scale);
    const bool owned=session.Owns(item.id);const auto result=session.CanBuy(item.id);
    const std::string state=owned?"In loadout":result==PurchaseResult::Ready?"Available":PurchaseMessage(result);
    const float actionY=size.y-27*scale;
    const float stateHeight=ImGui::GetFont()->CalcTextSizeA(11*scale,10000,size.x,state.c_str()).y;
    const float stateY=actionY-9*scale-stateHeight;
    const float descriptionY=infoY+45*scale;
    ImGui::SetCursorScreenPos(Add(position,0,descriptionY));
    // Longer catalogue descriptions scroll independently of the purchase controls.
    if(ImGui::BeginChild("Description",{size.x,std::max(1.f,stateY-descriptionY-12*scale)},
                         ImGuiChildFlags_None,ImGuiWindowFlags_NoBackground)) {
        const float width=ImGui::GetContentRegionAvail().x;
        const float height=WrappedText(*ImGui::GetWindowDrawList(),ImGui::GetCursorScreenPos(),item.description,Muted,12*scale,width);
        ImGui::Dummy({width,height});
    }
    ImGui::EndChild();
    WrappedText(draw,Add(position,0,stateY),state,!owned&&result!=PurchaseResult::Ready?Red:Muted,11*scale,size.x);
    const float gap=9*scale,buttonWidth=(size.x-gap)*.5f;
    if(Option(owned?"Seleccionar":"Comprar",owned?"Equip":"Buy",Add(position,0,actionY),
              {buttonWidth,27*scale},scale,false,owned||result==PurchaseResult::Ready))Purchase(item);
    if(Option("Reembolsar","Refund",Add(position,buttonWidth+gap,actionY),
              {buttonWidth,27*scale},scale,false,owned)) {
        const auto refund=session.Refund(item.id);feedbackError=refund!=PurchaseResult::Ready;
        feedback=feedbackError?PurchaseMessage(refund):"Refunded: "+item.name;
    }
}
void BuyMenu::Loadout(ImVec2 position,ImVec2 size,float scale) {
    auto& draw=*ImGui::GetWindowDrawList();const auto& catalog=session.Catalog();
    draw.AddLine(position,Add(position,size.x,0),Border);
    Text(draw,Add(position,0,11*scale),"YOUR LOADOUT",Muted,10*scale);
    if(Option("Reembolsar todo","Refund all",Add(position,size.x-130*scale,5*scale),
              {130*scale,24*scale},scale,false,!session.Inventory().empty())) {
        session.RefundAll();feedback="Unused equipment refunded";feedbackError=false;
    }
    const float slotWidth=size.x/static_cast<float>(catalog.slots.size());
    for(size_t i=0;i<catalog.slots.size();++i) {
        const auto& slot=catalog.slots[i];const auto start=Add(position,i*slotWidth,34*scale);
        const ShopItem* item=nullptr;
        for(const auto& owned:session.Inventory()) {
            const auto* candidate=catalog.Find(owned.id);
            if(candidate&&candidate->slot==slot.id){item=candidate;break;}
        }
        Text(draw,start,slot.name,Muted,10*scale);
        Text(draw,Add(start,0,16*scale),item?item->name:"Empty",item?Gold:Muted,11*scale);
    }
    const std::string message=feedback.empty()?"1 - 9 Select     0 Back":feedback;
    draw.PushClipRect(Add(position,0,size.y-21*scale),Add(position,size.x-105*scale,size.y),true);
    Text(draw,Add(position,0,size.y-21*scale),message,feedbackError?Red:Muted,11*scale);
    draw.PopClipRect();
    RightText(draw,Add(position,size.x,size.y-21*scale),"B / Esc Close",Muted,10*scale);
}
void BuyMenu::Draw() {
    ImFont* classicFont=nullptr;
    for(auto* font:ImGui::GetIO().Fonts->Fonts)
        if(std::strcmp(font->GetDebugName(),"BuyClassic")==0){classicFont=font;break;}
    if(classicFont)ImGui::PushFont(classicFont);
    if(open&&!ImGui::IsPopupOpen("Buy###BuyMenu"))ImGui::OpenPopup("Buy###BuyMenu");
    const auto* viewport=ImGui::GetMainViewport();
    const float scale=std::clamp(std::min(viewport->WorkSize.x/1280.f,viewport->WorkSize.y/800.f),.9f,1.12f);
    const ImVec2 size(700*scale,470*scale);
    const ImVec2 position(viewport->WorkPos.x+(viewport->WorkSize.x-size.x)*.5f,
                          viewport->WorkPos.y+(viewport->WorkSize.y-size.y)*.5f);
    ImGui::SetNextWindowPos(position);ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,1);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
    ImGui::PushStyleColor(ImGuiCol_PopupBg,{.006f,.009f,.006f,.79f});
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_Border,{.39f,.40f,.37f,.75f});
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg,{0,0,0,0});
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab,{.30f,.31f,.27f,.75f});
    const auto flags=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|
        ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse;
    if(ImGui::BeginPopupModal("Buy###BuyMenu",nullptr,flags)) {
        if(open)HandleNumbers();
        if(!open)ImGui::CloseCurrentPopup();
        else {
            const auto origin=ImGui::GetWindowPos();auto& draw=*ImGui::GetWindowDrawList();const auto& catalog=session.Catalog();
            std::string title="BUY MENU";
            for(const auto& value:catalog.categories)if(value.id==category){title="BUY - "+value.name;break;}
            draw.AddRectFilled(origin,Add(origin,size.x,34*scale),IM_COL32(0,0,0,100));
            draw.AddLine(Add(origin,0,34*scale),Add(origin,size.x,34*scale),Border);
            Text(draw,Add(origin,14*scale,10*scale),title,Bright,13*scale);
            RightText(draw,Add(origin,size.x-14*scale,10*scale),Money(session.Money()),Gold,13*scale);
            const float pad=14*scale,leftWidth=205*scale,bodyTop=47*scale;
            const float footerTop=size.y-106*scale,bodyHeight=footerTop-bodyTop-16*scale;
            const float rightX=245*scale,rightWidth=size.x-rightX-pad;
            draw.AddLine(Add(origin,232*scale,47*scale),Add(origin,232*scale,footerTop-13*scale),Border);
            ImGui::SetCursorScreenPos(Add(origin,pad,bodyTop));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{0,0});
            if(ImGui::BeginChild("Weapons",{leftWidth,bodyHeight-38*scale},ImGuiChildFlags_None,ImGuiWindowFlags_NoBackground)) {
                size_t index=0;
                if(category.empty()) {
                    for(const auto& value:catalog.categories) {
                        ImGui::PushID(value.id.c_str());bool hovered=false;
                        const bool clicked=Option("Category",Numbered(index++,value.name),ImGui::GetCursorScreenPos(),
                                                  {ImGui::GetContentRegionAvail().x,32*scale},scale,false,true,&hovered);
                        if(hovered)for(const auto& item:catalog.items)if(item.category==value.id){inspected=item.id;break;}
                        if(clicked)ChooseCategory(value);
                        ImGui::PopID();
                    }
                } else {
                    for(const auto& item:catalog.items)if(item.category==category) {
                        ImGui::PushID(item.id.c_str());bool hovered=false;
                        const bool clicked=Option("Buy",Numbered(index++,item.name),ImGui::GetCursorScreenPos(),
                                                  {ImGui::GetContentRegionAvail().x,32*scale},scale,inspected==item.id,true,&hovered);
                        if(hovered)inspected=item.id;
                        if(clicked)Purchase(item);
                        ImGui::PopID();
                    }
                }
            }
            ImGui::EndChild();ImGui::PopStyleVar();
            if(Option("Back",category.empty()?"0  EXIT":"0  BACK",Add(origin,pad,bodyTop+bodyHeight-28*scale),
                      {leftWidth,28*scale},scale))Back();
            if(const auto* item=catalog.Find(inspected))Details(*item,Add(origin,rightX,bodyTop),{rightWidth,bodyHeight},scale);
            Loadout(Add(origin,pad,footerTop),{size.x-2*pad,94*scale},scale);
            if(!open)ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(5);ImGui::PopStyleVar(3);
    if(classicFont)ImGui::PopFont();
}
void BuyMenu::DrawHUD(ImDrawList& draw,ImVec2 origin,ImVec2 size) const {
    const auto bottom=Add(origin,18,size.y-58);
    draw.AddRectFilled(Add(bottom,-7,-4),Add(bottom,140,46),IM_COL32(0,0,0,145));
    Text(draw,bottom,Money(session.Money()),Gold,20);
    Text(draw,Add(bottom,0,26),"B  BUY",Muted,11);
    const auto* active=session.Catalog().Find(session.ActiveItem());
    const auto right=Add(origin,size.x-18,size.y-56);
    const auto label=active?active->name:"No weapon equipped";
    const char* controls="1 Primary   2 Sidearm   3 Grenade";
    const float width=std::max(TextWidth(label,14),TextWidth(controls,11));
    draw.AddRectFilled(Add(right,-width-7,-4),Add(right,7,44),IM_COL32(0,0,0,145));
    RightText(draw,right,label,Gold,14);
    RightText(draw,Add(right,0,24),controls,Muted,11);
}
