#include "first_run.h"
#include "game_handoff.h"
#include "rom_picker.h"
#include "preparation_version.h"
#include "macos_profile.h"
#include <SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_sdl2.h>
#include <imgui_impl_opengl3.h>
#include <nlohmann/json.hpp>
#include "fast/oot3d/retuned_interface_font.h"
#include "fast/oot3d/retuned_artwork.h"
#include "fast/oot3d/retuned_frontend_state.h"
#include "fast/oot3d/retuned_blue_style.h"
#include "fast/oot3d/retuned_startup_layout.h"
#include <stb_image.h>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#if defined(__APPLE__)
#include <OpenGL/gl3.h>
#include <mach-o/dyld.h>
#else
#include <GL/glew.h>
#endif
#if defined(_WIN32)
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace {
using Path = std::filesystem::path;
using Json = nlohmann::json;
Path preparationProfile;
Path preparationKit;
bool preparationRequested=false;
bool playerModelsRequested=false;
bool portableRequested=false;
RetunedSetup::GameHandoff gameHandoff;
std::string Text(const Path& path) { auto s=path.u8string();return {s.begin(),s.end()}; }
Path FromText(const std::string& s) {return Path(std::u8string(s.begin(),s.end()));}
Json Read(const Path& p) {std::ifstream f(p);return Json::parse(f);}
using RetunedSetup::PreparedIdentityMatches;
Path ExecutablePath();
Path DefaultRoot() {
#if defined(_WIN32)
    const auto portable=ExecutablePath().parent_path()/"user";
    if(std::filesystem::is_regular_file(portable/"portable.json"))return portable;
    const char* base=std::getenv("LOCALAPPDATA");
    if(!base)throw std::runtime_error("Windows app data directory is unavailable");
    return FromText(base)/"Ocarina ReTuned";
#elif defined(__APPLE__)
    const char* base=std::getenv("HOME");
    if(!base)throw std::runtime_error("User home directory is unavailable");
    return Path(base)/"Library/Application Support/Ocarina ReTuned";
#else
    if(const char* base=std::getenv("XDG_DATA_HOME"); base && *base)return Path(base)/"Ocarina ReTuned";
    const char* base=std::getenv("HOME");
    if(!base || !*base)throw std::runtime_error("User home directory is unavailable");
    return Path(base)/".local/share/Ocarina ReTuned";
#endif
}
// Use this running host for ABI checks, rather than duplicating it in the kit.
Path ExecutablePath() {
#if defined(_WIN32)
    std::wstring value(32768, L'\0');
    DWORD length=GetModuleFileNameW(nullptr,value.data(),static_cast<DWORD>(value.size()));
    if(!length||length>=value.size())throw std::runtime_error("Cannot locate the running app");
    value.resize(length);return Path(value);
#elif defined(__APPLE__)
    uint32_t size=0;_NSGetExecutablePath(nullptr,&size);std::string value(size,'\0');
    if(_NSGetExecutablePath(value.data(),&size))throw std::runtime_error("Cannot locate the running app");
    return std::filesystem::weakly_canonical(Path(value.c_str()));
#else
    std::error_code error;auto value=std::filesystem::read_symlink("/proc/self/exe",error);
    if(error)throw std::runtime_error("Cannot locate the running app");return value;
#endif
}
#if defined(_WIN32)
std::wstring Quote(const std::wstring& value) {
    std::wstring out=L"\"";unsigned slashes=0;
    for(wchar_t ch:value){if(ch==L'\\'){++slashes;continue;}
        out.append(ch==L'"'?slashes*2+1:slashes,L'\\');out+=ch;slashes=0;}
    out.append(slashes*2,L'\\');return out+L'"';
}
#endif
int Run(const std::vector<std::string>& arguments,bool wait=true,bool freshProcess=false) {
#if defined(_WIN32)
    std::wstring command;
    for(auto& a:arguments){if(!command.empty())command+=L' ';command+=Quote(FromText(a).wstring());}
    STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION process{};
    if(!CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process))return -1;
    DWORD result=0;
    if(wait){WaitForSingleObject(process.hProcess,INFINITE);result=1;GetExitCodeProcess(process.hProcess,&result);}
    CloseHandle(process.hThread);CloseHandle(process.hProcess);return static_cast<int>(result);
#else
    std::vector<char*> argv;for(auto& a:arguments)argv.push_back(const_cast<char*>(a.c_str()));argv.push_back(nullptr);
    if(!wait && freshProcess) {
        pid_t child=0;
        return posix_spawnp(&child,argv[0],nullptr,nullptr,argv.data(),environ);
    }
    if(!wait){execvp(argv[0],argv.data());return errno;}
    pid_t pid;int result=posix_spawnp(&pid,argv[0],nullptr,nullptr,argv.data(),environ);if(result)return result;
    int status=0;while(waitpid(pid,&status,0)<0){if(errno!=EINTR)return -1;}
    return WIFEXITED(status)?WEXITSTATUS(status):-1;
#endif
}
#if defined(_WIN32)
int RunPortableMigration(const std::vector<std::string>& arguments) {
    HWND window=CreateWindowExW(0,L"STATIC",L"Ocarina ReTuned - Portable mode",
        WS_OVERLAPPED|WS_CAPTION|WS_VISIBLE, CW_USEDEFAULT,CW_USEDEFAULT,500,150,
        nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window)throw std::runtime_error("Cannot open portable migration status.");
    HWND label=CreateWindowExW(0,L"STATIC",
        L"Copying and verifying game data...\nLarge texture packs may take several minutes.\nThe app will reopen when finished.",
        WS_CHILD|WS_VISIBLE,20,20,450,85,window,nullptr,GetModuleHandleW(nullptr),nullptr);
    SendMessageW(label,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
    std::atomic<bool> finished=false;int result=-1;
    std::thread worker([&]{try{result=Run(arguments);}catch(...){result=-1;}finished=true;});
    while(!finished) {
        MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&message);DispatchMessageW(&message);
        }
        Sleep(20);
    }
    worker.join();DestroyWindow(window);return result;
}
#endif
std::string ChooseRom() {
#if defined(_WIN32)
    wchar_t file[32768]{};OPENFILENAMEW dialog{};dialog.lStructSize=sizeof(dialog);
    dialog.lpstrFile=file;dialog.nMaxFile=32768;dialog.lpstrFilter=L"Cartridge dumps\0*.3ds;*.cci\0All files\0*.*\0";
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&dialog)?Text(Path(file)):std::string{};
#else
#if defined(__APPLE__)
    const char* command="osascript -e 'POSIX path of (choose file of type {\"3ds\", \"cci\", \"public.data\"} with prompt \"Choose your decrypted Ocarina of Time 3D ROM\")' 2>/dev/null";
