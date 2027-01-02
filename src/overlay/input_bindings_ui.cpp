#include "input_manager.hpp"
#include "wheel_profile_store.hpp"
#include "wheel_ffb_runtime.hpp"
#include <imgui.h>
#include "ko_vr_calibration.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

// Korean only on mod-owned 2D UI labels. Never intercept game text or input devices.
namespace KoQuick {
struct Label {const char* key; const char* ko; const char* widgetEn; const char* widgetKo;};
inline constexpr Label labels[] = {
    {"Steering", "조향", "Steering###ko-f11-steering", "조향###ko-f11-steering"},
    {"Accelerator", "가속 페달", nullptr, nullptr},
    {"Brake", "브레이크", "Brake###ko-f11-brake", "브레이크###ko-f11-brake"},
    {"Shift Up", "기어 올리기", nullptr, nullptr},
    {"Shift Down", "기어 내리기", nullptr, nullptr},
    {"Start", "시작", "Start###ko-f11-start", "시작###ko-f11-start"},
    {"Confirm", "확인", nullptr, nullptr},
    {"Back", "뒤로", "Back###ko-f11-back", "뒤로###ko-f11-back"},
    {"Menu Up", "메뉴 위", nullptr, nullptr},
    {"Menu Right", "메뉴 오른쪽", nullptr, nullptr},
    {"Menu Down", "메뉴 아래", nullptr, nullptr},
    {"Menu Left", "메뉴 왼쪽", nullptr, nullptr},
    {"Turn the wheel or move the stick you want to steer with.", "조향에 쓸 핸들을 돌리거나 스틱을 움직이세요.", nullptr, nullptr},
    {"Press the accelerator fully.", "가속 페달을 끝까지 밟으세요.", nullptr, nullptr},
    {"Press the brake fully.", "브레이크를 끝까지 밟으세요.", nullptr, nullptr},
    {"Press the upshift paddle or button.", "기어를 올릴 패들이나 버튼을 누르세요.", nullptr, nullptr},
    {"Press the downshift paddle or button.", "기어를 내릴 패들이나 버튼을 누르세요.", nullptr, nullptr},
    {"Press the button you want to use for Start and Pause.", "시작과 일시 정지에 쓸 버튼을 누르세요.", nullptr, nullptr},
    {"Press the button you want to use to confirm menu choices.", "메뉴 선택을 확정할 버튼을 누르세요.", nullptr, nullptr},
    {"Press the button you want to use to go back.", "이전 화면으로 돌아갈 버튼을 누르세요.", nullptr, nullptr},
    {"Press Up on the wheel D-pad/POV, or another menu button.", "핸들 방향키의 위쪽이나 메뉴 위로 이동할 버튼을 누르세요.", nullptr, nullptr},
    {"Press Right on the wheel D-pad/POV, or another menu button.", "핸들 방향키의 오른쪽이나 메뉴 오른쪽으로 이동할 버튼을 누르세요.", nullptr, nullptr},
    {"Press Down on the wheel D-pad/POV, or another menu button.", "핸들 방향키의 아래쪽이나 메뉴 아래로 이동할 버튼을 누르세요.", nullptr, nullptr},
    {"Press Left on the wheel D-pad/POV, or another menu button.", "핸들 방향키의 왼쪽이나 메뉴 왼쪽으로 이동할 버튼을 누르세요.", nullptr, nullptr},
    {"Quick Setup", "빠른 설정", "Quick Setup###ko-quick-quick-setup", "빠른 설정###ko-quick-quick-setup"},
    {"Listening for Input", "입력 대기", "Listening for Input###ko-quick-listening-for-input", "입력 대기###ko-quick-listening-for-input"},
    {"Only the first deliberate input will be proposed.", "처음으로 뚜렷하게 감지된 입력 하나만 선택합니다.", nullptr, nullptr},
    {"Press any input to bind to %s", "다음 기능에 쓸 버튼이나 축을 조작하세요: %s", nullptr, nullptr},
    {"Confirm input", "입력 확인", nullptr, nullptr},
    {"Detected: %s", "감지된 입력: %s", nullptr, nullptr},
    {"Device: %s", "장치: %s", nullptr, nullptr},
    {"Also bound to: %s", "같은 입력을 쓰는 기능: %s", nullptr, nullptr},
    {"Confirm this input before Quick Setup moves to the next control.", "이 입력을 쓰려면 확인하고 다음 단계로 넘어가세요.", nullptr, nullptr},
    {"Use this input", "이 입력 사용", "Use this input###ko-quick-use-this-input", "이 입력 사용###ko-quick-use-this-input"},
    {"Try again", "다시 입력", "Try again###ko-quick-try-again", "다시 입력###ko-quick-try-again"},
    {"No deliberate input was detected. Retry this control or skip it and keep its existing bindings.", "입력이 감지되지 않았습니다. 다시 시도하거나 기존 설정을 유지한 채 건너뛰세요.", nullptr, nullptr},
    {"Try this step again", "다시 시도", "Try this step again###ko-quick-try-this-step-again", "다시 시도###ko-quick-try-this-step-again"},
    {"Skip this step", "건너뛰기", "Skip this step###ko-quick-skip-this-step", "건너뛰기###ko-quick-skip-this-step"},
    {"Escape to cancel Quick Setup", "Esc: 빠른 설정 취소", nullptr, nullptr},
    {"Escape to cancel, Delete to clear", "Esc: 취소 / Delete: 할당 해제", nullptr, nullptr},
    {"%s: platform/gamepad calibration", "%s: 시스템 또는 게임패드 보정 사용", nullptr, nullptr},
    {"calibrated", "보정 완료", nullptr, nullptr},
    {"needs calibration", "보정 필요", nullptr, nullptr},
    {"Recalibrate", "다시 보정", "Recalibrate###ko-quick-recalibrate", "다시 보정###ko-quick-recalibrate"},
    {"Calibrate now", "지금 보정", "Calibrate now###ko-quick-calibrate-now", "지금 보정###ko-quick-calibrate-now"},
    {"Test your driving controls", "주행 입력 테스트", "Test your driving controls###ko-quick-test-your-driving-controls", "주행 입력 테스트###ko-quick-test-your-driving-controls"},
    {"Move the wheel, accelerator and brake. If everything responds correctly, save and drive.", "핸들을 돌리고 가속 페달과 브레이크를 밟아 보세요. 정상이라면 저장한 뒤 주행하세요.", nullptr, nullptr},
    {"Guided axis calibration", "축 보정", nullptr, nullptr},
    {"Finish wheel center/end-stops and pedal rest/full-travel here before saving. This keeps calibration inside Quick Setup instead of hiding it in the manual editor.", "저장하기 전에 여기서 핸들의 중앙과 양 끝, 페달을 뗀 위치와 끝까지 밟은 위치를 보정하세요.", nullptr, nullptr},
    {"Steering, accelerator and brake need bindings before Save & Drive.", "조향·가속·브레이크를 모두 할당해야 저장하고 주행할 수 있습니다.", nullptr, nullptr},
    {"Calibrate the raw wheel/pedal axes above before Save & Drive.", "저장하려면 위에서 핸들과 페달의 원시 입력 축을 먼저 보정하세요.", nullptr, nullptr},
    {"Save & Drive", "저장 후 주행", "Save & Drive###ko-quick-save-drive", "저장 후 주행###ko-quick-save-drive"},
    {"Keep & Fine-tune", "유지·미세 조정", "Keep & Fine-tune###ko-quick-keep-fine-tune", "유지·미세 조정###ko-quick-keep-fine-tune"},
    {"Start Over", "처음부터", "Start Over###ko-quick-start-over", "처음부터###ko-quick-start-over"},
    {"Cancel", "취소", "Cancel###ko-quick-cancel", "취소###ko-quick-cancel"},
    {"Bindings saved.", "입력 설정을 저장했습니다.", nullptr, nullptr},
    {"Could not save bindings. Check folder permissions and OutRun2006Tweaks.log.", "저장하지 못했습니다. 폴더 권한과 OutRun2006Tweaks.log를 확인하세요.", nullptr, nullptr},
    {"Multi-device input setup. With UseNewInput enabled, steering, pedals, buttons, menu controls and calibration are saved and applied only from Input Bindings.", "여러 입력 장치를 설정합니다. UseNewInput이 켜져 있으면 조향·페달·버튼·메뉴·보정 설정은 이곳에서만 저장하고 적용합니다.", nullptr, nullptr},
    {"Force feedback is configured separately in the Force Feedback tab.", "포스 피드백은 Force Feedback 탭에서 별도로 설정합니다.", nullptr, nullptr},
    {"Quick Setup  |  Step %d of %d", "빠른 설정  |  %d/%d단계", nullptr, nullptr},
    {" seconds", "초", nullptr, nullptr},
    {"Driving", "주행", nullptr, nullptr},
    {"Menus", "메뉴", nullptr, nullptr},
    {"Online", "온라인", nullptr, nullptr},
    {"Tweaks", "트윅", nullptr, nullptr},
    {"Acceleration", "가속", "Acceleration###ko-f11-acceleration", "가속###ko-f11-acceleration"},
    {"Gear Down", "기어 내리기", "Gear Down###ko-f11-gear-down", "기어 내리기###ko-f11-gear-down"},
    {"Gear Up", "기어 올리기", "Gear Up###ko-f11-gear-up", "기어 올리기###ko-f11-gear-up"},
    {"Selection Up", "메뉴 위", "Selection Up###ko-f11-selection-up", "메뉴 위###ko-f11-selection-up"},
    {"Selection Down", "메뉴 아래", "Selection Down###ko-f11-selection-down", "메뉴 아래###ko-f11-selection-down"},
    {"Selection Left", "메뉴 왼쪽", "Selection Left###ko-f11-selection-left", "메뉴 왼쪽###ko-f11-selection-left"},
    {"Selection Right", "메뉴 오른쪽", "Selection Right###ko-f11-selection-right", "메뉴 오른쪽###ko-f11-selection-right"},
    {"License", "라이선스", "License###ko-f11-license", "라이선스###ko-f11-license"},
    {"Sign In", "로그인", "Sign In###ko-f11-sign-in", "로그인###ko-f11-sign-in"},
    {"Change View", "시점 변경", "Change View###ko-f11-change-view", "시점 변경###ko-f11-change-view"},
    {"Overlay", "오버레이", "Overlay###ko-f11-overlay", "오버레이###ko-f11-overlay"},
    {"HUD Toggle", "HUD 켜기·끄기", "HUD Toggle###ko-f11-hud-toggle", "HUD 켜기·끄기###ko-f11-hud-toggle"},
    {"Open Chat", "채팅 열기", "Open Chat###ko-f11-open-chat", "채팅 열기###ko-f11-open-chat"},
    {"Music Next", "다음 곡", "Music Next###ko-f11-music-next", "다음 곡###ko-f11-music-next"},
    {"Music Previous", "이전 곡", "Music Previous###ko-f11-music-previous", "이전 곡###ko-f11-music-previous"},
    {"Keyboard", "키보드", nullptr, nullptr},
    {"Gamepad", "게임패드", nullptr, nullptr},
    {"USB device", "USB 장치", nullptr, nullptr},
    {" - choose device", " - 장치 선택", nullptr, nullptr},
    {"Reconnect device", "장치 다시 연결", nullptr, nullptr},
    {"Rebind this input", "이 입력 다시 할당", nullptr, nullptr},
    {"Calibrate", "보정", "Calibrate###ko-f11-calibrate", "보정###ko-f11-calibrate"},
    {"Auto", "자동", nullptr, nullptr},
    {"Pedal direction is detected automatically during calibration", "보정할 때 페달 방향을 자동으로 감지합니다.", nullptr, nullptr},
    {"Steer the other way with this input", "이 입력의 조향 방향을 반대로 바꿉니다.", nullptr, nullptr},
    {"Use the opposite side of this axis", "이 축의 반대쪽을 사용합니다.", nullptr, nullptr},
    {"Invert is only meaningful for axes or steering-direction buttons", "반전은 축이나 조향 방향 버튼에만 적용됩니다.", nullptr, nullptr},
    {"Remove this binding", "이 입력 할당 삭제", nullptr, nullptr},
    {"Nothing bound.", "할당된 입력이 없습니다.", nullptr, nullptr},
    {"LISTENING...##addBinding", "입력 대기 중…", "LISTENING...###ko-f11-addBinding", "입력 대기 중…###ko-f11-addBinding"},
    {"+ Add binding", "+ 입력 추가", "+ Add binding###ko-f11-addBinding", "+ 입력 추가###ko-f11-addBinding"},
    {"Reading", "현재 입력값", nullptr, nullptr},
    {"No input devices detected.", "입력 장치를 찾지 못했습니다.", nullptr, nullptr},
    {"Connect a controller, wheel, pedal set or shifter. Devices appear here automatically.", "컨트롤러·핸들·페달·기어 시프터를 연결하면 여기에 표시됩니다.", nullptr, nullptr},
    {"Multi-device input architecture adapted from hyp36rmax (MIT)", "다중 장치 입력 기반: hyp36rmax (MIT)", nullptr, nullptr},
    {"%d input device%s detected", "감지된 입력 장치: %d개%s", nullptr, nullptr},
    {"Move a control to verify that OutRun can see it.", "버튼이나 축을 조작해 게임이 입력을 읽는지 확인하세요.", nullptr, nullptr},
    {"Unknown input device", "알 수 없는 입력 장치", nullptr, nullptr},
    {"%d axes  |  %d buttons  |  %d hats", "축 %d개 / 버튼 %d개 / 방향 스위치 %d개", nullptr, nullptr},
    {"Axis %d", "축 %d", nullptr, nullptr},
    {"Pressed:", "누른 버튼:", nullptr, nullptr},
    {"Press a button to test it", "버튼을 눌러 보세요.", nullptr, nullptr},
    {"Hat %d: 0x%02X", "방향 스위치 %d: 0x%02X", nullptr, nullptr},
    {"Named wheel profiles store the complete multi-device binding set, so a wheel can stay paired with its pedals, shifter and button box. Steering deadzone, sensitivity bypass and input backend are stored with the profile too.", "핸들·페달·시프터·버튼 박스의 입력 할당을 한 프로필에 저장합니다. 조향 데드존, 감도 우회, 입력 방식도 함께 저장됩니다.", nullptr, nullptr},
    {"Loading a profile also updates OutRun2006Tweaks.input.ini, so it remains active after restart.", "프로필을 불러오면 입력 설정 파일도 갱신되어 재시작 후에도 유지됩니다.", nullptr, nullptr},
    {"Select a saved wheel profile", "저장한 프로필 선택", nullptr, nullptr},
    {"Saved wheel profile", "저장한 프로필", "Saved wheel profile###ko-f11-saved-wheel-profile", "저장한 프로필###ko-f11-saved-wheel-profile"},
    {"Profile name", "프로필 이름", "Profile name###ko-f11-profile-name", "프로필 이름###ko-f11-profile-name"},
    {"Letters, numbers, spaces, '.', '_' and '-' are supported. '.ini' is optional.", "영문자·숫자·공백과 . _ - 기호를 쓸 수 있습니다. .ini는 생략해도 됩니다.", nullptr, nullptr},
    {"Confirm overwrite##inputProfileSave", "덮어쓰기 확인", "Confirm overwrite###ko-f11-inputProfileSave", "덮어쓰기 확인###ko-f11-inputProfileSave"},
    {"Overwrite profile##inputProfileSave", "덮어쓰기", "Overwrite profile###ko-f11-inputProfileSave", "덮어쓰기###ko-f11-inputProfileSave"},
    {"Save as profile##inputProfileSave", "프로필 저장", "Save as profile###ko-f11-inputProfileSave", "프로필 저장###ko-f11-inputProfileSave"},
    {"Click Confirm overwrite to replace the existing wheel profile.", "기존 프로필을 바꾸려면 ‘덮어쓰기 확인’을 누르세요.", nullptr, nullptr},
    {"Could not stage wheel profile bindings.", "프로필의 임시 입력 설정 파일을 만들지 못했습니다.", nullptr, nullptr},
    {"Wheel profile saved and made current: ", "프로필을 저장하고 적용했습니다: ", nullptr, nullptr},
    {"Wheel profile saved, but part of the current configuration could not be persisted.", "프로필은 저장했지만 현재 설정 일부가 저장되지 않았습니다.", nullptr, nullptr},
    {"Discard edits & load profile?##inputProfileLoad", "변경 취소 후 불러오기", "Discard edits & load profile?###ko-f11-inputProfileLoad", "변경 취소 후 불러오기###ko-f11-inputProfileLoad"},
    {"Load selected##inputProfileLoad", "불러오기", "Load selected###ko-f11-inputProfileLoad", "불러오기###ko-f11-inputProfileLoad"},
    {"Click again to discard unsaved binding edits and load the selected wheel profile.", "한 번 더 누르면 저장하지 않은 변경을 버리고 선택한 프로필을 불러옵니다.", nullptr, nullptr},
    {"Could not load wheel profile options.", "프로필 옵션을 불러오지 못했습니다.", nullptr, nullptr},
    {"Could not load wheel profile bindings; current bindings were preserved.", "입력 할당을 불러오지 못했습니다. 기존 할당은 그대로입니다.", nullptr, nullptr},
    {"Wheel profile loaded and made current: ", "프로필을 불러와 적용했습니다: ", nullptr, nullptr},
    {"Wheel profile is active now, but part of it could not be persisted for restart.", "프로필을 적용했지만 일부 설정은 재시작하면 유지되지 않습니다.", nullptr, nullptr},
    {" Restart the game to apply its input backend.", " 입력 방식을 적용하려면 게임을 재시작하세요.", nullptr, nullptr},
    {"Confirm delete##inputProfileDelete", "삭제 확인", "Confirm delete###ko-f11-inputProfileDelete", "삭제 확인###ko-f11-inputProfileDelete"},
    {"Delete selected##inputProfileDelete", "삭제", "Delete selected###ko-f11-inputProfileDelete", "삭제###ko-f11-inputProfileDelete"},
    {"Click Confirm delete to remove the selected profile file. Current bindings will not change.", "선택한 프로필 파일을 지우려면 ‘삭제 확인’을 누르세요. 현재 입력 할당은 유지됩니다.", nullptr, nullptr},
    {"Deleted wheel profile: ", "삭제한 프로필: ", nullptr, nullptr},
    {"Refresh profile list", "목록 새로 고침", "Refresh profile list###ko-f11-refresh-profile-list", "목록 새로 고침###ko-f11-refresh-profile-list"},
    {"Profile folder: OutRun2006Tweaks.profiles\\Input", "프로필 폴더: OutRun2006Tweaks.profiles\\Input", nullptr, nullptr},
    {"Controller compatibility", "컨트롤러 호환성", nullptr, nullptr},
    {"Automatic (recommended)", "자동 (권장)", nullptr, nullptr},
    {"DirectInput (wheels)", "DirectInput (핸들)", nullptr, nullptr},
    {"Input backend", "입력 방식", "Input backend###ko-f11-input-backend", "입력 방식###ko-f11-input-backend"},
    {"Use DirectInput when a wheel is listed but its axes or buttons do not respond.", "핸들이 목록에 있지만 축·버튼이 반응하지 않으면 DirectInput을 사용하세요.", nullptr, nullptr},
    {"Restart the game after changing the input backend.", "입력 방식을 바꾼 뒤 게임을 재시작하세요.", nullptr, nullptr},
    {"Disabled", "끄기", nullptr, nullptr},
    {"Enabled", "켜기", nullptr, nullptr},
    {"Swap L/R", "좌우 교환", nullptr, nullptr},
    {"Merge L/R", "좌우 합치기", nullptr, nullptr},
    {"Vibration Mode", "진동 방식", "Vibration Mode###ko-f11-vibration-mode", "진동 방식###ko-f11-vibration-mode"},
    {"Vibration Strength", "진동 세기", "Vibration Strength###ko-f11-vibration-strength", "진동 세기###ko-f11-vibration-strength"},
    {"Impulse Vibration", "트리거 진동", "Impulse Vibration###ko-f11-impulse-vibration", "트리거 진동###ko-f11-impulse-vibration"},
    {"Xbox stick deadzone", "Xbox 스틱 데드존", "Xbox stick deadzone###ko-f11-xbox-deadzone", "Xbox 스틱 데드존###ko-f11-xbox-deadzone"},
    {"Steering Deadzone", "기타 조향 데드존", "Steering Deadzone###ko-f11-steering-deadzone", "기타 조향 데드존###ko-f11-steering-deadzone"},
    {"Bypass Sensitivity", "게임 감도 우회", "Bypass Sensitivity###ko-f11-bypass-sensitivity", "게임 감도 우회###ko-f11-bypass-sensitivity"},
    {"Passes steering input to the game directly, allows for more sensitive controls.\nOnly used when UseNewInput is enabled.", "조향 입력을 게임에 직접 전달해 더 민감하게 반응합니다.\nUseNewInput이 켜져 있을 때만 적용됩니다.", nullptr, nullptr},
    {"Save bindings*##save", "입력 저장*", "Save bindings*###ko-f11-save", "입력 저장*###ko-f11-save"},
    {"Save bindings##save", "입력 저장", "Save bindings###ko-f11-save", "입력 저장###ko-f11-save"},
    {"Discard edits & load?##load", "변경 취소 후 불러오기", "Discard edits & load?###ko-f11-load", "변경 취소 후 불러오기###ko-f11-load"},
    {"Load bindings##load", "입력 불러오기", "Load bindings###ko-f11-load", "입력 불러오기###ko-f11-load"},
    {"Click again to discard unsaved edits and reload the saved binding file.", "한 번 더 누르면 저장하지 않은 변경을 버리고 저장된 입력 설정을 다시 읽습니다.", nullptr, nullptr},
    {"Saved bindings loaded.", "저장된 입력 설정을 불러왔습니다.", nullptr, nullptr},
    {"Could not load bindings; the current bindings were kept.", "불러오지 못했습니다. 현재 입력 설정은 유지됩니다.", nullptr, nullptr},
    {"Bindings", "입력 할당", "Bindings###ko-f11-bindings", "입력 할당###ko-f11-bindings"},
    {"Controllers", "장치", "Controllers###ko-f11-controllers", "장치###ko-f11-controllers"},
    {"Profiles", "프로필", "Profiles###ko-f11-profiles", "프로필###ko-f11-profiles"},
    {"Options", "옵션", "Options###ko-f11-options", "옵션###ko-f11-options"},
    {"Note: unsaved bindings are active now but will be lost after restart.", "저장하지 않은 입력 설정은 이번 실행에만 적용됩니다.", nullptr, nullptr},
    {"Save & Return to game", "저장 후 복귀", "Save & Return to game###ko-f11-save-return-to-game", "저장 후 복귀###ko-f11-save-return-to-game"},
    {"Return to game (not saved)", "저장 없이 복귀", "Return to game (not saved)###ko-f11-return-to-game-not-saved", "저장 없이 복귀###ko-f11-return-to-game-not-saved"},
    {"Return to game", "게임으로", "Return to game###ko-f11-return-to-game", "게임으로###ko-f11-return-to-game"},
    {"Reset to default##clear", "기본값 복원", "Reset to default###ko-f11-clear", "기본값 복원###ko-f11-clear"},
    {"Are you sure?##clear", "복원 확인", "Are you sure?###ko-f11-clear", "복원 확인###ko-f11-clear"},
    {"Note: this control is also bound to ", "이 입력을 함께 쓰는 기능: ", nullptr, nullptr},
    {"Enter a profile name.", "프로필 이름을 입력하세요.", nullptr, nullptr},
    {"Profile names are limited to 64 characters.", "프로필 이름은 64자까지 쓸 수 있습니다.", nullptr, nullptr},
    {"That profile name is reserved.", "사용할 수 없는 프로필 이름입니다.", nullptr, nullptr},
    {"Use letters, numbers, spaces, '.', '_' or '-' in profile names.", "프로필 이름은 영문자·숫자·공백 및 . _ - 기호만 쓸 수 있습니다.", nullptr, nullptr},
    {"Profile names cannot end with a dot or space.", "프로필 이름은 마침표나 공백으로 끝낼 수 없습니다.", nullptr, nullptr},
    {"That profile name is reserved by Windows.", "Windows에서 사용하는 이름이라 프로필에 쓸 수 없습니다.", nullptr, nullptr},
    {"Profile file was not found.", "프로필 파일을 찾지 못했습니다.", nullptr, nullptr},
    {"Could not open profile file.", "프로필 파일을 열지 못했습니다.", nullptr, nullptr},
    {"Could not append wheel-specific input options to the profile.", "프로필에 핸들 입력 옵션을 추가하지 못했습니다.", nullptr, nullptr},
    {"Failed while writing wheel-specific input options.", "핸들 입력 옵션을 쓰지 못했습니다.", nullptr, nullptr},
    {"Failed while closing wheel-specific input options.", "핸들 입력 옵션 파일을 닫지 못했습니다.", nullptr, nullptr},
    {"Input profile contains an invalid wheel-specific option.", "입력 프로필의 핸들 옵션 값이 올바르지 않습니다.", nullptr, nullptr},
};
// Deduplicated visible characters, including ASCII punctuation; QA checks exact coverage.
inline constexpr const char* glyphs[] = {" %()*+,-./02346:BDEFHIMNORSTUWX\\_abcdefghiklmnoprstuwxy|·‘’…가갈감값같개갱거건게결경계고곡곳공과교권귀그금기까께꾸꾼꿉끄끝나내낼너넘누눌뉴는능니다단닫달당대더덮데도돌동되된됩두뒤드들때뗀또뚜뛰라래략러레려력렷로록롤료르른를름리릴마만먼메면모목못문미민및바박반밟방백버번변별보복본부불브빠사삭상새생서선설성세션소속수숫스습시식신실쓰쓸아않알았앙야양어없에여연열영오온올옵와완왔왼요용우움원위윅유으은을음응의이인일읽임입있자작장재저적전점접정제져조존좌주중지직진쪽찾채처초추축취치침컨켜크키타택탭터테템트튼틱팅파패페포폴표프피필하한할함합해핸했행향현호화확환회후"};
struct Scope {
    ImFont* const face;
    Scope():face(KoDesktop::ui_face_for(glyphs,1)){if(face)ImGui::PushFont(face,0.f);}
    Scope(const Scope&)=delete; Scope& operator=(const Scope&)=delete;
    ~Scope(){if(face)ImGui::PopFont();}
    const char* t(const char* en) const noexcept {
        if(face)for(const auto& l:labels)if(std::strcmp(l.key,en)==0)return l.ko;
        return en;
    }
    const char* ui(const char* en) const noexcept {
        for(const auto& l:labels)if(l.widgetEn && std::strcmp(l.key,en)==0)return face?l.widgetKo:l.widgetEn;
        return en;
    }
    // Only labels built by the binding editor are localized. Device names, paths,
    // user-chosen profile names and native diagnostics pass through unchanged.
    std::string actions(const std::string& raw) const {
        if(!face)return raw;
        std::string result; std::size_t at=0;
        for(;;){const auto end=raw.find(", ",at);const auto name=raw.substr(at,end==std::string::npos?end:end-at);
            result+=t(name.c_str());if(end==std::string::npos)break;result+=", ";at=end+2;}
        return result;
    }
    std::string message(const std::string& raw) const {
        if(!face||raw.empty())return raw;
        const char* tail=" Restart the game to apply its input backend.";
        const bool restart=raw.ends_with(tail);
        const auto head=restart?raw.substr(0,raw.size()-std::strlen(tail)):raw;
        std::string translated=t(head.c_str());
        for(const char* prefix:{"Wheel profile saved and made current: ", "Wheel profile loaded and made current: ", "Deleted wheel profile: "})
            if(head.starts_with(prefix)){translated=std::string(t(prefix))+head.substr(std::strlen(prefix));break;}
        const char* conflict="Note: this control is also bound to ";
        if(head.starts_with(conflict)&&head.ends_with('.')){
            const auto at=std::strlen(conflict);translated=std::string(t(conflict))+actions(head.substr(at,head.size()-at-1))+".";
        }
        if(restart)translated+=t(tail);
        return translated;
    }
};
inline void wrapped_disabled(const char* plain){ImGui::PushTextWrapPos(0.f);ImGui::TextDisabled("%s",plain);ImGui::PopTextWrapPos();}
inline void fit_value(const char* label){const auto& st=ImGui::GetStyle();const float cap=ImGui::GetContentRegionAvail().x-st.ItemInnerSpacing.x-ImGui::CalcTextSize(label,nullptr,true).x-2.f;ImGui::SetNextItemWidth((std::max)(ImGui::GetFontSize()*3.f,(std::min)(ImGui::CalcItemWidth(),cap)));}
inline void same_line_for(const char* next){
    const auto& st=ImGui::GetStyle();const float right=ImGui::GetCursorScreenPos().x+ImGui::GetContentRegionAvail().x;
    if(ImGui::GetItemRectMax().x+st.ItemSpacing.x+ImGui::CalcTextSize(next,nullptr,true).x+2*st.FramePadding.x<=right)ImGui::SameLine();
}
} // namespace KoQuick

