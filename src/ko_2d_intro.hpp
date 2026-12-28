#pragma once
// Owned mod UI only, independent of game label ownership. Keep stable ImGui IDs across languages.
namespace KoIntro {
struct Label {const char* en;const char* ko;};
inline constexpr Label Title{"First Run - Welcome!##firstrun###ko-first-run","처음 실행 안내###ko-first-run"};
inline constexpr Label Welcome{"Welcome to the OutRun2006Tweaks overlay!","아웃런 트윅 설정 안내"};
inline constexpr Label Features{"Here you can configure Tweaks, setup a custom course, and adjust the overlay theme.","여기서 게임 설정, 맞춤 코스와 화면 테마를 바꿀 수 있습니다."};
inline constexpr Label Intro{"If it's your first time playing OutRun 2006 with Tweaks, a few things worth knowing:","처음 플레이한다면 다음 내용을 확인하세요."};
inline constexpr Label Letterbox{"Letterboxing is enabled in menus by default, but racing is full widescreen. (can be changed to 4:3 in Tweaks settings)","기본 설정에서 메뉴에는 좌우 여백이 생기지만 레이스는 와이드 화면을 모두 사용합니다. 트윅 설정에서 4:3으로 바꿀 수 있습니다."};
inline constexpr Label Rumble{"Controller vibration is supported, but disabled by default as some Bluetooth controllers can have framerate issues. (configure it in Controls settings)","일부 블루투스 컨트롤러에서 프레임이 떨어질 수 있어 진동은 기본으로 꺼져 있습니다. 조작 설정에서 켤 수 있습니다."};
inline constexpr Label Wheel{"Wheel users: configure steering, pedals, buttons and menu controls in Input Bindings (Controller Configuration or Settings > Controls). Force feedback is selected and tuned separately in the Force Feedback tab.","휠과 페달, 버튼, 메뉴 조작은 컨트롤러 설정의 입력 할당(Input Bindings)에서 지정하세요. 포스 피드백은 별도 Force Feedback 탭에서 조절합니다."};
inline constexpr Label Online{"Online play and leaderboards are back! Create an account from the game's menus to race online, download ghosts to run against, and post times.","게임 메뉴에서 계정을 만들면 온라인 레이스를 하고, 고스트와 달리거나 기록을 순위표에 올릴 수 있습니다."};
inline constexpr Label Leaderboard{"Click to view leaderboards website###ko-intro-ranks","온라인 순위표 보기###ko-intro-ranks"};
inline constexpr Label Textures{"The game's default UI textures were made for 2006 machines and are very low resolution. HD replacements can be downloaded from the C2C GameBanana page:","기본 화면 그래픽은 2006년 당시 해상도에 맞춰 제작되었습니다. 고해상도 팩은 아래 C2C GameBanana 페이지에서 받을 수 있습니다."};
inline constexpr Label Font{"If this font size isn't suitable, you can adjust it here (or in the Overlay section):","글자 크기는 여기 또는 오버레이 설정에서 조절할 수 있습니다."};
inline constexpr Label Scale{"Font Scale###ko-intro-size","글자 크기###ko-intro-size"};
inline constexpr Label Trip{"Have fun, and enjoy the Beautiful Journey!","즐거운 드라이브 되세요!"};
inline constexpr Label Go{"Let's go###ko-intro-go","시작하기###ko-intro-go"};
inline constexpr const Label* all[]={&Title,&Welcome,&Features,&Intro,&Letterbox,&Rumble,&Wheel,&Online,&Leaderboard,&Textures,&Font,&Scale,&Trip,&Go};
struct Scope {
    const bool use;
    static bool enabled(){
        if(!KoStock2D::admitted||!KoStock2D::face)return false;
        for(auto* l:all)if(!KoStock2D::has_glyphs(l->ko))return false;
        return true;
    }
    Scope():use(enabled()){if(use)ImGui::PushFont(KoStock2D::face,0.f);}
    Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    ~Scope(){if(use)ImGui::PopFont();}
    const char* operator()(const Label& l) const noexcept{return use?l.ko:l.en;}
};
}