#else
    return {}; // Linux uses the in-app browser below, with no shell helper.
#endif
#if defined(__APPLE__)
    FILE* pipe=popen(command,"r");if(!pipe)return {};std::string result;char part[4096];
    while(fgets(part,sizeof(part),pipe))result+=part;
    int status=pclose(pipe);if(status)return {};while(!result.empty()&&(result.back()=='\n'||result.back()=='\r'))result.pop_back();return result;
#endif
#endif
}

#if !defined(_WIN32) && !defined(__APPLE__)
struct RomBrowser {
    Path directory, selected;
    RetunedRomPicker::Listing listing;
    char location[8192]{};
    void Open(const Path& path) {
        directory=path;selected.clear();listing=RetunedRomPicker::List(directory);
        std::snprintf(location,sizeof(location),"%s",Text(directory).c_str());
    }
    void Begin() {
        const char* home=std::getenv("HOME");Open(home?Path(home):Path("/"));
        ImGui::OpenPopup("Choose ROM");
    }
    std::string Draw() {
        std::string chosen;
        ImGui::SetNextWindowSize({720,500},ImGuiCond_Appearing);
        if(ImGui::BeginPopupModal("Choose ROM",nullptr,ImGuiWindowFlags_NoSavedSettings)) {
            ImGui::TextUnformatted("Choose a decrypted USA or European cartridge dump (.3ds or .cci).");
            ImGui::SetNextItemWidth(-70);
            bool go=ImGui::InputText("##location",location,sizeof(location),ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();go=ImGui::Button("Go")||go;
            if(go) {
                auto path=FromText(location);
                if(RetunedRomPicker::IsRom(path)){selected=path;chosen=Text(path);}
                else Open(path);
            }
            if(ImGui::Button("Home")){const char* home=std::getenv("HOME");Open(home&&*home?Path(home):Path("/"));}
            ImGui::SameLine();if(ImGui::Button("Computer"))Open("/");
            ImGui::SameLine();
            if(ImGui::BeginCombo("##drives","Drives")){
                for(const char* root:{"/","/run/media","/media","/mnt"}){
                    std::error_code ec;
                    if(std::filesystem::is_directory(root,ec)&&!ec&&ImGui::Selectable(root))Open(root);
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();if(ImGui::Button("Parent folder"))Open(directory.parent_path());
            if(!listing.error.empty())ImGui::TextWrapped("%s",listing.error.c_str());
            if(listing.truncated)ImGui::TextWrapped("Large folder: enter an exact path or choose a subfolder.");
            ImGui::BeginChild("ROM files",{0,-55},true);
            Path enter;
            for(const auto& item:listing.entries) {
                auto label=(item.directory?"[Folder] ":"")+Text(item.path.filename());
                ImGui::PushID(Text(item.path).c_str());
                if(ImGui::Selectable(label.c_str(),selected==item.path,ImGuiSelectableFlags_AllowDoubleClick)) {
                    if(item.directory)enter=item.path;
                    else {selected=item.path;if(ImGui::IsMouseDoubleClicked(0))chosen=Text(selected);}
                }
                ImGui::PopID();
            }
            ImGui::EndChild();if(!enter.empty())Open(enter);
            ImGui::BeginDisabled(!RetunedRomPicker::IsRom(selected));
            if(ImGui::Button("Open"))chosen=Text(selected);
            ImGui::EndDisabled();ImGui::SameLine();
            if(ImGui::Button("Cancel")||(!ImGui::IsAnyItemActive()&&ImGui::IsKeyPressed(ImGuiKey_Escape,false)))ImGui::CloseCurrentPopup();
            if(!chosen.empty())ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        return chosen;
    }
};
#endif
}

bool RetunedFirstRun(int argc,char** argv,Path& profile) {
    RetunedFrontend::RequestGameLaunch=[](std::vector<std::string> arguments,int slot,bool newGame) {
        if(!RetunedFrontend::StartupVisible || preparationRequested || playerModelsRequested || portableRequested)
            return false;
        if(!gameHandoff.Queue({std::move(arguments),slot,newGame}))return false;
        SDL_Event event{};event.type=SDL_QUIT;
        if(SDL_PushEvent(&event)==1)return true;
        gameHandoff.Cancel();return false;
    };
    const bool requested=argc==4&&std::string(argv[1])=="--prepare-game"&&std::string(argv[2])=="--launch-profile";
    if(requested)profile=FromText(argv[3]);
    else if(argc==1)profile=DefaultRoot()/"native-launch.json";
    else if(argc==3&&std::string(argv[1])=="--launch-profile")profile=FromText(argv[2]);
    else return true;
#if defined(__APPLE__)
    RetunedSetup::RepairMacResourcePath(profile,
        std::filesystem::weakly_canonical(ExecutablePath()).parent_path().parent_path()/"Resources");
#endif
#if defined(_WIN32)
    const auto app=ExecutablePath().parent_path();
    const auto portable=app/"user";
    const bool portableActive=std::filesystem::is_regular_file(portable/"portable.json") &&
        std::filesystem::weakly_canonical(profile.parent_path())==std::filesystem::weakly_canonical(portable);
    if(portableActive) {
        const auto metadata=Read(portable/"portable.json");
        if(metadata.value("format","")!="retuned_portable_data_v1")
            throw std::runtime_error("Unsupported portable data format.");
        if(FromText(metadata.at("data_root").get<std::string>())!=portable ||
           FromText(metadata.at("app_root").get<std::string>())!=app) {
            const auto kitPath=app/"setup/kit.json";
            const auto kit=Read(kitPath);
            const auto python=kitPath.parent_path()/FromText(kit.at("python").get<std::string>());
            const auto script=kitPath.parent_path()/"project/tools/native/portable_data.py";
            if(Run({Text(python),"-B",Text(script),"--app",Text(app)})!=0)
                throw std::runtime_error("Portable paths could not be updated. Check folder permissions and the complete preparation kit.");
        }
    }
    RetunedFrontend::PortableModeActive=portableActive;
    RetunedFrontend::RequestPortableMode=[] {
        portableRequested=true;
        SDL_Event event{};event.type=SDL_QUIT;SDL_PushEvent(&event);
    };
#endif
    preparationProfile=std::filesystem::absolute(profile);
    RetunedFrontend::RequestGamePreparation=[] {
        preparationRequested=true;
        SDL_Event event{};event.type=SDL_QUIT;SDL_PushEvent(&event);
    };
    RetunedFrontend::RequestPlayerModels=[] {
        playerModelsRequested=true;
        SDL_Event event{};event.type=SDL_QUIT;SDL_PushEvent(&event);
    };
    bool existingReady=false,existingCompatible=false;
    if(std::filesystem::is_regular_file(profile)) {
        try {
            const auto arguments=Read(profile).at("arguments").get<std::vector<std::string>>();
            bool ready=true;
            for(const char* flag:{"--a32-process-manifest","--title-plugin"}) {
                auto found=std::find(arguments.begin(),arguments.end(),flag);
                if(found==arguments.end()||++found==arguments.end()||!std::filesystem::is_regular_file(FromText(*found)))ready=false;
            }
            if(ready) {
                existingReady=true;
                auto found=std::find(arguments.begin(),arguments.end(),"--a32-process-manifest");
                const auto manifest=Read(FromText(*++found));
                const auto& frontend=manifest.at("reframed_frontend");
                existingCompatible=frontend.at("functions").contains("ManualJump_Set") && frontend.contains("presentation");
            }
        }catch(...){}
    }
    const Path root=std::filesystem::absolute(profile).parent_path();
    // A preparation kit is installed beside the neutral host. No private title
    // or game assets belong in it. Development can select a local kit explicitly.
    Path kit;
    if(const char* value=std::getenv("RETUNED_SETUP_KIT"))kit=FromText(value);
    else {
        char* base=SDL_GetBasePath();Path executable=base?Path(base):Path{};SDL_free(base);
#if defined(__APPLE__)
        kit=executable/"../Resources/setup/kit.json";
#else
        kit=executable/"setup/kit.json";
#endif
    }
    std::string status="Choose your decrypted Ocarina of Time 3D USA or European ROM (.3ds or .cci).";
    const bool hasKit=std::filesystem::is_regular_file(kit);
    preparationKit=std::filesystem::absolute(kit);
    std::string requiredIdentity;
    if(hasKit){try{requiredIdentity=Read(kit).value("preparation_identity",std::string{});}catch(...){requiredIdentity="invalid";}}
    const bool requiredUpdate=!requiredIdentity.empty()&&(!existingReady||!PreparedIdentityMatches(profile,requiredIdentity));
    if(!requested && existingReady && (requiredIdentity.empty()?existingCompatible:!requiredUpdate))return true;
    bool reusableInputs=false;
    {
        std::error_code dirError;
        if(std::filesystem::is_directory(root/"verified-inputs",dirError)&&!dirError) {
            for(std::filesystem::directory_iterator it(root/"verified-inputs",dirError),end;!dirError&&it!=end;it.increment(dirError))
                if(it->is_directory(dirError)&&!dirError&&std::filesystem::is_regular_file(it->path()/"receipt.json",dirError)){reusableInputs=true;break;}
        }
    }
    bool bundledBuildTools=false;
#if defined(_WIN32)
    if(hasKit){try{bundledBuildTools=Read(kit).contains("windows_tools");}catch(...){}}
#elif defined(__linux__)
    if(hasKit){std::error_code ec;bundledBuildTools=std::filesystem::is_directory(std::filesystem::absolute(kit).parent_path()/"build-tools/toolchain",ec)&&!ec;}
#endif
    if(existingReady)status=reusableInputs?"Updating the prepared game from verified local inputs…":"This upgrade needs your ROM once. Saves, textures, and settings are preserved.";
    if(!hasKit)status="The ROM preparation tools are missing from this package. Reinstall the complete release package before continuing.";
    if(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)!=0)throw std::runtime_error(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS,SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,2);
    SDL_Window* window=SDL_CreateWindow("Ocarina ReTuned",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,960,600,SDL_WINDOW_OPENGL|SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(!window){SDL_Quit();throw std::runtime_error(SDL_GetError());}
    SDL_SetWindowMinimumSize(window,760,540);
    auto context=SDL_GL_CreateContext(window);
    if(!context){SDL_DestroyWindow(window);SDL_Quit();throw std::runtime_error(SDL_GetError());}
#if !defined(__APPLE__)
    glewExperimental=GL_TRUE;glewInit();
#endif
    SDL_GL_SetSwapInterval(1);ImGui::CreateContext();auto& io=ImGui::GetIO();
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard|ImGuiConfigFlags_NavEnableGamepad;
    int pixelWidth=0,pixelHeight=0,width=0,height=0;SDL_GL_GetDrawableSize(window,&pixelWidth,&pixelHeight);SDL_GetWindowSize(window,&width,&height);
    const float density=(width>0&&pixelWidth>0)?std::clamp(static_cast<float>(pixelWidth)/width,1.f,4.f):1.f;
    ImFontConfig font;font.FontDataOwnedByAtlas=false;
    const ImWchar ranges[]={0x20,0xFF,0x2000,0x206F,0};
    io.Fonts->AddFontFromMemoryTTF(RetunedFrontend::InterfaceFont,sizeof(RetunedFrontend::InterfaceFont),20*density,&font,ranges);
    ImFont* heading=io.Fonts->AddFontFromMemoryTTF(RetunedFrontend::InterfaceHeading,sizeof(RetunedFrontend::InterfaceHeading),32*density,&font,ranges);
    ImFont* display=io.Fonts->AddFontFromMemoryTTF(RetunedFrontend::InterfaceDisplay,sizeof(RetunedFrontend::InterfaceDisplay),32*density,&font,ranges);
    io.FontGlobalScale=1/density;
    ImGui_ImplSDL2_InitForOpenGL(window,context);ImGui_ImplOpenGL3_Init("#version 150");
    RetunedFrontend::BlueStyle(ImGui::GetStyle());
    GLuint art=0;int artWidth=0,artHeight=0,components=0;
    if(auto* pixels=stbi_load_from_memory(RetunedFrontend::OcarinaArtwork,sizeof(RetunedFrontend::OcarinaArtwork),&artWidth,&artHeight,&components,4)){
        glGenTextures(1,&art);glBindTexture(GL_TEXTURE_2D,art);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,artWidth,artHeight,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);stbi_image_free(pixels);
    }
    std::atomic<bool> running=false,finished=false,pickingRom=false;std::atomic<int> result=1;std::thread worker,pickerThread;
    std::string pickedRom;
    auto preparationStarted=std::chrono::steady_clock::now();
    auto lastProgressPoll=std::chrono::steady_clock::time_point{};
    int preparationStep=1;
    long long completedUnits=-1,totalUnits=-1;
    long long previousDuration=-1,stageStartedAt=0;
    bool cancelling=false,confirmQuit=false,failed=false;
    bool showPreparation=requested || existingReady || reusableInputs;
    bool close=false,success=false;std::string selected;char pathText[8192]{};Path progress=root/"setup-progress.json", cancel=root/"setup-cancel";
#if !defined(_WIN32) && !defined(__APPLE__)
    RomBrowser romBrowser;
#endif
    SDL_GameController* controller=nullptr;
    for(int i=0;i<SDL_NumJoysticks();++i)if(SDL_IsGameController(i)){controller=SDL_GameControllerOpen(i);if(controller)break;}
    auto beginPreparation=[&](bool reuse){
        try {
            const auto metadata=Read(kit);const auto base=std::filesystem::absolute(kit).parent_path();
            const auto resolve=[&](const char* name){return Text(base/FromText(metadata.at(name).get<std::string>()));};
            auto arguments=std::vector<std::string>{resolve("python"),resolve("script"),"--kit",Text(std::filesystem::absolute(kit)),"--host",Text(ExecutablePath()),"--data-root",Text(root),"--progress-file",Text(progress),"--cancel-file",Text(cancel)};
            if(reuse)arguments.push_back("--reuse-inputs");else {arguments.push_back("--rom");arguments.push_back(pathText);}
            std::filesystem::create_directories(root);std::filesystem::remove(progress);std::filesystem::remove(cancel);
            running=true;cancelling=false;failed=false;preparationStep=1;completedUnits=-1;totalUnits=-1;
            preparationStarted=std::chrono::steady_clock::now();lastProgressPoll={};
            status="Starting local preparation...";
            worker=std::thread([&,arguments]{result=Run(arguments);finished=true;});
        }catch(const std::exception& e){status=e.what();failed=true;}
    };
    if(!requested&&requiredUpdate&&reusableInputs&&hasKit)beginPreparation(true);
    while(!close) {
        SDL_Event event;while(SDL_PollEvent(&event)){ImGui_ImplSDL2_ProcessEvent(&event);
            if(event.type==SDL_QUIT){if(!running)close=true;else confirmQuit=true;}
            if(event.type==SDL_DROPFILE){if(!running){showPreparation=true;selected=event.drop.file;std::snprintf(pathText,sizeof(pathText),"%s",selected.c_str());}SDL_free(event.drop.file);}}
        if(!pickingRom && pickerThread.joinable()){
            pickerThread.join();
            if(!pickedRom.empty()){std::snprintf(pathText,sizeof(pathText),"%s",pickedRom.c_str());pickedRom.clear();}
        }
        if(running){
            const auto nowClock=std::chrono::steady_clock::now();
            if(nowClock-lastProgressPoll>=std::chrono::milliseconds(250)) {
                lastProgressPoll=nowClock;
                try {
                    const auto update=Read(progress);
                    if(!cancelling)status=update.at("message").get<std::string>();
                    const auto stage=update.value("stage",std::string{});
                    previousDuration=update.value("previous_duration",-1LL);stageStartedAt=update.value("stage_started_at",0LL);
                    completedUnits=update.value("completed",-1LL);totalUnits=update.value("total",-1LL);
                    const char* stages[]={"checking","extracting","normalizing","assets","patching","translating","compiling","verifying","randomizer","activating"};
                    for(int i=0;i<10;++i)if(stage==stages[i])preparationStep=i+1;
                    if(stage=="generating")preparationStep=6;
                }catch(...){}
            }
        }
        if(finished.exchange(false)){
            running=false;cancelling=false;
            if(worker.joinable())worker.join();
            try {
                const auto update=Read(progress);
                status=update.value("message",status);
            }catch(...){}
            success=result==0&&std::filesystem::is_regular_file(profile)&&(requiredIdentity.empty()||PreparedIdentityMatches(profile,requiredIdentity));
            failed=!success;
            if(success)close=true;
            else if(status.empty())status="Setup did not finish. Your existing files are unchanged.";
        }
        ImGui_ImplOpenGL3_NewFrame();ImGui_ImplSDL2_NewFrame();ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Ocarina ReTuned / Startup",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings);
        const float width=io.DisplaySize.x, height=io.DisplaySize.y;
        const float unit=std::clamp(height/600.f,.9f,1.6f);
        const float margin=std::min(40.f*unit,width*.05f);
        if(art) {
            const float size=.375f*std::min(height*.78f,width*.54f);
            ImGui::GetWindowDrawList()->AddImage((ImTextureID)(intptr_t)art,
                {width*.30f-size*.5f,height*.55f-size*.5f},
                {width*.30f+size*.5f,height*.55f+size*.5f});
        }
        ImGui::PushFont(display);
        ImGui::SetCursorPos({width-margin-ImGui::CalcTextSize("Ocarina ReTuned").x,30.f*unit});
        ImGui::TextUnformatted("Ocarina ReTuned");
        const float subtitleY=ImGui::GetItemRectMax().y+6.f*unit;
        ImGui::PopFont();
        ImGui::SetCursorPos({width-margin-ImGui::CalcTextSize("Ocarina of Time 3D").x,subtitleY});
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark),"Ocarina of Time 3D");
        ImGui::SetCursorPos({28.f*unit,height-44.f*unit});
        ImGui::SetWindowFontScale(.7f);
        ImGui::TextDisabled("OCARINA RETUNED  -  v%s", RetunedFrontend::PreviewVersion);
        ImGui::SetWindowFontScale(1.f);
        if(!showPreparation) {
            const auto menu=RetunedFrontend::StartupLayout(width,height,unit,ImGui::GetFontSize(),false,false);
            ImGui::PushFont(heading);
            auto button=[&](const char* label,int row) {
                ImGui::SetCursorPos({width-margin-menu.Width,menu.Top+row*(menu.Height+menu.Gap)});
                ImGui::PushStyleColor(ImGuiCol_NavCursor,ImVec4(0,0,0,0));
                const bool pressed=ImGui::InvisibleButton(label,{menu.Width,menu.Height},ImGuiButtonFlags_EnableNav);
                ImGui::PopStyleColor();
                auto* draw=ImGui::GetWindowDrawList();
                const auto min=ImGui::GetItemRectMin(), max=ImGui::GetItemRectMax();
                if(ImGui::IsItemHovered() || ImGui::IsItemFocused() || ImGui::IsItemActive()) {
                    const int firstVertex=draw->VtxBuffer.Size;
                    draw->AddRectFilled(min,max,ImGui::GetColorU32(ImGuiCol_ButtonHovered),8.f*unit,ImDrawFlags_RoundCornersRight);
                    for(int i=firstVertex;i<draw->VtxBuffer.Size;++i) {
                        auto& vertex=draw->VtxBuffer[i];
                        const float fade=std::clamp((vertex.pos.x-min.x)/(max.x-min.x),0.f,1.f);
                        const auto alpha=static_cast<ImU32>((vertex.col>>IM_COL32_A_SHIFT)*fade+.5f);
                        vertex.col=(vertex.col & ~IM_COL32_A_MASK)|(alpha<<IM_COL32_A_SHIFT);
                    }
                }
                const auto text=ImGui::CalcTextSize(label);
                draw->AddText({max.x-12.f*unit-text.x,min.y+(menu.Height-text.y)*.5f},ImGui::GetColorU32(ImGuiCol_Text),label);
                return pressed;
            };
            if(button("Setup",0))showPreparation=true;
            if(ImGui::IsWindowAppearing())ImGui::SetItemDefaultFocus();
            ImGui::BeginDisabled();
            button("Settings",1);
            ImGui::EndDisabled();
            if(button("About",2))ImGui::OpenPopup("About Ocarina ReTuned");
            ImGui::PopFont();
            if(ImGui::BeginPopupModal("About Ocarina ReTuned",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted("Ocarina ReTuned");
                ImGui::TextDisabled("%s",RetunedFrontend::PreviewVersion);
                if(ImGui::Button("Done"))ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        } else {
            const float panelWidth=std::min(width*.54f, width-2*margin);
            const float panelTop=subtitleY+ImGui::GetTextLineHeight()+20.f*unit;
            ImGui::SetCursorPos({width-margin-panelWidth,panelTop});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(16.f*unit,14.f*unit));
            ImGui::BeginChild("Preparation",{panelWidth,height-panelTop-44.f*unit},ImGuiChildFlags_AlwaysUseWindowPadding);
            ImGui::PopStyleVar();
            ImGui::SetWindowFontScale(1.15f);
            ImGui::TextUnformatted(existingReady?"Update game preparation":"Setup");
            ImGui::SetWindowFontScale(1.f);
            ImGui::Spacing();
            ImGui::TextWrapped("%s",status.c_str());
            if(running){
                const float subProgress=(totalUnits>0&&completedUnits>=0)
                    ?std::clamp(static_cast<float>(completedUnits)/static_cast<float>(totalUnits),0.f,1.f):0.f;
                const float percent=std::clamp((static_cast<float>(preparationStep-1)+subProgress)/10.f,0.f,1.f);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram,ImGui::GetStyleColorVec4(ImGuiCol_CheckMark));
                ImGui::ProgressBar(percent,{-1.f,ImGui::GetFrameHeight()});
                ImGui::PopStyleColor();
                const auto seconds=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now()-preparationStarted).count();
                if(totalUnits>0&&completedUnits>=0)
                    ImGui::Text("Step %d of 10 (%lld / %lld)  ·  Elapsed %lld min %lld sec",preparationStep,std::min(completedUnits,totalUnits),totalUnits,static_cast<long long>(seconds/60),static_cast<long long>(seconds%60));
                else
                    ImGui::Text("Step %d of 10  ·  Elapsed %lld min %lld sec",preparationStep,static_cast<long long>(seconds/60),static_cast<long long>(seconds%60));
                const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
                const auto stageElapsed=stageStartedAt>0?std::max(0LL,now-stageStartedAt):0LL;
                long long remaining=-1;
                if(totalUnits>0&&completedUnits>=2&&completedUnits<totalUnits&&stageElapsed>=10000)
                    remaining=static_cast<long long>(static_cast<double>(stageElapsed)/completedUnits*(totalUnits-completedUnits));
                else if(previousDuration>stageElapsed)
                    remaining=previousDuration-stageElapsed;
                if(remaining>=0&&remaining<60000)ImGui::TextUnformatted("About a minute or less left in this step");
                else if(remaining>=60000) {
                    const auto low=std::max(1LL,static_cast<long long>(remaining*.8/60000+.5));
                    const auto high=std::max(low+1,static_cast<long long>(remaining*1.25/60000+.5));
                    ImGui::Text("About %lld–%lld min left in this step",low,high);
                } else if(previousDuration>0&&stageElapsed>previousDuration)ImGui::TextUnformatted("Taking longer than previous run…");
                else ImGui::TextUnformatted("Working on this step…");
            }
            if(!running) {
                ImGui::Spacing();ImGui::BeginDisabled(!hasKit||pickingRom.load());ImGui::SetNextItemWidth(-1.f);ImGui::InputTextWithHint("##rom","ROM file - choose or drag it here",pathText,sizeof(pathText));
                if(ImGui::Button(pickingRom.load()?"Choosing ROM…":"Choose ROM...")){
#if !defined(_WIN32) && !defined(__APPLE__)
                    romBrowser.Begin();
#elif defined(__APPLE__)
                    if(!pickingRom.load()){
                        pickingRom=true;
                        pickerThread=std::thread([&]{pickedRom=ChooseRom();pickingRom=false;});
                    }
#else
                    auto chosen=ChooseRom();if(!chosen.empty())std::snprintf(pathText,sizeof(pathText),"%s",chosen.c_str());
#endif
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(!pathText[0]);if(ImGui::Button("Prepare game"))beginPreparation(false);
                ImGui::EndDisabled();
                if(reusableInputs){if(ImGui::Button("Update prepared game"))beginPreparation(true);}
                ImGui::EndDisabled();
#if !defined(_WIN32) && !defined(__APPLE__)
                auto chosen=romBrowser.Draw();if(!chosen.empty())std::snprintf(pathText,sizeof(pathText),"%s",chosen.c_str());
#endif
                if(failed) {
                    ImGui::Spacing();
                    if(ImGui::Button("Copy error"))ImGui::SetClipboardText(status.c_str());
                    const Path logPath=root/"setup.log";
                    if(std::filesystem::is_regular_file(logPath)) {
                        ImGui::SameLine();
                        if(ImGui::Button("Open setup.log")) {
#if defined(__APPLE__)
                            Run({"open",Text(logPath)},false,true);
#elif defined(_WIN32)
                            ShellExecuteW(nullptr,L"open",logPath.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
#else
                            Run({"xdg-open",Text(logPath)},false,true);
#endif
                        }
                    }
                }
            }
            ImGui::Spacing();
            if(!running) {
                ImGui::TextWrapped("Preparation stays on your computer and needs about 3 GB of free space (typically 5–15 minutes on first run). Saves and controller settings are preserved.");
                ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s",bundledBuildTools?"The included tools prepare your game.":"The first build requires local C++ build tools.");
                ImGui::PopStyleColor();
            }
            if(running){
                ImGui::BeginDisabled(cancelling);
                if(ImGui::Button(cancelling?"Cancelling…":"Cancel setup")){
                    cancelling=true;
                    std::ofstream request(cancel);request<<"cancel";
                    status="Cancelling after the current preparation stage...";
                }
                ImGui::EndDisabled();
            } else {
                if(existingReady && !requiredUpdate && ImGui::Button("Continue with existing game")){success=true;close=true;}
                if(ImGui::Button("Back"))showPreparation=false;
            }
            if(confirmQuit){ImGui::OpenPopup("Cancel preparation?");confirmQuit=false;}
            if(ImGui::BeginPopupModal("Cancel preparation?",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextWrapped("ROM preparation is still running. Cancel preparation and close? Your existing game and saves stay unchanged.");
                if(ImGui::Button("Cancel & Close")){
                    cancelling=true;
                    std::ofstream request(cancel);request<<"cancel";
                    status="Cancelling after the current preparation stage...";
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(ImGui::Button("Keep running"))ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::EndChild();
        }
        ImGui::End();
        ImGui::Render();SDL_GL_GetDrawableSize(window,&pixelWidth,&pixelHeight);glViewport(0,0,pixelWidth,pixelHeight);glClearColor(.031f,.027f,.051f,1);glClear(GL_COLOR_BUFFER_BIT);ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());SDL_GL_SwapWindow(window);
    }
    if(pickerThread.joinable())pickerThread.join();
    if(worker.joinable())worker.join();std::filesystem::remove(cancel);if(controller)SDL_GameControllerClose(controller);
    if(art)glDeleteTextures(1,&art);
    ImGui_ImplOpenGL3_Shutdown();ImGui_ImplSDL2_Shutdown();ImGui::DestroyContext();SDL_GL_DeleteContext(context);SDL_DestroyWindow(window);SDL_Quit();return success;
}

int RetunedFinishPreparationRequest(int result) {
    if(auto launch=gameHandoff.Take()) {
        if(result!=0)return result;
        // Do not carry the previous run's mode into the next process.
        for(const char* name:{"RETUNED_RANDOMIZER_ACTIVE_SLOT","RETUNED_RANDOMIZER_START_NORMAL",
                             "RETUNED_RANDOMIZER_NEW_GAME","RETUNED_RANDOMIZER_CONTINUE"}) {
#if defined(_WIN32)
            _putenv_s(name,"");
#else
            unsetenv(name);
#endif
        }
        if(launch->randomizerSlot>=0) {
            SDL_setenv("RETUNED_RANDOMIZER_ACTIVE_SLOT",std::to_string(launch->randomizerSlot).c_str(),1);
            SDL_setenv(launch->newGame?"RETUNED_RANDOMIZER_NEW_GAME":"RETUNED_RANDOMIZER_CONTINUE","1",1);
        } else SDL_setenv("RETUNED_RANDOMIZER_START_NORMAL","1",1);
        launch->arguments.insert(launch->arguments.begin(),Text(ExecutablePath()));
        return Run(launch->arguments,false,true);
    }
#if defined(_WIN32)
    if(portableRequested) {
        auto target=preparationProfile;
        try {
            const auto kit=Read(preparationKit);
            const auto python=preparationKit.parent_path()/FromText(kit.at("python").get<std::string>());
            const auto script=preparationKit.parent_path()/"project/tools/native/portable_data.py";
            if(RunPortableMigration({Text(python),"-B",Text(script),"--source",Text(preparationProfile.parent_path()),
                    "--app",Text(ExecutablePath().parent_path())})!=0)
                throw std::runtime_error("Portable migration could not finish. Check free space and folder permissions, close other app instances, and ensure no user folder already exists. Your original data is unchanged.");
            target=ExecutablePath().parent_path()/"user/native-launch.json";
        } catch(const std::exception& error) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Ocarina ReTuned",error.what(),nullptr);
        }
        return Run({Text(ExecutablePath()),"--launch-profile",Text(target)},false);
    }
#endif
    if(playerModelsRequested) {
        try {
            const auto kit=Read(preparationKit);
            const Path base=preparationKit.parent_path();
            const auto python=(base/FromText(kit.at("python").get<std::string>())).lexically_normal();
            const auto script=base/"project/tools/native/manage_player_models.py";
            if(!std::filesystem::is_regular_file(python)||!std::filesystem::is_regular_file(script))
                throw std::runtime_error("Player-model tools are missing. Reinstall the complete release package.");
            const int status=Run({Text(python),"-B",Text(script),"--data",Text(preparationProfile.parent_path())});
            if(status)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Ocarina ReTuned",
                "The player-model manager could not start. Check that the complete release package (with Python/Tk) is installed.",nullptr);
        } catch(const std::exception& error) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"Ocarina ReTuned",error.what(),nullptr);
        }
        return Run({Text(ExecutablePath()),"--launch-profile",Text(preparationProfile)},false);
    }
    if(!preparationRequested)return result;
    return Run({Text(ExecutablePath()),"--prepare-game","--launch-profile",Text(preparationProfile)},false);
}
