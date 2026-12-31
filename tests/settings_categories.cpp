#include "../tools/frontend/settings_pages.h"
#include <cassert>
#include <string_view>
#include <vector>
int main(){
 using namespace RetunedFrontend;
 std::vector<std::string_view> mobile;
#ifdef RETUNED_SWITCH_DEKO
 assert(!CategoryVisible(SettingsPage::Touch,false,true));
 assert(!CategoryVisible(SettingsPage::Advanced,false,false));
 assert(CategoryVisible(SettingsPage::General,false,false));
 return 0;
#endif
 for(const auto& category:SettingsCategories)if(CategoryVisible(category.Page,true,true))mobile.push_back(category.Label);
 const std::vector<std::string_view> expected{"General","Controls","Touch","Graphics","Audio","HUD","Quality of life",
 "Editor", "Progress", "Models",
#ifdef __ANDROID__
 "Saves",
#endif
 "About"
 };
 assert(mobile==expected);
 for(size_t i=0;i<SettingsCategories.size();++i)for(size_t j=i+1;j<SettingsCategories.size();++j){
  assert(SettingsCategories[i].Page!=SettingsCategories[j].Page);
  assert(std::string_view(SettingsCategories[i].Label)!=SettingsCategories[j].Label);
 }
 std::vector<std::string_view> television;
 for(const auto& category:SettingsCategories)if(CategoryVisible(category.Page,true,false))television.push_back(category.Label);
 assert((television==std::vector<std::string_view>{"General","Controls","Graphics","Audio","HUD","Quality of life",
 "Editor", "Progress", "Models",
#ifdef __ANDROID__
 "Saves",
#endif
 "About"
 }));
 assert(!CategoryVisible(SettingsPage::Touch,true,false));
 assert(CategoryVisible(SettingsPage::SaveStates,false,false));
 assert(!CategoryVisible(SettingsPage::Advanced,true,true));
}