//
// Binding editor.
//
// An action holds a list of bindings and fires on whichever of them reads
// highest, so several inputs per action can be assigned.
// This screen displays each action on the left, and selecting one will
// display and allow changing the bindings for it on the right.
//
class InputBindingsUI : public OverlayWindow
{
public:
	// A modal that in-game code can raise on its own, so it has to be drawn
	// whether or not the overlay is open.
	Kind kind() const override { return Kind::Hud; }
	const char* name() const override { return "Input Bindings"; }

private:
	// One action, either an analog channel or a digital switch. Held by value
	// rather than by pointer because the prompt outlives a frame, and
	// setupDefaultBindings()/readBindingIni() replace the binding vectors.
	struct Selection
	{
		using Kind = InputManager::ActionKind;

		Kind kind = Kind::Volume;
		int index = 0;

		bool operator==(const Selection& other) const
		{
			return kind == other.kind && index == other.index;
		}

		bool isVolume() const { return kind == Kind::Volume; }
	};

	// The order actions are listed in, grouped by when they get used.
	struct ActionListEntry
	{
		const char* group;
		Selection::Kind kind;
		int index;
	};

	static constexpr auto Vol = Selection::Kind::Volume;
	static constexpr auto Sw = Selection::Kind::Switch;
	static constexpr auto Mod = Selection::Kind::Mod;

