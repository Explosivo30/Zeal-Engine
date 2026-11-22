#include "Validation.h"
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool condition,const char* message) {
    if(!condition)throw std::runtime_error(std::string("Buy menu: ")+message);
}
}
BuyInputValidation::BuyInputValidation(Editor& e,const std::filesystem::path& root,GLFWwindow* w):
    editor(e),original(e.scene),sector(Scene::Load(root/"Assets/Scenes/Sector09_Entrenamiento.zealscene")),
    camera(e.camera),selection(e.selected),window(w){}
void BuyInputValidation::BeforeFrame(int frame) {
    auto& io=ImGui::GetIO();
    if(frame==0){editor.scene=sector;editor.AttachWindow(nullptr);editor.StartPlay();}
    if(frame==2) {
        const auto o=editor.ViewportOrigin(),s=editor.ViewportSize();
        io.AddMousePosEvent(o.x+s.x*.5f,o.y+s.y*.5f);io.AddMouseButtonEvent(0,true);
    }
    if(frame==3)io.AddMouseButtonEvent(0,false);
    if(frame==6||frame==32||frame==50)io.AddKeyEvent(ImGuiKey_B,true);
    if(frame==7||frame==33||frame==51)io.AddKeyEvent(ImGuiKey_B,false);
    if(frame==10||frame==22)io.AddKeyEvent(ImGuiKey_1,true);
    if(frame==11||frame==23)io.AddKeyEvent(ImGuiKey_1,false);
    if(frame==19||frame==60)io.AddKeyEvent(ImGuiKey_0,true);
    if(frame==20||frame==61)io.AddKeyEvent(ImGuiKey_0,false);
    if(frame==20)io.AddKeyEvent(ImGuiKey_3,true);
    if(frame==21)io.AddKeyEvent(ImGuiKey_3,false);
    if(frame==12||frame==17||frame==26) {
        auto* menu=ImGui::FindWindowByName("Buy###BuyMenu");Check(menu&&menu->WasActive,"Buy menu is visible");
        const float scale=menu->Size.x/700.f;
        // Mouse purchase and refund complement the classic numbered navigation.
        // Transactions are still checked against the independent session state.
        const float x=frame==26?menu->Size.x-79*scale:116.5f*scale;
        const float y=frame==26?menu->Size.y-89*scale:63*scale;
        io.AddMousePosEvent(menu->Pos.x+x,menu->Pos.y+y);
        io.AddMouseButtonEvent(0,true);
    }
    if(frame==13||frame==18||frame==27)io.AddMouseButtonEvent(0,false);
    if(frame==36)io.AddKeyEvent(ImGuiKey_W,true);if(frame==45)io.AddKeyEvent(ImGuiKey_W,false);
    if(frame==54)io.AddKeyEvent(ImGuiKey_Escape,true);if(frame==55)io.AddKeyEvent(ImGuiKey_Escape,false);
    if(frame==58)io.AddKeyEvent(ImGuiKey_B,true);if(frame==59)io.AddKeyEvent(ImGuiKey_B,false);
    if(frame==62)io.AddKeyEvent(ImGuiKey_B,true);if(frame==63)io.AddKeyEvent(ImGuiKey_B,false);
    if(frame==64)editor.StopPlay(); // Also close a still-open modal safely.
    if(frame==66)editor.StartPlay();
    if(frame==70)editor.StopPlay();
}
void BuyInputValidation::AfterFrame(int frame) {
    const auto* session=editor.Purchases();auto& io=ImGui::GetIO();
    if(frame==4)Check(editor.HasPlayer()&&session,"Play starts the buy session and player");
    if(frame==9) {
        Check(editor.IsBuyMenuOpen()&&!(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"B opens the menu and releases the cursor");
        released=editor.Player()->Feet();io.AddKeyEvent(ImGuiKey_W,true);
    }
    if(frame==11){
        io.AddKeyEvent(ImGuiKey_W,false);Check(glm::length(editor.Player()->Feet()-released)<.03f,"The menu blocks movement");
        Check(session->Inventory().empty(),"Selecting a category does not buy an item on the same keypress");
    }
    if(frame==15||frame==20)Check(session->Owns("plasma")&&session->Inventory().size()==1&&
        session->Money()==session->Catalog().startingMoney-session->Catalog().Find("plasma")->price,"Clicking purchases an item and prevents duplicates");
    if(frame==24)Check(session->Owns("carbine")&&session->Inventory().size()==2,"0 goes back, 3 opens rifles and 1 buys a carbine");
    if(frame==29)Check(session->Inventory().empty()&&session->Money()==session->Catalog().startingMoney,"Refund All refunds the entire loadout");
    if(frame==34){Check(!editor.IsBuyMenuOpen()&&(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"B closes the menu and restores controls");released=editor.Player()->Feet();}
    if(frame==47)Check(glm::length(editor.Player()->Feet()-released)>.1f,"The player can move again");
    if(frame==56)Check(!editor.IsBuyMenuOpen()&&(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"Escape closes the menu and restores controls");
    if(frame==61)Check(!editor.IsBuyMenuOpen()&&(io.ConfigFlags&ImGuiConfigFlags_NoMouse),"0 at the root closes the menu and restores controls");
    if(frame==65)Check(!editor.IsPlaying()&&!session&&!ImGui::IsPopupOpen("",ImGuiPopupFlags_AnyPopupId),"Stop clears the buy session and modal");
    if(frame==68)Check(session&&session->Inventory().empty()&&session->Money()==session->Catalog().startingMoney,"Play starts a new buy session");
    if(frame==72) {
        Check(editor.scene.objects.size()==sector.objects.size(),"Purchases do not add objects to the map");
        editor.scene=original;editor.camera=camera;editor.selected=selection;editor.AttachWindow(window);
        std::cout<<"PASS: Buy menu, number keys, click to buy, refunds, Escape and Play/Stop.\n";
    }
}
