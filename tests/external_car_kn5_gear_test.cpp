#include "../src/vr/game/external_car_kn5_gear.hpp"
#include "../src/vr/game/external_car_mesh_batch.hpp"
#include <cassert>
#include <iostream>

using namespace OutRunVR::DinoSidecar;
static bool close(float a,float b) { return std::fabs(a-b)<1e-5f; }

int main() {
    Model model{};
    auto w=DashboardIdentity();
    w[12]=1; w[13]=2; w[14]=3;
    Kn5GearDisplay style{};
    style.parent="dash";
    style.position={{.2f,.3f,.4f}};
    style.color={{10,220,30}};
    style.size=.05f;
    std::size_t bytes=0;
    std::string failure;
    assert(AppendKn5GearDisplay(model,style,w,bytes,failure,0,0,true));
    assert(!bytes&&model.meshes.empty()&&model.textures.empty()&&model.dashboardBindings.empty());
    std::size_t excess=1;
    assert(!AppendKn5GearDisplay(model,style,w,excess,failure,0,0,true)&&failure=="KN5_GEAR_BUDGET");
    assert(AppendKn5GearDisplay(model,style,w,bytes,failure));
    assert(failure.empty());
    assert(model.dashboardEnabled&&model.meshes.size()==8&&model.textures.size()==1);
    assert(U32(model.textures.front().dds.data()+128)==0xff0adc1eu);
    assert(DashboardGearMask(model.dashboardBindings.data(),model.dashboardBindings.size())==255u);
    bool differs=false;
    for (unsigned char gear=0;gear<8;++gear) {
        unsigned count=0;
        for (const auto& binding:model.dashboardBindings) {
            assert(ValidDashboardBinding(binding,static_cast<unsigned>(model.meshes.size())));
            if (DashboardMeshVisible(&binding,SanitizeDashboardTelemetry(65.f,4000,gear)))
                ++count;
        }
        assert(count==1);
        const auto& mesh=model.meshes[gear];
        IndexedMeshBounds bounds{};
        assert(ComputeIndexedMeshBounds(mesh,bounds));
        for (const auto& v:mesh.vertices) {
            assert(v.x<=1.2f+1e-5f);
            assert(v.y>=2.3f-1e-5f&&v.y<=2.35f+1e-5f);
            assert(close(v.z,3.3997f)&&close(v.nz,-1));
        }
        if (mesh.indices.size()!=model.meshes[0].indices.size())differs=true;
    }
    assert(differs);
    assert(bytes==model.textures[0].dds.size()+model.vertices*sizeof(Vertex)+model.triangles*3u*2u);
    Texture validated{};
    const auto& encoded=model.textures[0].dds;
    assert(ParseDds(encoded.data(),encoded.size(),validated,false));
    Model batched{};
    batched.highQuality=true;
    batched.meshes={model.meshes[1],model.meshes[2]};
    batched.meshes[0].name="static-a";batched.meshes[1].name="static-b";
    std::size_t bb=0;
    assert(AppendKn5GearDisplay(batched,style,w,bb,failure));
    assert(BatchExternalOpaqueMeshes(batched)==1u&&batched.meshes.size()==9u);
    for(const auto& b:batched.dashboardBindings) {
        assert(b.meshIndex==1u+b.gear);
        assert(batched.meshes[b.meshIndex].name=="ac_native_readout_gear_"+std::to_string(b.gear));
    }
    assert(DashboardGearMask(batched.dashboardBindings.data(),batched.dashboardBindings.size())==255u);

    Model centered{};
    std::size_t cb=0;
    style.align=0;
    assert(AppendKn5GearDisplay(centered,style,w,cb,failure));
    assert(centered.meshes[0].vertices[0].x>model.meshes[0].vertices[0].x);
    auto rotated=w;
    rotated[0]=0;rotated[1]=1;rotated[4]=-1;rotated[5]=0;
    Model rotatedModel{};
    std::size_t rb=0;
    style.align=1;
    assert(AppendKn5GearDisplay(rotatedModel,style,rotated,rb,failure));
    for(const auto& v:rotatedModel.meshes[0].vertices) {
        assert(v.y>=2.2f-1e-5f&&v.y<=2.23f+1e-5f);
        assert(v.x<=0.7f+1e-5f&&v.x>=0.65f-1e-5f);
        assert(close(v.z,3.3997f)&&close(v.nz,-1));
    }
    auto bad=w;
    bad[0]=bad[1]=bad[2]=0;
    assert(!AppendKn5GearDisplay(model,style,bad,bytes,failure));
    assert(failure=="KN5_GEAR_TRANSFORM"&&model.meshes.size()==8);
    const auto originalBytes=bytes;
    auto over=MaxGpuPayloadBytes;
    assert(!AppendKn5GearDisplay(model,style,w,over,failure));
    assert(failure=="KN5_GEAR_BUDGET"&&model.meshes.size()==8&&bytes==originalBytes);
    style.size=std::numeric_limits<float>::quiet_NaN();
    assert(!AppendKn5GearDisplay(model,style,w,bytes,failure));
    assert(failure=="KN5_GEAR_STYLE"&&model.meshes.size()==8);
    std::cout<<"KN5 native anchored gear readout pass\n";
}