	static inline const ActionListEntry ActionList[] = {
		{ "Driving", Vol, int(ADChannel::Steering)        },
		{ "Driving", Vol, int(ADChannel::Acceleration)    },
		{ "Driving", Vol, int(ADChannel::Brake)           },
		{ "Driving", Sw,  int(SwitchId::GearUp)           },
		{ "Driving", Sw,  int(SwitchId::GearDown)         },
		{ "Driving", Sw,  int(SwitchId::ChangeView)       },

		{ "Menus",   Sw,  int(SwitchId::Start)            },
		{ "Menus",   Sw,  int(SwitchId::Back)             },
		{ "Menus",   Sw,  int(SwitchId::A)                },
		{ "Menus",   Sw,  int(SwitchId::B)                },
		{ "Menus",   Sw,  int(SwitchId::X)                },
		{ "Menus",   Sw,  int(SwitchId::Y)                },
		{ "Menus",   Sw,  int(SwitchId::SelectionUp)      },
		{ "Menus",   Sw,  int(SwitchId::SelectionDown)    },
		{ "Menus",   Sw,  int(SwitchId::SelectionLeft)    },
		{ "Menus",   Sw,  int(SwitchId::SelectionRight)   },

		{ "Online",  Sw,  int(SwitchId::License)          },
		{ "Online",  Sw,  int(SwitchId::SignIn)           },

		{ "Tweaks",  Mod, int(ModAction::OverlayToggle)   },
		{ "Tweaks",  Mod, int(ModAction::HudToggle)       },
		{ "Tweaks",  Mod, int(ModAction::OpenChat)        },
		{ "Tweaks",  Mod, int(ModAction::MusicNext)       },
		{ "Tweaks",  Mod, int(ModAction::MusicPrevious)   },
		{ "VR",      Mod, int(ModAction::VRRecenter)      },
	};

	struct QuickSetupEntry
	{
		const char* title;
		const char* prompt;
		Selection::Kind kind;
		int index;
	};

	static inline const QuickSetupEntry QuickSetupSteps[] = {
		{ "Steering",    "Turn the wheel or move the stick you want to steer with.", Vol, int(ADChannel::Steering) },
		{ "Accelerator", "Press the accelerator fully.",                              Vol, int(ADChannel::Acceleration) },
		{ "Brake",       "Press the brake fully.",                                    Vol, int(ADChannel::Brake) },
		{ "Shift Up",    "Press the upshift paddle or button.",                       Sw,  int(SwitchId::GearUp) },
		{ "Shift Down",  "Press the downshift paddle or button.",                     Sw,  int(SwitchId::GearDown) },
		{ "Start",       "Press the button you want to use for Start and Pause.",      Sw,  int(SwitchId::Start) },
		{ "Confirm",     "Press the button you want to use to confirm menu choices.",  Sw,  int(SwitchId::A) },
		{ "Back",        "Press the button you want to use to go back.",               Sw,  int(SwitchId::B) },
		{ "Menu Up",     "Press Up on the wheel D-pad/POV, or another menu button.",    Sw,  int(SwitchId::SelectionUp) },
		{ "Menu Right",  "Press Right on the wheel D-pad/POV, or another menu button.", Sw,  int(SwitchId::SelectionRight) },
		{ "Menu Down",   "Press Down on the wheel D-pad/POV, or another menu button.",  Sw,  int(SwitchId::SelectionDown) },
		{ "Menu Left",   "Press Left on the wheel D-pad/POV, or another menu button.",  Sw,  int(SwitchId::SelectionLeft) },
	};

	// How far an analog action has to move from rest before its name lights up.
	// Digital actions use the game's own threshold instead, via
	// InputState::isPressed.
	static constexpr float ActiveThreshold = 0.25f;

	Selection selected{ Selection::Kind::Volume, int(ADChannel::Steering) };

	// What the listening prompt will write into. -1 appends a binding instead of
	// replacing one.
	Selection bindTarget;
	int bindIndex = -1;
	std::string bindingName;
	std::unordered_map<SDL_JoystickID, std::vector<Sint16>> axisBaseline;
	std::unordered_map<SDL_JoystickID, std::array<Sint16, SDL_GAMEPAD_AXIS_COUNT>> mappedAxisBaseline;

	// Track binding changes (options tab are handled differently)
	bool unsavedChanges = false;
	bool confirmingReset = false;
	bool confirmingLoad = false;
	std::string persistenceStatus;
	std::vector<std::string> wheelProfiles;
	int selectedWheelProfile = -1;
	char wheelProfileName[65]{};
	bool wheelProfilesLoaded = false;
	bool confirmingProfileLoad = false;
	bool confirmingProfileDelete = false;
	bool confirmingProfileOverwrite = false;
	bool calibrationOpen = false;
	Selection calibrationTarget;
	int calibrationIndex = -1;
	int calibrationRest = 0;
	int calibrationMinimum = 0;
	int calibrationMaximum = 0;
	bool quickSetupActive = false;
	bool quickSetupComplete = false;
	int quickSetupStep = 0;
	bool quickSetupPreviousUnsaved = false;
	std::vector<std::pair<Selection, std::vector<InputBinding>>> quickSetupBackup;
	std::optional<InputBinding> quickSetupCandidate;
	std::optional<InputBinding> releaseGuardBinding;
	// Capture/release observes physical travel, not the game's deadzone/curve.
	std::optional<int> releaseGuardNeutral;
	SDL_JoystickID releaseGuardDeviceId = 0;
	static constexpr int CaptureAxisTravel = 16384;
	static constexpr int ReleaseAxisTravel = 8192;
	bool quickSetupTimedOut = false;
	std::chrono::steady_clock::time_point quickSetupCaptureDeadline{};
	static constexpr auto QuickSetupCaptureTime = std::chrono::seconds(6);

	std::vector<Settings::SettingBase*> pendingSettings;

	static InputAction& action_for(const Selection& selection)
	{
		return InputManager::instance.actionFor(selection.kind, selection.index);
	}

	static const std::string& name_for(const Selection& selection)
	{
		return InputManager::actionName(selection.kind, selection.index);
	}

	// Steering reads as a signed axis, and its bindings are named differently
	// because of it (left/right rather than negated/not).
	static bool is_steering(const Selection& selection)
	{
		return selection.isVolume() && selection.index == int(ADChannel::Steering);
	}

	// Quick Setup replaces only the source it just captured. For raw SDL
	// devices, source family alone is too broad: a wheel, pedal set, shifter,
	// button box and mapped gamepad may all be Joy* bindings at the same time.
	// Resolve both bindings to their current physical SDL instance and replace
	// only bindings from that same device. Disconnected/unresolved bindings are
	// deliberately preserved rather than guessed away.
	static bool same_control(const InputBinding& a, const InputBinding& b)
	{
		if (a.kind != b.kind)
			return false;
		switch (a.kind)
		{
		case InputBinding::Kind::Key: return a.key == b.key;
		case InputBinding::Kind::PadButton: return a.button == b.button;
		case InputBinding::Kind::PadAxis: return a.axis == b.axis && a.negate == b.negate;
		case InputBinding::Kind::JoyButton:
		case InputBinding::Kind::JoyAxis:
		case InputBinding::Kind::JoyHat:
		{
			const auto* da = InputManager::instance.deviceForBinding(a);
			const auto* db = InputManager::instance.deviceForBinding(b);
			const bool sameDevice = da && db
				? da->instanceId == db->instanceId
				: a.deviceGuid == b.deviceGuid && a.deviceOccurrence == b.deviceOccurrence;
			return sameDevice && a.controlIndex == b.controlIndex &&
				(a.kind != InputBinding::Kind::JoyHat || a.hatMask == b.hatMask);
		}
		default: return false;
		}
	}

	static std::string binding_conflicts(const InputBinding& candidate, const Selection& target)
	{
		std::string result;
		for (const ActionListEntry& entry : ActionList)
		{
			const Selection other{ entry.kind, entry.index };
			if (other == target)
				continue;
			const auto& bindings = action_for(other).bindings();
			if (std::any_of(bindings.begin(), bindings.end(), [&](const InputBinding& b)
				{ return same_control(b, candidate); }))
			{
				if (!result.empty()) result += ", ";
				result += name_for(other);
			}
		}
		return result;
	}

