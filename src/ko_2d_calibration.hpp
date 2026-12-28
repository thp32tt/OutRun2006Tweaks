#pragma once
#include <cstddef>
namespace KoStock2D { ImFont* ui_face_for(const char*const* labels,std::size_t n); }
namespace KoCalibration {
struct Label {const char* en;const char* ko;};
inline constexpr Label Title{"Calibrate axis###ko-calibration","축 보정###ko-calibration"};
inline constexpr Label Reconnect{"Reconnect this device to continue calibration.","보정을 계속하려면 장치를 다시 연결하세요."};
inline constexpr Label Wheel{"Leave the wheel centered and set its center. Then turn fully left and fully right.","핸들을 정중앙에 두고 중앙 위치를 저장하세요. 그런 다음 왼쪽 끝과 오른쪽 끝까지 돌리세요."};
inline constexpr Label Pedal{"Release the pedal and set its resting position. Then press it fully and release it.","페달에서 발을 떼고 기본 위치를 저장하세요. 그런 다음 끝까지 밟았다가 떼세요."};
inline constexpr Label Current{"Current: ","현재 값: "};
inline constexpr Label Range{"Detected range: %d to %d","감지 범위: %d ~ %d"};
inline constexpr Label Center{"Set center###ko-cal-center","중앙 위치 저장###ko-cal-center"};
inline constexpr Label Rest{"Set resting position###ko-cal-rest","기본 위치 저장###ko-cal-rest"};
inline constexpr Label Save{"Save calibration###ko-cal-save","보정값 저장###ko-cal-save"};
inline constexpr Label Cancel{"Cancel###ko-cal-cancel","취소###ko-cal-cancel"};
inline constexpr const char* koLabels[]={Title.ko,Reconnect.ko,Wheel.ko,Pedal.ko,Current.ko,Range.ko,Center.ko,Rest.ko,Save.ko,Cancel.ko};
struct Scope {
    ImFont* const face;
    Scope():face(KoStock2D::ui_face_for(koLabels,sizeof(koLabels)/sizeof(koLabels[0]))){if(face)ImGui::PushFont(face,0.f);}
    Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    ~Scope(){if(face)ImGui::PopFont();}
    const char* operator()(const Label& l) const noexcept{return face?l.ko:l.en;}
};
}
