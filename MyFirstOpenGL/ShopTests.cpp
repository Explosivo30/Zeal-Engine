#include "Shop.h"
#include <json.hpp>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool condition,const char* message) {
    if(!condition)throw std::runtime_error(std::string("Purchase: ")+message);
}
void Conserved(const BuySession& session) {
    int value=session.Money();
    for(const auto& owned:session.Inventory())value+=session.Catalog().Find(owned.id)->price;
    Check(value==session.Catalog().startingMoney&&session.Money()>=0,"Balance and inventory retain their combined value");
}
}
void RunShopTests(const std::filesystem::path& root,const std::filesystem::path& output) {
    const auto catalog=ShopCatalog::Load(root/"Assets/Game/BuyCatalog.json");
    BuySession session(catalog);const auto budget=session.Money();
    Check(session.Buy("not_an_item")==PurchaseResult::UnknownItem,"Unknown IDs are rejected");
    Check(!session.Equip("carbine"),"Unowned items cannot be equipped");
    Check(session.Buy("plasma")==PurchaseResult::Ready,"Pistol purchase succeeds");
    Check(session.Money()==budget-catalog.Find("plasma")->price,"The exact price is deducted");
    const auto after=session.Money();
    Check(session.Buy("plasma")==PurchaseResult::AlreadyOwned&&session.Money()==after,"Double-clicking does not buy duplicates");
    Check(session.Buy("carbine")==PurchaseResult::Ready,"Primary weapon purchase succeeds");
    Check(session.Buy("aa12")==PurchaseResult::SlotFull,"Rifles and shotguns share a slot");
    Check(session.Buy("grenade")==PurchaseResult::Ready,"Grenades have a separate slot");Conserved(session);
    Check(session.EquipSlot("secondary")&&session.ActiveItem()=="plasma","Selecting a slot equips its item");
    session.MarkUsed("plasma");
    Check(session.Refund("plasma")==PurchaseResult::Used,"Used items cannot be refunded");
    session.RefundAll();
    Check(session.Inventory().size()==1&&session.Owns("plasma"),"Refund All retains used items");Conserved(session);
    Check(session.ActiveItem()=="plasma","Selection remains valid after a refund");
    Check(session.Refund("carbine")==PurchaseResult::NotOwned,"An item cannot be refunded twice");Conserved(session);
    BuySession training(catalog);
    for(int i=0;i<100;++i) {
        Check(training.Buy("mossberg")==PurchaseResult::Ready,"Repurchase succeeds after a refund");
        Check(training.Refund("mossberg")==PurchaseResult::Ready,"Refund restores the full price");Conserved(training);
    }
    Check(training.Money()==budget&&training.ActiveItem().empty(),"No weapons or extra money remain");
    auto poor=catalog;poor.startingMoney=0;BuySession noMoney(std::move(poor));
    Check(noMoney.Buy("plasma")==PurchaseResult::InsufficientFunds&&noMoney.Inventory().empty(),"Insufficient funds leave inventory unchanged");
    // Exercise malformed authoring data independently of the UI.
    auto invalid=nlohmann::json::parse(std::ifstream(root/"Assets/Game/BuyCatalog.json"));
    const auto fixture=output/"invalid-shop.json";
    const auto reject=[&](const nlohmann::json& data) {
        {std::ofstream file(fixture);file<<data;}
        bool rejected=false;try{ShopCatalog::Load(fixture);}catch(const std::exception&){rejected=true;}
        Check(rejected,"Invalid catalogs are rejected");
    };
    auto data=invalid;data["items"][0]["price"]=-100;reject(data);
    data=invalid;data["items"][0]["price"]=100.5;reject(data);
    data=invalid;data["items"].push_back(data["items"][0]);reject(data);
    data=invalid;data["items"][0]["slot"]="missing";reject(data);
    data=invalid;data["items"][0]["prefab"]="../outside.prefab";reject(data);
    std::cout<<"PASS: Catalog, balance, inventory, slots, selection, refunds and invalid data.\n";
}