	static bool same_source_family(const InputBinding& existing, const InputBinding& candidate)
	{
		auto& manager = InputManager::instance;
		auto* primary = manager.getPrimaryGamepad();
		const auto* existingDevice = existing.isRawDevice() ? manager.deviceForBinding(existing) : nullptr;
		const auto* candidateDevice = candidate.isRawDevice() ? manager.deviceForBinding(candidate) : nullptr;
		if (candidate.isRawDevice())
		{
			if (existing.isRawDevice())
				return existingDevice && candidateDevice && existingDevice->instanceId == candidateDevice->instanceId;
			// Quick Setup explicitly replaces one physical input source. Raw
			// and mapped aliases of that same primary pad are the same source.
			return existing.isGamepad() && candidateDevice && isSupportedPad(primary) &&
				candidateDevice->instanceId == SDL_GetGamepadID(primary);
		}
		if (candidate.isGamepad())
		{
			if (existing.isGamepad()) return true;
			return existingDevice && isSupportedPad(primary) && existingDevice->instanceId == SDL_GetGamepadID(primary);
		}
		if (candidate.isKeyboard()) return existing.isKeyboard();
		return false;
	}

	void remember_raw_axes(const InputManager::InputDevice& device)
	{
		if (axisBaseline.find(device.instanceId) != axisBaseline.end()) return;
		auto& baseline = axisBaseline[device.instanceId];
		const int count = SDL_GetNumJoystickAxes(device.joystick);
		baseline.reserve(count > 0 ? size_t(count) : 0);
		for (int axis = 0; axis < count; ++axis)
			baseline.push_back(SDL_GetJoystickAxis(device.joystick, axis));
	}

	void remember_mapped_axes(SDL_Gamepad* pad)
	{
		if (!pad) return;
		const auto id = SDL_GetGamepadID(pad);
		if (mappedAxisBaseline.find(id) != mappedAxisBaseline.end()) return;
		auto& baseline = mappedAxisBaseline[id];
		for (int axis = SDL_GAMEPAD_AXIS_LEFTX; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis)
			baseline[size_t(axis)] = SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(axis));
	}

	void snapshot_capture_neutral()
	{
		axisBaseline.clear();
		mappedAxisBaseline.clear();
		for (const auto& device : InputManager::instance.devices) remember_raw_axes(device);
		remember_mapped_axes(InputManager::instance.getPrimaryGamepad());
	}

	void begin_listening(const Selection& target, int index)
	{
		isListeningForInput = ListenState::WaitForButtonRelease;
		bindTarget = target;
		bindIndex = index;
		bindingName = name_for(target);
		snapshot_capture_neutral();
		releaseGuardBinding.reset();
		releaseGuardNeutral.reset();
		releaseGuardDeviceId = 0;
		if (quickSetupActive)
		{
			quickSetupCandidate.reset();
			quickSetupTimedOut = false;
		}
	}

	void skip_quick_setup_step()
	{
		if (!quickSetupActive || quickSetupStep >= int(std::size(QuickSetupSteps)))
			return;

		++quickSetupStep;
		quickSetupCandidate.reset();
		releaseGuardBinding.reset();
		quickSetupTimedOut = false;
		ImGui::CloseCurrentPopup();

		if (quickSetupStep < int(std::size(QuickSetupSteps)))
			begin_listening(quick_setup_selection(quickSetupStep), -1);
		else
		{
			quickSetupActive = false;
			quickSetupComplete = true;
			isListeningForInput = ListenState::False;
		}
	}

	static Selection quick_setup_selection(int step)
	{
		const auto& entry = QuickSetupSteps[step];
		return Selection{ entry.kind, entry.index };
	}

	void restore_quick_setup_backup()
	{
		for (auto& [selection, bindings] : quickSetupBackup)
			action_for(selection).bindings() = bindings;
		quickSetupBackup.clear();
		quickSetupActive = false;
		quickSetupComplete = false;
		quickSetupStep = 0;
		quickSetupCandidate.reset();
		releaseGuardBinding.reset();
		quickSetupTimedOut = false;
		unsavedChanges = quickSetupPreviousUnsaved;
	}

	void start_quick_setup()
	{
		quickSetupBackup.clear();
		confirmingLoad = false;
		persistenceStatus.clear();
		quickSetupPreviousUnsaved = unsavedChanges;
		for (int i = 0; i < int(std::size(QuickSetupSteps)); ++i)
		{
			const Selection selection = quick_setup_selection(i);
			if (std::find_if(quickSetupBackup.begin(), quickSetupBackup.end(), [&selection](const auto& saved)
				{
					return saved.first == selection;
				}) == quickSetupBackup.end())
				quickSetupBackup.emplace_back(selection, action_for(selection).bindings());
		}
		quickSetupStep = 0;
		quickSetupComplete = false;
		quickSetupActive = true;
		begin_listening(quick_setup_selection(quickSetupStep), -1);
	}

public:
	void init() override {}
	static InputBinding with_device_identity(InputBinding binding, const InputManager::InputDevice& device)
	{
		binding.deviceVendor = device.vendor;
		binding.deviceProduct = device.product;
		binding.deviceSerial = device.serial;
		binding.devicePath = device.path;
		return binding;
	}

	// Same physical raw axis, not merely the same device or logical name.
	static bool same_calibrated_axis(const InputBinding& existing, const InputBinding& candidate)
	{
		if (existing.kind != InputBinding::Kind::JoyAxis) return false;
		auto& manager = InputManager::instance;
		const auto* old = manager.deviceForBinding(existing);
		if (!old) return false;
		if (candidate.kind == InputBinding::Kind::JoyAxis)
		{
			const auto* now = manager.deviceForBinding(candidate);
			return now && old->instanceId == now->instanceId && existing.controlIndex == candidate.controlIndex;
		}
		if (candidate.kind != InputBinding::Kind::PadAxis) return false;
		auto* primary = manager.getPrimaryGamepad();
		if (!isSupportedPad(primary) || old->instanceId != SDL_GetGamepadID(primary)) return false;
		int count = 0;
		auto** mappings = SDL_GetGamepadBindings(primary, &count);
		bool same = false;
		for (int i = 0; mappings && i < count; ++i)
		{
			const auto* m = mappings[i];
			if (m && m->input_type == SDL_GAMEPAD_BINDTYPE_AXIS && m->input.axis.axis == existing.controlIndex &&
				m->output_type == SDL_GAMEPAD_BINDTYPE_AXIS && m->output.axis.axis == candidate.axis)
			{
				same = true;
				break;
			}
		}
		SDL_free(mappings);
		return same;
	}

	std::optional<InputBinding> capture_mapped(SDL_Gamepad* pad, bool requirePhysicalStick)
	{
		if (!pad) return std::nullopt;
		// New/hot-plugged handles acquire a baseline before accepting travel.
		remember_mapped_axes(pad);
		const auto& baseline = mappedAxisBaseline.at(SDL_GetGamepadID(pad));
		const bool steering = is_steering(bindTarget);
		const auto moved = [&](SDL_GamepadAxis axis) -> std::optional<InputBinding>
		{
			if (steering && requirePhysicalStick && !mappedAxisIsPhysicalStick(pad, axis))
				return std::nullopt;
			const int delta = int(SDL_GetGamepadAxis(pad, axis)) - int(baseline[size_t(axis)]);
			if (std::abs(delta) <= CaptureAxisTravel) return std::nullopt;
			// Steering is a full signed axis. Left-first must not invert it.
			return InputBinding(axis, !steering && delta < 0);
		};
		// Prefer actual signed stick movement when assigning steering.
		if (steering)
			for (int i = SDL_GAMEPAD_AXIS_LEFTX; i <= SDL_GAMEPAD_AXIS_RIGHTY; ++i)
				if (auto candidate = moved(static_cast<SDL_GamepadAxis>(i))) return candidate;

		for (int i = SDL_GAMEPAD_BUTTON_SOUTH; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
		{
			const auto button = static_cast<SDL_GamepadButton>(i);
			// Unknown/extra mapped controls must not serialize as blank
			// (Unbound). The raw-device loop can retain their physical index.
			if (SDL_GetGamepadButton(pad, button) && !InputNames::iniNameForButton(button).empty())
				return InputBinding(button);
		}
		for (int i = SDL_GAMEPAD_AXIS_LEFTX; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
			if (auto candidate = moved(static_cast<SDL_GamepadAxis>(i))) return candidate;
		return std::nullopt;
	}

	void arm_release_guard(const InputBinding& binding)
	{
		releaseGuardBinding = binding;
		releaseGuardNeutral.reset();
		releaseGuardDeviceId = 0;
		auto& manager = InputManager::instance;
		if (binding.isRawDevice())
		{
			if (const auto* device = manager.deviceForBinding(binding))
			{
				releaseGuardDeviceId = device->instanceId;
				if (binding.kind == InputBinding::Kind::JoyAxis)
				{
					const auto baseline = axisBaseline.find(device->instanceId);
					const int axis = binding.controlIndex;
					if (baseline != axisBaseline.end() && axis >= 0 && size_t(axis) < baseline->second.size())
						releaseGuardNeutral = baseline->second[size_t(axis)];
					else
						releaseGuardNeutral = binding.axisRest;
				}
			}
		}
		else if (binding.isGamepad())
		{
			if (auto* pad = manager.getPrimaryGamepad())
			{
				releaseGuardDeviceId = SDL_GetGamepadID(pad);
				const auto baseline = mappedAxisBaseline.find(releaseGuardDeviceId);
				if (binding.kind == InputBinding::Kind::PadAxis && baseline != mappedAxisBaseline.end())
					releaseGuardNeutral = baseline->second[size_t(binding.axis)];
			}
		}
	}

	bool captured_control_released() const
	{
		if (!releaseGuardBinding) return true;
		const auto& b = *releaseGuardBinding;
		auto& manager = InputManager::instance;
		if (b.isRawDevice())
		{
			const auto* device = manager.deviceForBinding(b);
			if (!device || device->instanceId != releaseGuardDeviceId) return true;
			if (b.kind == InputBinding::Kind::JoyAxis)
				return std::abs(int(SDL_GetJoystickAxis(device->joystick, b.controlIndex)) -
					releaseGuardNeutral.value_or(b.axisRest)) < ReleaseAxisTravel;
		}
		else if (b.isGamepad())
		{
			auto* pad = manager.getPrimaryGamepad();
			if (!pad || SDL_GetGamepadID(pad) != releaseGuardDeviceId) return true;
			if (b.kind == InputBinding::Kind::PadAxis)
				return std::abs(int(SDL_GetGamepadAxis(pad, b.axis)) -
					releaseGuardNeutral.value_or(0)) < ReleaseAxisTravel;
		}
		const auto resolveJoystick = [&manager](const InputBinding& candidate)
		{
			return manager.joystickForBinding(candidate);
		};
		return std::abs(b.read(manager.getPrimaryGamepad(), resolveJoystick)) < .25f;
	}

	bool listening_digital_held() const
	{
		auto& manager = InputManager::instance;
		int keyCount = 0;
		const bool* keys = SDL_GetKeyboardState(&keyCount);
		for (int i = 0; i < keyCount; ++i) if (keys[i]) return true;
		for (const auto& device : manager.devices)
		{
			for (int i = 0; i < SDL_GetNumJoystickButtons(device.joystick); ++i)
				if (SDL_GetJoystickButton(device.joystick, i)) return true;
			for (int i = 0; i < SDL_GetNumJoystickHats(device.joystick); ++i)
				if (SDL_GetJoystickHat(device.joystick, i) != SDL_HAT_CENTERED) return true;
		}
		if (auto* pad = manager.getPrimaryGamepad())
		{
			for (int i = SDL_GAMEPAD_BUTTON_SOUTH; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
				if (SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(i))) return true;
		}
		return false;
	}

	bool opening_controls_held() const
	{
		if (listening_digital_held()) return true;
		auto* pad = InputManager::instance.getPrimaryGamepad();
		// A wheel or unrecognised device can report an idle mapped pedal
		// at either endpoint. Its raw controls have a captured neutral;
		// never wait for such a device to reach a fabricated zero.
		if (mappedPromptType(pad) == Game::GamepadType::None) return false;
		// For a real recognised pad, prevent assigning the release of an
		// already-held stick/button that opened the listener.
		for (int i = SDL_GAMEPAD_AXIS_LEFTX; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
		{
			const auto axis = static_cast<SDL_GamepadAxis>(i);
			if (isSupportedPad(pad) && isPadStickAxis(axis) && !mappedAxisIsPhysicalStick(pad, axis))
				continue;
			if (std::abs(int(SDL_GetGamepadAxis(pad, axis))) > CaptureAxisTravel)
				return true;
		}
		return false;
	}

	bool listening_controls_held() const
	{
		if (listening_digital_held()) return true;
		auto& manager = InputManager::instance;
		if (auto* pad = manager.getPrimaryGamepad())
		{
			const auto baseline = mappedAxisBaseline.find(SDL_GetGamepadID(pad));
			if (baseline != mappedAxisBaseline.end())
				for (int i = SDL_GAMEPAD_AXIS_LEFTX; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
					if (std::abs(int(SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(i))) -
						int(baseline->second[size_t(i)])) > CaptureAxisTravel)
						return true;
		}
		return false;
	}

	//
	// Listens for any input at all rather than being told up front whether to
	// expect a key or a pad: the binding records which it was. Escape cancels
	// and Delete clears, in every case, so there is no separate keyboard timeout
	// and the two halves behave the same.
	//
	bool HandleNewBinding()
	{
		InputAction& action = action_for(bindTarget);
		auto& bindings = action.bindings();

		if (ImGui::IsKeyPressed(ImGuiKey_Escape))
		{
			if (quickSetupActive)
				restore_quick_setup_backup();
			isListeningForInput = ListenState::False;
			ImGui::CloseCurrentPopup();
			return false;
		}

		if (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace))
		{
			if (quickSetupActive)
			{
				restore_quick_setup_backup();
				isListeningForInput = ListenState::False;
				ImGui::CloseCurrentPopup();
				return false;
			}
			const bool removed = bindIndex >= 0 && bindIndex < int(bindings.size());
			if (removed)
				bindings.erase(bindings.begin() + bindIndex);

			isListeningForInput = ListenState::False;
			ImGui::CloseCurrentPopup();
			return removed;
		}

		// Replaces the binding that was clicked, or appends when the add button
		// was. Appending is the whole point of the list, so nothing here clears
		// what is already bound.
		const auto commit = [&](const InputBinding& binding)
		{
			InputBinding prepared = binding;
			bool keptCalibration = false;
			// Rebinding the same physical axis retains explicit device
			// identity, calibrated range/center, mode and inversion. A new
			// physical control does not inherit another axis's calibration.
			if (!quickSetupActive && bindIndex >= 0 && bindIndex < int(bindings.size()) &&
				same_calibrated_axis(bindings[bindIndex], binding))
			{
				prepared = bindings[bindIndex];
				keptCalibration = true;
			}
			else if (quickSetupActive)
			{
				auto prior = std::find_if(bindings.begin(), bindings.end(), [&](const InputBinding& b)
					{ return same_calibrated_axis(b, binding); });
				if (prior != bindings.end()) { prepared = *prior; keptCalibration = true; }
			}
			prepared.recoveredPadDefault = false;
			prepared.recoveredPadBlocked = false;
			if (quickSetupActive && !keptCalibration && prepared.kind == InputBinding::Kind::JoyAxis)
			{
				prepared.axisMinimum = prepared.axisRest;
				prepared.axisMaximum = prepared.axisRest;
			}

			const std::string conflicts = binding_conflicts(prepared, bindTarget);
			if (!conflicts.empty())
				persistenceStatus = "Note: this control is also bound to " + conflicts + ".";
			if (quickSetupActive)
			{
				quickSetupCandidate = prepared;
				return;
			}
			else if (bindIndex >= 0 && bindIndex < int(bindings.size()))
				bindings[bindIndex] = prepared;
			else
				action.add(prepared);

			arm_release_guard(prepared);
			isListeningForInput = ListenState::WaitForBindButtonRelease;
			ImGui::CloseCurrentPopup();
		};

		if (quickSetupCandidate || quickSetupTimedOut)
			return false;

		// Keyboard
		{
			int keyCount = 0;
			const bool* keyState = SDL_GetKeyboardState(&keyCount);
			for (int i = 0; i < keyCount; i++)
			{
				// Reserved above, so they can't be bound to anything.
				if (i == SDL_SCANCODE_ESCAPE || i == SDL_SCANCODE_DELETE || i == SDL_SCANCODE_BACKSPACE)
					continue;

				if (keyState[i])
				{
					commit(InputBinding(static_cast<SDL_Scancode>(i)));
					return true;
				}
			}
		}

		// Controller
		auto* primary = InputManager::instance.getPrimaryGamepad();
		bool primaryHasRaw = false;
		for (const auto& device : InputManager::instance.devices)
		{
			remember_raw_axes(device);
			const bool samePrimary = primary && SDL_GetGamepadID(primary) == device.instanceId;
			primaryHasRaw = primaryHasRaw || samePrimary;
			// Recognised Xbox, DS4 and DualSense use stable mapped bindings
			// only for that exact primary device. All other physical devices,
			// and controls with no stable mapped serialization, use raw capture.
			if (samePrimary && isSupportedPad(primary))
			{
				if (auto mapped = capture_mapped(primary, true)) { commit(*mapped); return true; }
			}
			for (int button = 0; button < SDL_GetNumJoystickButtons(device.joystick); ++button)
				if (SDL_GetJoystickButton(device.joystick, button))
				{
					commit(with_device_identity(
						InputBinding::joystickButton(device.guid, device.occurrence, button), device));
					return true;
				}

			for (int hat = 0; hat < SDL_GetNumJoystickHats(device.joystick); ++hat)
			{
				const Uint8 value = SDL_GetJoystickHat(device.joystick, hat);
				if (value != SDL_HAT_CENTERED)
				{
					commit(with_device_identity(
						InputBinding::joystickHat(device.guid, device.occurrence, hat, value), device));
					return true;
				}
			}

			const auto baselineIt = axisBaseline.find(device.instanceId);
			if (baselineIt == axisBaseline.end()) continue;
			for (int axis = 0; axis < SDL_GetNumJoystickAxes(device.joystick) && axis < int(baselineIt->second.size()); ++axis)
			{
				const Sint16 current = SDL_GetJoystickAxis(device.joystick, axis);
				const int delta = int(current) - int(baselineIt->second[axis]);
				if (std::abs(delta) > CaptureAxisTravel)
				{
					// A trigger or split-range mapping is not a signed stick.
					// Non-pad wheel axes retain their original signed semantics.
					const bool signedSteering = is_steering(bindTarget) &&
						(!samePrimary || !isSupportedPad(primary) || mappedStickAxisForRaw(primary, axis));
					const auto mode = signedSteering ? InputBinding::AxisMode::Signed : InputBinding::AxisMode::FromRest;
					commit(with_device_identity(InputBinding::joystickAxis(device.guid, device.occurrence,
						axis, false, mode, baselineIt->second[axis], delta > 0), device));
					return true;
				}
			}
		}

		// A mapped-only handle still supports standard bindings. Do not
		// re-capture a wheel/unknown pad already handled by the raw loop.
		if (primary && !primaryHasRaw)
			if (auto mapped = capture_mapped(primary, isSupportedPad(primary)))
			{
				commit(*mapped);
				return true;
			}

		return false;
	}

private:
	void begin_calibration(const Selection& target, int index)
	{
		auto& bindings = action_for(target).bindings();
		if (index < 0 || index >= int(bindings.size()) || bindings[index].kind != InputBinding::Kind::JoyAxis)
			return;
		auto* joystick = InputManager::instance.joystickForBinding(bindings[index]);
		if (!joystick)
			return;

		calibrationTarget = target;
		calibrationIndex = index;
		calibrationRest = SDL_GetJoystickAxis(joystick, bindings[index].controlIndex);
		calibrationMinimum = calibrationRest;
		calibrationMaximum = calibrationRest;
		calibrationOpen = true;
	}

	void draw_calibration_popup()
	{
		if (!calibrationOpen)
			return;
		const KoCalibration::Scope loc;
		ImGui::OpenPopup(loc(KoCalibration::Title));
		if (!ImGui::BeginPopupModal(loc(KoCalibration::Title), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		auto& bindings = action_for(calibrationTarget).bindings();
		if (calibrationIndex < 0 || calibrationIndex >= int(bindings.size()))
		{
			calibrationOpen = false;
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}

		auto& binding = bindings[calibrationIndex];
		auto* joystick = InputManager::instance.joystickForBinding(binding);
		if (!joystick)
		{
			ImGui::TextUnformatted(loc(KoCalibration::Reconnect));
		}
		else
		{
			const int current = SDL_GetJoystickAxis(joystick, binding.controlIndex);
			calibrationMinimum = (std::min)(calibrationMinimum, current);
			calibrationMaximum = (std::max)(calibrationMaximum, current);

			ImGui::TextWrapped(binding.axisMode == InputBinding::AxisMode::Signed
				? loc(KoCalibration::Wheel)
				: loc(KoCalibration::Pedal));
			ImGui::Spacing();
			ImGui::ProgressBar((current + 32768.0f) / 65535.0f, ImVec2(320.0f, 0),
				(std::string(loc(KoCalibration::Current))+std::to_string(current)).c_str());
			ImGui::TextDisabled(loc(KoCalibration::Range), calibrationMinimum, calibrationMaximum);

			if (ImGui::Button(binding.axisMode == InputBinding::AxisMode::Signed ? loc(KoCalibration::Center) : loc(KoCalibration::Rest)))
			{
				calibrationRest = current;
				calibrationMinimum = current;
				calibrationMaximum = current;
			}

			const int negativeTravel = calibrationRest - calibrationMinimum;
			const int positiveTravel = calibrationMaximum - calibrationRest;
			const bool enoughTravel = binding.axisMode == InputBinding::AxisMode::Signed
				? negativeTravel > 4096 && positiveTravel > 4096
				: (std::max)(negativeTravel, positiveTravel) > 4096;

			ImGui::SameLine();
			if (!enoughTravel)
				ImGui::BeginDisabled();
			if (ImGui::Button(loc(KoCalibration::Save)))
			{
				binding.axisMinimum = calibrationMinimum;
				binding.axisRest = calibrationRest;
				binding.axisMaximum = calibrationMaximum;
				binding.axisPositive = positiveTravel >= negativeTravel;
				unsavedChanges = true;
				calibrationOpen = false;
				ImGui::CloseCurrentPopup();
			}
			if (!enoughTravel)
				ImGui::EndDisabled();
		}

		ImGui::SameLine();
		if (ImGui::Button(loc(KoCalibration::Cancel)))
		{
			calibrationOpen = false;
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	// Left pane: every action, grouped, with the ones currently reading input
	// picked out. Watching a name light up is how a binding gets verified
	// without leaving the screen.
	void draw_action_list()
	{
		const KoQuick::Scope panel;
		const ImVec4 activeColour = ImGui::GetStyle().Colors[ImGuiCol_CheckMark];

		const char* group = nullptr;
		for (const ActionListEntry& entry : ActionList)
		{
			if (!group || std::strcmp(group, entry.group) != 0)
			{
				group = entry.group;
				ImGui::SeparatorText(panel.t(group));
			}

			const Selection action{ entry.kind, entry.index };
			const InputState& state = action_for(action).getState();

			// A binding's value keeps its sign, and negating a binding flips it,
			// so an axis bound to two opposing digital actions gives one of them
			// a positive value and the other a negative one. Only the positive
			// side fires, which is what isPressed tests for - taking the
			// magnitude instead would light up both ends of the same stick.
			// An analog action uses the sign for direction rather than for on
			// and off, so there either end of the range counts as movement.
			const bool active = action.isVolume()
				? std::abs(state.currentValue) >= ActiveThreshold
				: state.isPressed();

			if (active)
				ImGui::PushStyleColor(ImGuiCol_Text, activeColour);

			if (ImGui::Selectable(panel.ui(name_for(action).c_str()), selected == action))
				selected = action;

			if (active)
				ImGui::PopStyleColor();
		}
	}

	// Right pane: the selected action's bindings, one row each.
	void draw_binding_editor(SDL_GamepadType padType)
	{
		const KoQuick::Scope panel;
		InputAction& action = action_for(selected);
		auto& bindings = action.bindings();
		const bool steering = is_steering(selected);

		ImGui::SeparatorText(panel.t(name_for(selected).c_str()));

		int removeIndex = -1;

		if (ImGui::BeginTable("##bindings", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit))
		{
			ImGui::TableSetupColumn("##input", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("##calibrate", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("##invert", ImGuiTableColumnFlags_WidthFixed);
			ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed);

			for (int i = 0; i < int(bindings.size()); i++)
			{
				InputBinding& binding = bindings[i];

				ImGui::PushID(i);
				ImGui::TableNextRow();

				// The binding's own name is the rebind button, so there is no
				// separate control for the most common thing to want.
				ImGui::TableNextColumn();
				std::string sourceName = binding.isKeyboard() ? panel.t("Keyboard") : panel.t("Gamepad");
				if (binding.isRawDevice())
				{
					if (const auto* device = InputManager::instance.deviceForBinding(binding))
					{
						const char* name = SDL_GetJoystickName(device->joystick);
						sourceName = name && name[0] ? name : panel.t("USB device");
						if (InputManager::instance.deviceMatchCount(binding) > 1)
							sourceName += panel.t(" - choose device");
					}
					else
						sourceName = panel.t("Reconnect device");
				}
				const std::string label = std::format("{}  ({})",
					binding.displayName(padType, steering), sourceName);

				const bool listeningHere = isListeningForInput != ListenState::False &&
					!quickSetupActive && bindTarget == selected && bindIndex == i;
				if (listeningHere)
				{
					ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_Text]);
					ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_WindowBg]);
				}
				if (ImGui::Button(label.c_str(), ImVec2(-FLT_MIN, 0)))
					begin_listening(selected, i);
				if (listeningHere)
					ImGui::PopStyleColor(2);
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", panel.t("Rebind this input"));

				ImGui::TableNextColumn();
				if (binding.kind == InputBinding::Kind::JoyAxis)
				{
					if (ImGui::Button(panel.ui("Calibrate")))
						begin_calibration(selected, i);
				}

				// Inverting is the only way to reach the '-' suffix the INI
				// format has always had: it sends an analog action the opposite
				// direction, and makes a digital action fire on negative input.
				ImGui::TableNextColumn();
				if (binding.kind == InputBinding::Kind::JoyAxis && binding.axisMode == InputBinding::AxisMode::FromRest)
				{
					ImGui::TextDisabled("%s", panel.t("Auto"));
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", panel.t("Pedal direction is detected automatically during calibration"));
				}
				else if (steering || binding.isAxis())
				{
					if (ImGui::Checkbox("##invert", &binding.negate))
					{
						// Explicitly editing an inferred default makes it an
						// ordinary user mapping, not a canonical recovery tag.
						binding.recoveredPadDefault = false;
						binding.recoveredPadBlocked = false;
						unsavedChanges = true;
					}
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", steering
							? panel.t("Steer the other way with this input")
							: panel.t("Use the opposite side of this axis"));
				}
				else
				{
					ImGui::TextDisabled("-");
					if (ImGui::IsItemHovered())
						ImGui::SetTooltip("%s", panel.t("Invert is only meaningful for axes or steering-direction buttons"));
				}

				ImGui::TableNextColumn();
				if (ImGui::Button("X"))
					removeIndex = i;
				if (ImGui::IsItemHovered())
					ImGui::SetTooltip("%s", panel.t("Remove this binding"));

				ImGui::PopID();
			}

			ImGui::EndTable();
		}

		if (removeIndex >= 0)
		{
			bindings.erase(bindings.begin() + removeIndex);
			unsavedChanges = true;
		}

		if (bindings.empty())
			ImGui::TextDisabled("%s", panel.t("Nothing bound."));

		const bool listeningForNew = isListeningForInput != ListenState::False &&
			!quickSetupActive && bindTarget == selected && bindIndex == -1;
		if (listeningForNew)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyle().Colors[ImGuiCol_Text]);
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_WindowBg]);
		}
		if (ImGui::Button(listeningForNew ? panel.ui("LISTENING...##addBinding") : panel.ui("+ Add binding")))
			begin_listening(selected, -1);
		if (listeningForNew)
			ImGui::PopStyleColor(2);

		// Live value of the selected action.
		const float value = action.getState().currentValue;
		const float filled = selected.isVolume() ? std::abs(value) : value;

		ImGui::Spacing();
		ImGui::TextDisabled("%s", panel.t("Reading"));
		ImGui::ProgressBar(std::clamp(filled, 0.0f, 1.0f), ImVec2(-FLT_MIN, 0),
			std::format("{:.2f}", value).c_str());

	}

	void draw_controllers()
	{
		const KoQuick::Scope panel;
		auto& manager = InputManager::instance;

		if (manager.devices.empty())
		{
			ImGui::TextDisabled("%s", panel.t("No input devices detected."));
			ImGui::Spacing();
			ImGui::TextWrapped("%s", panel.t("Connect a controller, wheel, pedal set or shifter. Devices appear here automatically."));
			ImGui::Spacing();
			ImGui::Separator();
			KoQuick::wrapped_disabled(panel.t("Multi-device input architecture adapted from hyp36rmax (MIT)"));
			return;
		}

		ImGui::Text(panel.t("%d input device%s detected"), int(manager.devices.size()), panel.face || manager.devices.size() == 1 ? "" : "s");
		KoQuick::wrapped_disabled(panel.t("Move a control to verify that OutRun can see it."));
		ImGui::Spacing();

		for (const auto& device : manager.devices)
		{
			SDL_Joystick* joystick = device.joystick;
			const char* deviceName = SDL_GetJoystickName(joystick);
			if (!deviceName || !deviceName[0])
				deviceName = panel.t("Unknown input device");

			ImGui::PushID(int(device.instanceId));
			if (ImGui::TreeNodeEx("##device", ImGuiTreeNodeFlags_DefaultOpen,
				"%s  [%s]", deviceName, device.isGamepad ? panel.t("Gamepad") : panel.t("USB device")))
			{
				const int axisCount = SDL_GetNumJoystickAxes(joystick);
				const int buttonCount = SDL_GetNumJoystickButtons(joystick);
				const int hatCount = SDL_GetNumJoystickHats(joystick);
				ImGui::TextDisabled(panel.t("%d axes  |  %d buttons  |  %d hats"), axisCount, buttonCount, hatCount);

				for (int axis = 0; axis < axisCount; ++axis)
				{
					const float value = SDL_GetJoystickAxis(joystick, axis) / 32768.0f;
					ImGui::Text(panel.t("Axis %d"), axis + 1);
					ImGui::SameLine();
					ImGui::ProgressBar((value + 1.0f) * 0.5f, ImVec2(-FLT_MIN, 0),
						std::format("{:.2f}", value).c_str());
				}

				bool anyButton = false;
				for (int button = 0; button < buttonCount; ++button)
					if (SDL_GetJoystickButton(joystick, button))
					{
						if (!anyButton)
							ImGui::Text("%s", panel.t("Pressed:"));
						ImGui::SameLine();
						ImGui::Text("%d", button + 1);
						anyButton = true;
					}
				if (!anyButton && buttonCount > 0)
					ImGui::TextDisabled("%s", panel.t("Press a button to test it"));

				for (int hat = 0; hat < hatCount; ++hat)
					ImGui::Text(panel.t("Hat %d: 0x%02X"), hat + 1, SDL_GetJoystickHat(joystick, hat));

				ImGui::TreePop();
			}
			ImGui::PopID();
		}

		ImGui::Spacing();
		ImGui::Separator();
		KoQuick::wrapped_disabled(panel.t("Multi-device input architecture adapted from hyp36rmax (MIT)"));
	}

	// These are tweaks settings rather than bindings, so they go to the tweaks INI
	// the moment they are changed, the way the settings window writes them. Save
	// and its unsaved marker stay about bindings alone.
	void setting_changed(Settings::SettingBase& setting)
	{
		if (std::find(pendingSettings.begin(), pendingSettings.end(), &setting) == pendingSettings.end())
			pendingSettings.emplace_back(&setting);
	}

	// Held back until the control being dragged is let go of, so a slider doesn't
	// write the INI on every frame of the drag.
	void flush_settings()
	{
		if (pendingSettings.empty() || ImGui::IsAnyItemActive())
			return;

		for (Settings::SettingBase* setting : pendingSettings)
			setting->notify();
		pendingSettings.clear();

		Settings::write(Module::UserIniPath);
	}


	void refresh_wheel_profiles(const std::string& selectName = {})
	{
		wheelProfiles = WheelProfileStore::list_profiles(WheelProfileStore::Kind::Input);
		selectedWheelProfile = -1;
		const std::string wanted = WheelProfileStore::normalize_profile_name(selectName);
		if (!wanted.empty())
		{
			for (size_t i = 0; i < wheelProfiles.size(); ++i)
				if (WheelProfileStore::lower_ascii(wheelProfiles[i]) == WheelProfileStore::lower_ascii(wanted))
				{
					selectedWheelProfile = int(i);
					break;
				}
		}
		if (selectedWheelProfile >= 0)
			strncpy_s(wheelProfileName, wheelProfiles[selectedWheelProfile].c_str(), sizeof(wheelProfileName) - 1);
		wheelProfilesLoaded = true;
	}

	const std::string* selected_wheel_profile() const
	{
		return selectedWheelProfile >= 0 && selectedWheelProfile < int(wheelProfiles.size())
			? &wheelProfiles[selectedWheelProfile] : nullptr;
	}

	bool wheel_profile_exists_cached(const std::string& name) const
	{
		const std::string wanted = WheelProfileStore::lower_ascii(name);
		return std::any_of(wheelProfiles.begin(), wheelProfiles.end(), [&](const std::string& profile)
		{
			return WheelProfileStore::lower_ascii(profile) == wanted;
		});
	}

	void draw_profiles()
	{
		const KoQuick::Scope panel;
		auto& manager = InputManager::instance;
		if (!wheelProfilesLoaded)
			refresh_wheel_profiles();

		ImGui::TextWrapped("%s", panel.t("Named wheel profiles store the complete multi-device binding set, so a wheel can stay paired with its pedals, shifter and button box. Steering deadzone, sensitivity bypass and input backend are stored with the profile too."));
		KoQuick::wrapped_disabled(panel.t("Loading a profile also updates OutRun2006Tweaks.input.ini, so it remains active after restart."));
		ImGui::Spacing();

		const std::string* selectedProfile = selected_wheel_profile();
		const char* preview = selectedProfile ? selectedProfile->c_str() : panel.t("Select a saved wheel profile");
		KoQuick::fit_value(panel.ui("Saved wheel profile"));
		if (ImGui::BeginCombo(panel.ui("Saved wheel profile"), preview))
		{
			for (size_t i = 0; i < wheelProfiles.size(); ++i)
			{
				const bool selectedNow = int(i) == selectedWheelProfile;
				if (ImGui::Selectable(wheelProfiles[i].c_str(), selectedNow))
				{
					selectedWheelProfile = int(i);
					strncpy_s(wheelProfileName, wheelProfiles[i].c_str(), sizeof(wheelProfileName) - 1);
					confirmingProfileLoad = false;
					confirmingProfileDelete = false;
					confirmingProfileOverwrite = false;
				}
				if (selectedNow)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}

		KoQuick::fit_value(panel.ui("Profile name"));
		if (ImGui::InputText(panel.ui("Profile name"), wheelProfileName, sizeof(wheelProfileName)))
			confirmingProfileOverwrite = false;
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", panel.t("Letters, numbers, spaces, '.', '_' and '-' are supported. '.ini' is optional."));

		const std::string requestedName = WheelProfileStore::normalize_profile_name(wheelProfileName);
		const bool profileAlreadyExists =
			!requestedName.empty() && wheel_profile_exists_cached(requestedName);
		const char* saveLabel = confirmingProfileOverwrite
			? panel.ui("Confirm overwrite##inputProfileSave")
			: (profileAlreadyExists ? panel.ui("Overwrite profile##inputProfileSave") : panel.ui("Save as profile##inputProfileSave"));
		if (ImGui::Button(saveLabel))
		{
			std::string error;
			const bool existsOnDisk = !requestedName.empty() &&
				WheelProfileStore::profile_exists(WheelProfileStore::Kind::Input, requestedName);
			if (existsOnDisk && !confirmingProfileOverwrite)
			{
				confirmingProfileOverwrite = true;
				persistenceStatus = "Click Confirm overwrite to replace the existing wheel profile.";
			}
			else if (auto profilePath = WheelProfileStore::profile_path(
				WheelProfileStore::Kind::Input, requestedName, &error))
			{
				const auto stagedPath = WheelProfileStore::staged_profile_path(*profilePath);
				{
					std::error_code ignored;
					std::filesystem::remove(stagedPath, ignored);
				}
				if (!manager.saveBindingIni(stagedPath))
				{
					persistenceStatus = "Could not stage wheel profile bindings.";
				}
				else if (!WheelProfileStore::append_input_options(stagedPath, &error))
				{
					std::error_code ignored;
					std::filesystem::remove(stagedPath, ignored);
					persistenceStatus = error;
				}
				else if (!WheelProfileStore::commit_staged_profile(stagedPath, *profilePath, &error))
				{
					std::error_code ignored;
					std::filesystem::remove(stagedPath, ignored);
					persistenceStatus = error;
				}
				else
				{
					const bool currentSaved = manager.saveBindingIni(Module::BindingsIniPath);
					const bool optionsSaved = Settings::write(Module::UserIniPath);
					unsavedChanges = !currentSaved;
					persistenceStatus = currentSaved && optionsSaved
						? "Wheel profile saved and made current: " + requestedName
						: "Wheel profile saved, but part of the current configuration could not be persisted.";
					confirmingProfileOverwrite = false;
					refresh_wheel_profiles(requestedName);
				}
			}
			else
				persistenceStatus = error;
		}

		KoQuick::same_line_for((unsavedChanges && confirmingProfileLoad) ? panel.ui("Discard edits & load profile?##inputProfileLoad") : panel.ui("Load selected##inputProfileLoad"));
		const bool canLoadProfile = selected_wheel_profile() != nullptr;
		if (!canLoadProfile) ImGui::BeginDisabled();
		const char* loadLabel = unsavedChanges && confirmingProfileLoad
			? panel.ui("Discard edits & load profile?##inputProfileLoad") : panel.ui("Load selected##inputProfileLoad");
		if (ImGui::Button(loadLabel))
		{
			if (unsavedChanges && !confirmingProfileLoad)
			{
				confirmingProfileLoad = true;
				persistenceStatus = "Click again to discard unsaved binding edits and load the selected wheel profile.";
			}
			else if (const std::string* selected = selected_wheel_profile())
			{
				std::string error;
				auto profilePath = WheelProfileStore::profile_path(WheelProfileStore::Kind::Input, *selected, &error);
				const auto optionBackup = WheelProfileStore::capture_input_options();
				if (!profilePath || !WheelProfileStore::load_input_options(*profilePath, &error))
				{
					persistenceStatus = error.empty() ? "Could not load wheel profile options." : error;
				}
				else if (!manager.readBindingIni(*profilePath))
				{
					WheelProfileStore::restore_input_options(optionBackup);
					persistenceStatus = "Could not load wheel profile bindings; current bindings were preserved.";
				}
				else
				{
					const bool currentSaved = manager.saveBindingIni(Module::BindingsIniPath);
					const bool optionsSaved = Settings::write(Module::UserIniPath);
					WheelFFB_ResetDirectionTest();
					unsavedChanges = !currentSaved;
					persistenceStatus = currentSaved && optionsSaved
						? "Wheel profile loaded and made current: " + *selected
						: "Wheel profile is active now, but part of it could not be persisted for restart.";
					if (Settings::InputBackend.changed_since_startup())
						persistenceStatus += " Restart the game to apply its input backend.";
				}
				confirmingProfileLoad = false;
			}
		}
		if (!canLoadProfile) ImGui::EndDisabled();

		KoQuick::same_line_for(confirmingProfileDelete ? panel.ui("Confirm delete##inputProfileDelete") : panel.ui("Delete selected##inputProfileDelete"));
		if (!canLoadProfile) ImGui::BeginDisabled();
		const char* deleteLabel = confirmingProfileDelete
			? panel.ui("Confirm delete##inputProfileDelete") : panel.ui("Delete selected##inputProfileDelete");
		if (ImGui::Button(deleteLabel))
		{
			if (!confirmingProfileDelete)
			{
				confirmingProfileDelete = true;
				persistenceStatus = "Click Confirm delete to remove the selected profile file. Current bindings will not change.";
			}
			else if (const std::string* selected = selected_wheel_profile())
			{
				std::string error;
				if (WheelProfileStore::delete_profile(WheelProfileStore::Kind::Input, *selected, &error))
				{
					persistenceStatus = "Deleted wheel profile: " + *selected;
					wheelProfileName[0] = '\0';
					refresh_wheel_profiles();
				}
				else
					persistenceStatus = error;
				confirmingProfileDelete = false;
			}
		}
		if (!canLoadProfile) ImGui::EndDisabled();

		KoQuick::same_line_for(panel.ui("Refresh profile list"));
		if (ImGui::Button(panel.ui("Refresh profile list")))
			refresh_wheel_profiles(selected_wheel_profile() ? *selected_wheel_profile() : std::string{});

		ImGui::Spacing();
		KoQuick::wrapped_disabled(panel.t("Profile folder: OutRun2006Tweaks.profiles\\Input"));
	}

	void draw_options()
	{
		const KoQuick::Scope panel;
		auto& manager = InputManager::instance;

		ImGui::TextUnformatted(panel.t("Controller compatibility"));
		const char* inputBackends[] = { panel.t("Automatic (recommended)"), "Raw Input", panel.t("DirectInput (wheels)"), "XInput" };
		KoQuick::fit_value(panel.ui("Input backend"));
		if (ImGui::Combo(panel.ui("Input backend"), Settings::InputBackend.ptr(), inputBackends, IM_ARRAYSIZE(inputBackends)))
			setting_changed(Settings::InputBackend);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", panel.t("Use DirectInput when a wheel is listed but its axes or buttons do not respond."));
		KoQuick::wrapped_disabled(panel.t("Restart the game after changing the input backend."));
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::Spacing();

		const char* vibrationModes[] = { panel.t("Disabled"), panel.t("Enabled"), panel.t("Swap L/R"), panel.t("Merge L/R") };
		KoQuick::fit_value(panel.ui("Vibration Mode"));
		if (ImGui::Combo(panel.ui("Vibration Mode"), Settings::VibrationMode.ptr(), vibrationModes, IM_ARRAYSIZE(vibrationModes)))
			setting_changed(Settings::VibrationMode);
		KoQuick::fit_value(panel.ui("Vibration Strength"));
		if (ImGui::SliderInt(panel.ui("Vibration Strength"), Settings::VibrationStrength.ptr(), 0, 10))
			setting_changed(Settings::VibrationStrength);
		KoQuick::fit_value(panel.ui("Impulse Vibration"));
		if (ImGui::Combo(panel.ui("Impulse Vibration"), Settings::ImpulseVibrationMode.ptr(), vibrationModes, IM_ARRAYSIZE(vibrationModes)))
			setting_changed(Settings::ImpulseVibrationMode);

		const float padDeadzoneValue = Settings::PadSteeringDeadZone;
		int padDeadzonePercent = std::isfinite(padDeadzoneValue) ? int(std::clamp(padDeadzoneValue, 0.f, .5f) * 100.f + .5f) : 20;
		KoQuick::fit_value(panel.ui("Xbox stick deadzone"));
		if (ImGui::SliderInt(panel.ui("Xbox stick deadzone"), &padDeadzonePercent, 0, 50, "%d%%"))
		{
			Settings::PadSteeringDeadZone = float(padDeadzonePercent) / 100.f;
			setting_changed(Settings::PadSteeringDeadZone);
		}

		int deadzonePercent = int(Settings::SteeringDeadZone * 100.f);
		KoQuick::fit_value(panel.ui("Steering Deadzone"));
		if (ImGui::SliderInt(panel.ui("Steering Deadzone"), &deadzonePercent, 0, 20, "%d%%"))
		{
			Settings::SteeringDeadZone = float(deadzonePercent) / 100.f;
			setting_changed(Settings::SteeringDeadZone);
		}

		if (ImGui::Checkbox(panel.ui("Bypass Sensitivity"), Settings::BypassGameSensitivity.ptr()))
			setting_changed(Settings::BypassGameSensitivity);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", panel.t("Passes steering input to the game directly, allows for more sensitive controls.\nOnly used when UseNewInput is enabled."));
	}

	void draw_listening_popup()
	{
		if (isListeningForInput == ListenState::False)
			return;

		auto& manager = InputManager::instance;

		if (isListeningForInput == ListenState::WaitForButtonRelease)
		{
			if (!opening_controls_held())
			{
				// The opening control has now been released; sample the actual
				// neutral again (including a biased resting stick).
				snapshot_capture_neutral();
				isListeningForInput = ListenState::Listening;
				if (quickSetupActive)
					quickSetupCaptureDeadline = std::chrono::steady_clock::now() + QuickSetupCaptureTime;
			}
			return;
		}

		if (isListeningForInput == ListenState::WaitForBindButtonRelease)
		{
			// Release is independent of drive deadzone, sensitivity, inversion
			// and any persisted calibration. Compare physical travel to the
			// captured neutral on that exact handle.
			if (captured_control_released() && !listening_controls_held())
			{
				releaseGuardBinding.reset();
				releaseGuardNeutral.reset();
				releaseGuardDeviceId = 0;
				if (quickSetupActive && quickSetupStep < int(std::size(QuickSetupSteps)))
					begin_listening(quick_setup_selection(quickSetupStep), -1);
				else
				{
					isListeningForInput = ListenState::False;
					if (quickSetupActive)
					{
						quickSetupActive = false;
						quickSetupComplete = true;
					}
				}
			}
			return;
		}

		const KoQuick::Scope quick;
		ImGui::OpenPopup(quick.ui("Listening for Input"));
		if (ImGui::BeginPopupModal(quick.ui("Listening for Input"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		{
			if (quickSetupActive && quickSetupStep < int(std::size(QuickSetupSteps)))
			{
				const auto& step = QuickSetupSteps[quickSetupStep];
				ImGui::TextDisabled(quick.t("Quick Setup  |  Step %d of %d"), quickSetupStep + 1, int(std::size(QuickSetupSteps)));
				ImGui::SeparatorText(quick.t(step.title));
				ImGui::TextWrapped("%s", quick.t(step.prompt));
				if (!quickSetupCandidate && !quickSetupTimedOut)
				{
					const auto remaining = std::chrono::duration<float>(quickSetupCaptureDeadline - std::chrono::steady_clock::now()).count();
					if (remaining <= 0.f)
						quickSetupTimedOut = true;
					else
					{
						ImGui::ProgressBar(remaining / 6.f, ImVec2(320.f, 0.f), std::format("{:.1f}{}", remaining, quick.t(" seconds")).c_str());
						ImGui::TextDisabled("%s", quick.t("Only the first deliberate input will be proposed."));
					}
				}
			}
			else
				ImGui::Text(quick.t("Press any input to bind to %s"), quick.t(bindingName.c_str()));
			ImGui::Spacing();
			if (quickSetupActive && quickSetupCandidate)
			{
				ImGui::SeparatorText(quick.t("Confirm input"));
				ImGui::Text(quick.t("Detected: %s"), quickSetupCandidate->displayName().c_str());
				if (const auto* device = manager.deviceForBinding(*quickSetupCandidate))
					ImGui::TextDisabled(quick.t("Device: %s"), SDL_GetJoystickName(device->joystick));
				const std::string conflicts = binding_conflicts(*quickSetupCandidate, bindTarget);
				if (!conflicts.empty())
					ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.20f, 1.0f),
						quick.t("Also bound to: %s"), quick.actions(conflicts).c_str());
				ImGui::TextWrapped("%s", quick.t("Confirm this input before Quick Setup moves to the next control."));
				if (ImGui::Button(quick.ui("Use this input")))
				{
					auto& bindings = action_for(bindTarget).bindings();
					std::erase_if(bindings, [&](const InputBinding& existing)
						{ return same_source_family(existing, *quickSetupCandidate); });
					action_for(bindTarget).add(*quickSetupCandidate);
					arm_release_guard(*quickSetupCandidate);
					quickSetupCandidate.reset();
					++quickSetupStep;
					unsavedChanges = true;
					isListeningForInput = ListenState::WaitForBindButtonRelease;
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button(quick.ui("Try again")))
				{
					arm_release_guard(*quickSetupCandidate);
					quickSetupCandidate.reset();
					isListeningForInput = ListenState::WaitForBindButtonRelease;
					ImGui::CloseCurrentPopup();
				}
			}
			else if (quickSetupActive && quickSetupTimedOut)
			{
				ImGui::TextWrapped("%s", quick.t("No deliberate input was detected. Retry this control or skip it and keep its existing bindings."));
				if (ImGui::Button(quick.ui("Try this step again")))
				{
					begin_listening(bindTarget, -1);
					ImGui::CloseCurrentPopup();
				}
				ImGui::SameLine();
				if (ImGui::Button(quick.ui("Skip this step")))
					skip_quick_setup_step();
			}
			else
			{
				ImGui::TextDisabled("%s", quickSetupActive ? quick.t("Escape to cancel Quick Setup") : quick.t("Escape to cancel, Delete to clear"));
				if (HandleNewBinding())
					unsavedChanges = true;
				if (quickSetupActive && !quickSetupCandidate)
				{
					ImGui::SameLine();
					if (ImGui::Button(quick.ui("Skip this step")))
						skip_quick_setup_step();
				}
			}

			if (quickSetupActive && (quickSetupCandidate || quickSetupTimedOut))
			{
				ImGui::TextDisabled("%s", quick.t("Escape to cancel Quick Setup"));
				if (ImGui::IsKeyPressed(ImGuiKey_Escape))
				{
					restore_quick_setup_backup();
					isListeningForInput = ListenState::False;
					ImGui::CloseCurrentPopup();
				}
			}

			ImGui::EndPopup();
		}
	}

	int first_raw_axis_binding(const Selection& selection) const
	{
		const auto& bindings = action_for(selection).bindings();
		for (int i = 0; i < int(bindings.size()); ++i)
			if (bindings[i].kind == InputBinding::Kind::JoyAxis)
				return i;
		return -1;
	}

	bool axis_calibrated(const Selection& selection) const
	{
		const int index = first_raw_axis_binding(selection);
		if (index < 0)
			return true; // SDL gamepad axes already use normalized platform ranges.
		const auto& binding = action_for(selection).bindings()[index];
		const int negative = binding.axisRest - binding.axisMinimum;
		const int positive = binding.axisMaximum - binding.axisRest;
		return binding.axisMode == InputBinding::AxisMode::Signed
			? negative > 4096 && positive > 4096
			: (std::max)(negative, positive) > 4096;
	}

	void quick_calibration_row(const KoQuick::Scope& quick, const char* label, const Selection& selection)
	{
		const int index = first_raw_axis_binding(selection);
		if (index < 0)
		{
			ImGui::TextDisabled(quick.t("%s: platform/gamepad calibration"), quick.t(label));
			return;
		}
		const bool ready = axis_calibrated(selection);
		ImGui::TextColored(ready ? ImVec4(0.35f, 0.90f, 0.45f, 1.0f) : ImVec4(1.0f, 0.70f, 0.20f, 1.0f),
			"%s: %s", quick.t(label), ready ? quick.t("calibrated") : quick.t("needs calibration"));
		ImGui::SameLine();
		ImGui::PushID(label);
		if (ImGui::SmallButton(ready ? quick.ui("Recalibrate") : quick.ui("Calibrate now")))
			begin_calibration(selection, index);
		ImGui::PopID();
	}

	void draw_quick_setup_complete(bool& dialogOpen)
	{
		if (!quickSetupComplete)
			return;
		const KoQuick::Scope quick;
		ImGui::OpenPopup(quick.ui("Test your driving controls"));
		if (!ImGui::BeginPopupModal(quick.ui("Test your driving controls"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			return;

		ImGui::TextWrapped("%s", quick.t("Move the wheel, accelerator and brake. If everything responds correctly, save and drive."));
		ImGui::Spacing();
		const float steering = action_for({ Vol, int(ADChannel::Steering) }).getState().currentValue;
		const float accelerator = action_for({ Vol, int(ADChannel::Acceleration) }).getState().currentValue;
		const float brake = action_for({ Vol, int(ADChannel::Brake) }).getState().currentValue;
		ImGui::Text("%s", quick.t("Steering"));
		ImGui::SameLine();
		ImGui::ProgressBar(std::clamp((steering + 1.0f) * 0.5f, 0.0f, 1.0f), ImVec2(280.0f, 0),
			std::format("{:.2f}", steering).c_str());
		ImGui::Text("%s", quick.t("Accelerator"));
		ImGui::SameLine();
		ImGui::ProgressBar(std::clamp(accelerator, 0.0f, 1.0f), ImVec2(280.0f, 0),
			std::format("{:.2f}", accelerator).c_str());
		ImGui::Text("%s", quick.t("Brake"));
		ImGui::SameLine();
		ImGui::ProgressBar(std::clamp(brake, 0.0f, 1.0f), ImVec2(280.0f, 0),
			std::format("{:.2f}", brake).c_str());

		ImGui::SeparatorText(quick.t("Guided axis calibration"));
		ImGui::TextWrapped("%s", quick.t("Finish wheel center/end-stops and pedal rest/full-travel here before saving. This keeps calibration inside Quick Setup instead of hiding it in the manual editor."));
		quick_calibration_row(quick, "Steering", { Vol, int(ADChannel::Steering) });
		quick_calibration_row(quick, "Accelerator", { Vol, int(ADChannel::Acceleration) });
		quick_calibration_row(quick, "Brake", { Vol, int(ADChannel::Brake) });
		const Selection steeringSelection{ Vol, int(ADChannel::Steering) };
		const Selection acceleratorSelection{ Vol, int(ADChannel::Acceleration) };
		const Selection brakeSelection{ Vol, int(ADChannel::Brake) };
		const bool coreControlsPresent =
			!action_for(steeringSelection).bindings().empty() &&
			!action_for(acceleratorSelection).bindings().empty() &&
			!action_for(brakeSelection).bindings().empty();
		const bool guidedCalibrationReady =
			axis_calibrated(steeringSelection) &&
			axis_calibrated(acceleratorSelection) &&
			axis_calibrated(brakeSelection);
		const bool readyToSaveAndDrive = coreControlsPresent && guidedCalibrationReady;
		ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + (std::max)(1.f, ImGui::GetIO().DisplaySize.x * 0.90f - 2.f * ImGui::GetStyle().WindowPadding.x));
		if (!coreControlsPresent)
			ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.20f, 1.0f),
				"%s", quick.t("Steering, accelerator and brake need bindings before Save & Drive."));
		else if (!guidedCalibrationReady)
			ImGui::TextColored(ImVec4(1.0f, 0.70f, 0.20f, 1.0f),
				"%s", quick.t("Calibrate the raw wheel/pedal axes above before Save & Drive."));
		ImGui::PopTextWrapPos();

		ImGui::Spacing();
		if (!readyToSaveAndDrive) ImGui::BeginDisabled();
		const bool saveAndDrive = ImGui::Button(quick.ui("Save & Drive"));
		if (!readyToSaveAndDrive) ImGui::EndDisabled();
		if (saveAndDrive)
		{
			if (InputManager::instance.saveBindingIni(Module::BindingsIniPath))
			{
				quickSetupBackup.clear();
				quickSetupComplete = false;
				unsavedChanges = false;
				confirmingLoad = false;
				persistenceStatus = "Bindings saved.";
				dialogOpen = false;
				ImGui::CloseCurrentPopup();
			}
			else
				persistenceStatus = "Could not save bindings. Check folder permissions and OutRun2006Tweaks.log.";
		}
		ImGui::SameLine();
		if (ImGui::Button(quick.ui("Keep & Fine-tune")))
		{
			quickSetupBackup.clear();
			quickSetupComplete = false;
			unsavedChanges = true;
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button(quick.ui("Start Over")))
		{
			restore_quick_setup_backup();
			start_quick_setup();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button(quick.ui("Cancel")))
		{
			restore_quick_setup_backup();
			ImGui::CloseCurrentPopup();
		}
		if (!persistenceStatus.empty())
			ImGui::TextWrapped("%s", quick.message(persistenceStatus).c_str());
		ImGui::EndPopup();
	}

public:
	void render(bool overlayEnabled) override
	{
		if (!Overlay::IsBindingDialogActive)
			return;
		const KoQuick::Scope panel;

		auto& manager = InputManager::instance;

		auto padType = SDL_GAMEPAD_TYPE_XBOX360;
		if (auto* primary = manager.getPrimaryGamepad())
			padType = SDL_GetGamepadType(primary);

		bool dialogOpen = true;

		// Sized from the font rather than from the screen, so it tracks what is
		// in it instead of how large the monitor is. The action list is the tall
		// part and scrolls; nothing else grows.
		const Overlay::ContentRect content = Overlay::content_rect();
		const float fontSize = ImGui::GetFontSize();

		float width = fontSize * 27.0f;
		float height = fontSize * 26.0f;

		if (width > content.width * 0.9f)
			width = content.width * 0.9f;
		if (height > content.height * 0.9f)
			height = content.height * 0.9f;

		ImGui::SetNextWindowPos(ImVec2(content.x + (content.width * 0.5f), content.y + (content.height * 0.5f)),
			ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);

		ImGui::OpenPopup("Input Bindings");
		if (ImGui::BeginPopupModal("Input Bindings", &dialogOpen, ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoTitleBar |
			ImGuiWindowFlags_NoResize |
			ImGuiWindowFlags_NoMove))
		{
			{
				const KoQuick::Scope quick;
				ImGui::TextWrapped("%s",
					quick.t("Multi-device input setup. With UseNewInput enabled, steering, pedals, buttons, menu controls and calibration are saved and applied only from Input Bindings."));
				ImGui::TextDisabled("%s", quick.t("Force feedback is configured separately in the Force Feedback tab."));
				ImGui::Separator();

				if (ImGui::Button(quick.ui("Quick Setup")))
					start_quick_setup();
			}

			ImGui::SameLine();
			if (ImGui::Button(unsavedChanges ? panel.ui("Save bindings*##save") : panel.ui("Save bindings##save")))
			{
				if (manager.saveBindingIni(Module::BindingsIniPath))
				{
					unsavedChanges = false;
					confirmingLoad = false;
					persistenceStatus = "Bindings saved.";
				}
				else
					persistenceStatus = "Could not save bindings. Check folder permissions and OutRun2006Tweaks.log.";
			}

			ImGui::SameLine();

			const char* loadLabel = unsavedChanges && confirmingLoad
				? panel.ui("Discard edits & load?##load") : panel.ui("Load bindings##load");
			if (ImGui::Button(loadLabel))
			{
				if (unsavedChanges && !confirmingLoad)
				{
					confirmingLoad = true;
					persistenceStatus = "Click again to discard unsaved edits and reload the saved binding file.";
				}
				else
				{
					if (manager.readBindingIni(Module::BindingsIniPath, true))
					{
						unsavedChanges = false;
						persistenceStatus = "Saved bindings loaded.";
					}
					else
						persistenceStatus = "Could not load bindings; the current bindings were kept.";
					confirmingLoad = false;
				}
			}

			// Three lines are reserved below: unsaved state, persistence status
			// and the exit/reset button row.
			const float footerHeight = ImGui::GetFrameHeightWithSpacing() +
				(ImGui::GetTextLineHeightWithSpacing() * 2.0f);

			ImGui::BeginChild("##body", ImVec2(0, -footerHeight));
			if (ImGui::BeginTabBar("##sections"))
			{
				if (ImGui::BeginTabItem(panel.ui("Bindings")))
				{
					// The action list is the only part that can outgrow the
					// dialog, so it is the only part that scrolls.
					if (ImGui::BeginChild("##actions", ImVec2(fontSize * 9.0f, 0), ImGuiChildFlags_Borders))
						draw_action_list();
					ImGui::EndChild();

					ImGui::SameLine();

					if (ImGui::BeginChild("##editor", ImVec2(0, 0)))
						draw_binding_editor(padType);
					ImGui::EndChild();

					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem(panel.ui("Controllers")))
				{
					draw_controllers();
					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem(panel.ui("Profiles")))
				{
					draw_profiles();
					ImGui::EndTabItem();
				}

				if (ImGui::BeginTabItem(panel.ui("Options")))
				{
					draw_options();
					ImGui::EndTabItem();
				}

				ImGui::EndTabBar();
			}
			ImGui::EndChild();

			// Kept on its own line whether or not there are changes, so the
			// buttons below don't shift as it appears.
			ImGui::TextDisabled("%s", unsavedChanges
				? panel.t("Note: unsaved bindings are active now but will be lost after restart.")
				: "");
			ImGui::TextDisabled("%s", panel.message(persistenceStatus).c_str());

			if (unsavedChanges)
			{
				if (ImGui::Button(panel.ui("Save & Return to game")))
				{
					if (manager.saveBindingIni(Module::BindingsIniPath))
					{
						unsavedChanges = false;
						confirmingLoad = false;
						persistenceStatus = "Bindings saved.";
						dialogOpen = false;
					}
					else
						persistenceStatus = "Could not save bindings. Check folder permissions and OutRun2006Tweaks.log.";
				}
				ImGui::SameLine();
				if (ImGui::Button(panel.ui("Return to game (not saved)")))
					dialogOpen = false;
			}
			else if (ImGui::Button(panel.ui("Return to game")))
				dialogOpen = false;

			ImGui::SameLine();

			if (ImGui::Button(!confirmingReset ? panel.ui("Reset to default##clear") : panel.ui("Are you sure?##clear")))
			{
				if (!confirmingReset)
				{
					confirmingReset = true;
				}
				else
				{
					unsavedChanges = true;
					Settings::SteeringDeadZone = 0.0f;
					setting_changed(Settings::SteeringDeadZone);
					Settings::PadSteeringDeadZone = 0.2f;
					setting_changed(Settings::PadSteeringDeadZone);
					Settings::BypassGameSensitivity = false;
					setting_changed(Settings::BypassGameSensitivity);
					manager.setupDefaultBindings();
					if (auto* controller = manager.getPrimaryGamepad())
						manager.setupGamepad(controller);
					confirmingReset = false;
				}
			}

			// Back/B leaves the dialog, but only while nothing is being bound -
			// otherwise the press meant for a binding closes the screen instead.
			if (isListeningForInput == ListenState::False && !unsavedChanges)
			{
				if ((manager.switch_overlay & (1 << int(SwitchId::Back) | 1 << int(SwitchId::B))) != 0)
					dialogOpen = false;
			}

			draw_listening_popup();
			draw_quick_setup_complete(dialogOpen);
			draw_calibration_popup();

			ImGui::EndPopup();
		}

		// Outside the popup so a change still reaches the INI on the frame the
		// dialog is closed.
		flush_settings();

		if (!dialogOpen)
		{
			Overlay::IsBindingDialogActive = false;
			Overlay::RequestMouseHide = true;
			confirmingReset = false;
			confirmingProfileLoad = false;
			confirmingProfileDelete = false;
			confirmingProfileOverwrite = false;
		}
	}

	static InputBindingsUI instance;
};
InputBindingsUI InputBindingsUI::instance;
