#!/usr/bin/env python3
"""Disjoint admission and main-depth/explicit-readback regression.

Reuse the current production extraction and D3D9 mock declarations from the
auxiliary provenance probe, but run this independent matrix in a fresh process.
The standalone test used an obsolete snapshot of the native receipt/RT/Z types.
No production guard or existing auxiliary test is disabled.
"""
from pathlib import Path

fixture_path=Path(__file__).with_name("r7_auxiliary_fill_provenance_test.py")
fixture_source=fixture_path.read_text()
fixture={}
case_marker="cases=r'''"
run_marker="with tempfile.TemporaryDirectory() as tmp:"
exec(compile(fixture_source[:fixture_source.index(case_marker)],str(fixture_path),"exec"),fixture)

def replace_once(source,old,new):
    assert source.count(old)==1, old
    return source.replace(old,new,1)

# Add targeted getter fault injection to the current mock, not the production code.
stub=fixture["stub"]
stub=replace_once(stub,"struct IDirect3DDevice9{","extern std::uint64_t R7CandidateBoundarySerial;\nstruct IDirect3DDevice9{")
stub=replace_once(stub," HRESULT GetDepthStencilSurface(IDirect3DSurface9** p){",""" unsigned calls=0,retireAt=0,failAt=0,openAt=0,semanticAt=0;
 bool AdmissionGetter(){
  ++calls;
  if(calls==retireAt)++R7CandidateBoundarySerial;
  if(calls==semanticAt)OutRunVR::GameSemantic::currentCommand={};
  if(calls==openAt&&OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay)
      OutRunVR::DinoSidecar::ActiveNativeVehicleStockReplay->group=true;
  return calls!=failAt;
 }
 HRESULT GetDepthStencilSurface(IDirect3DSurface9** p){if(!AdmissionGetter()){*p=nullptr;return E_FAIL;}""")
stub=replace_once(stub,"HRESULT GetRenderTarget(UINT slot,IDirect3DSurface9** out){++rtGets;","HRESULT GetRenderTarget(UINT slot,IDirect3DSurface9** out){++rtGets;if(!AdmissionGetter()){*out=nullptr;return E_FAIL;}")
# This independent test must use the actual disjoint admission even when
# invoked by the production depth/readback hook. Leave the other probe intact.
start=stub.index("bool R7CandidateDisjointOffscreenRaster(")
end=stub.index("\nstruct R7AtomicCandidatePair",start)
stub=stub[:start]+"bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* d,bool ownedTransfer=false) noexcept;\n"+stub[end:]
fixture["stub"]=stub
s=fixture["s"]
start=s.index("bool R7CandidateDisjointOffscreenRaster(IDirect3DDevice9* device,bool ownedTransfer) noexcept")
end=s.index("// Returning from an independent shadow",start)
fixture["actual_admission"]+=s[start:end].replace("R7CandidateOffscreenRasterAdmission(","ActualOffscreenAdmission(")

cases=r'''
int main(){
 game.rt[0]=TrackedRenderTarget=&aux;game.depth=TrackedDepthStencil=&auxZ;
 R7CandidateReadbackCovered=false;

 aux.id=1;unknown.id=2;
 ExternalAtomicCandidates.sharedSamples[0]={1,PresentEpoch,0,&aux};ExternalAtomicCandidates.sharedSamples[1]={2,PresentEpoch,0,&unknown};
 assert(R7CandidateDisjointOffscreenRaster(&game));assert(game.calls==10);
 assert(!ExternalAtomicCandidates.sharedSamples[0].id&&ExternalAtomicCandidates.sharedSamples[1].id==2);
 ExternalAtomicCandidates.sceneCopies[6].stockTexture=&texture;ExternalAtomicCandidates.sceneCopies[6].mirrorTexture=&material;
 for(unsigned slot:{0u,16u,20u}){
  game.samples[slot]=&texture;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.samples[slot]=&material;assert(!R7CandidateDisjointOffscreenRaster(&game));game.samples[slot]=nullptr;
 }
 assert(R7CandidateDisjointOffscreenRaster(&game));assert(!texture.refs&&!material.refs);
 ExternalAtomicCandidates.sceneCopies[6].stock=&aux;
 game.samples[0]=&texture;
 assert(!R7CandidateDisjointOffscreenRaster(&game));
 assert(ActualOffscreenAdmission(&game,&aux));
 assert(!ActualOffscreenAdmission(&game,&unknown));
 game.rt[1]=&aux;assert(!ActualOffscreenAdmission(&game,&aux));game.rt[1]=nullptr;
 // Only the full scene transaction may admit another retained stock RTT;
 // independent mono/shadow admission still rejects it.
 ExternalAtomicCandidates.sceneCopies[4].stock=&unknown;
 game.rt[2]=&unknown;
 assert(!ActualOffscreenAdmission(&game,&aux));
 assert(ActualOffscreenAdmission(&game,&aux,true));
 assert(!R7CandidateDisjointOffscreenRaster(&game));
 game.rt[2]=nullptr;ExternalAtomicCandidates.sceneCopies[4]={};
 game.samples[0]=nullptr;
 ExternalAtomicCandidates.sceneCopies[6].stockDepth=&auxZ;
 assert(!R7CandidateDisjointOffscreenRaster(&game));
 assert(ActualOffscreenAdmission(&game,&aux));
 ExternalAtomicCandidates.sceneCopies[6].stockDepth=nullptr;
 ExternalAtomicCandidates.sceneCopies[6].mirrorDepth=&auxZ;
 assert(!ActualOffscreenAdmission(&game,&aux));
 ExternalAtomicCandidates.sceneCopies[6]={};
 // A depth-only receipt cannot be silently consumed by a mono shadow.
 ExternalAtomicCandidates.sceneCopies[6].stockDepthTexture=&texture;
 ExternalAtomicCandidates.sceneCopies[6].mirrorDepthTexture=&material;
 for(unsigned slot:{0u,16u,20u}){
  game.samples[slot]=&texture;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.samples[slot]=&material;assert(!R7CandidateDisjointOffscreenRaster(&game));game.samples[slot]=nullptr;
 }
 assert(R7CandidateDisjointOffscreenRaster(&game)&&!texture.refs&&!material.refs);
 ExternalAtomicCandidates.sceneCopies[6]={};
 ExternalAtomicCandidates.sceneTransferInFlight=true;assert(!R7CandidateDisjointOffscreenRaster(&game));ExternalAtomicCandidates.sceneTransferInFlight=false;
 for(auto* surface:{&left,&right,&ld,&rd,&cl,&cr,&czl,&czr}){
  game.rt[0]=TrackedRenderTarget=surface;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.rt[0]=TrackedRenderTarget=&aux;
  game.depth=TrackedDepthStencil=surface;assert(!R7CandidateDisjointOffscreenRaster(&game));
 }
 game.depth=TrackedDepthStencil=&auxZ;
 // Independent MRT writes must survive; any protected attachment in
 // any MRT slot still revokes, regardless of the shadow flags.
 game.rt[1]=&unknown;game.rt[2]=&third;
 assert(R7CandidateDisjointOffscreenRaster(&game));
 for(unsigned slot=1;slot<4;++slot){
  auto* before=game.rt[slot];
  for(auto* surface:{&left,&right,&ld,&rd,&cl,&cr,&czl,&czr}){
   game.rt[slot]=surface;assert(!R7CandidateDisjointOffscreenRaster(&game));
  }
  game.rt[slot]=before;
 }
 BackBuffer=TrackedRenderTarget;assert(!R7CandidateDisjointOffscreenRaster(&game));BackBuffer=&left;
 game.rt[1]=game.rt[2]=nullptr;
 for(unsigned i=1;i<4;++i){game.rt[i]=&left;assert(!R7CandidateDisjointOffscreenRaster(&game));game.rt[i]=nullptr;}
 for(unsigned i=1;i<=5;++i){
  game.calls=0;game.retireAt=i;assert(!R7CandidateDisjointOffscreenRaster(&game));
  game.calls=0;game.retireAt=0;game.failAt=i;assert(!R7CandidateDisjointOffscreenRaster(&game));game.failAt=0;
 }
 using namespace OutRunVR::DinoSidecar;
 NativeVehicleStockReplay native;ActiveNativeVehicleStockReplay=&native;
 for(unsigned mask=0;mask<64;++mask){
  { NativeVehicleStockReplay fresh{}; native=fresh; }native.key={1,R7CandidateBoundarySerial,PresentEpoch,1,FrameStereoPoseSequence,1};
  native.group=(mask&1)!=0;native.failed=(mask&2)!=0;native.physicalDepth=(mask&4)?1:0;
  native.omitted[0]=(mask&8)?1:0;native.omitted[1]=(mask&16)?1:0;
  R7CandidateReadbackCovered=(mask&32)!=0;
  const bool expected=!native.group&&!native.failed&&!native.physicalDepth&&
      ((!native.omitted[0]&&!native.omitted[1])||R7CandidateReadbackCovered);
  assert(R7CandidateDisjointOffscreenRaster(&game)==expected);
 }
 // Exact native auxiliary producer remains eligible inside an open
 // group, but only with stable command/owner and readback coverage.
 using namespace OutRunVR::GameSemantic;
 for(unsigned mask=0;mask<32;++mask){
  { OutRunVR::DinoSidecar::NativeVehicleStockReplay fresh{}; native=fresh; }native.key={1,R7CandidateBoundarySerial,PresentEpoch,1,FrameStereoPoseSequence,1};
  native.opened=1;native.group=true;native.physicalDepth=(mask&1)?1:0;
  R7CandidateReadbackCovered=(mask&2)!=0;
  currentCommand={RenderScope::WorldParticle,(mask&4)?ProducerToken::None:ProducerToken::CarBaseShadow};
  OutRunVR::QuestCockpitV2::passenger=(mask&8)!=0;
  if(mask&16)++native.key.pose;
  assert(R7CandidateDisjointOffscreenRaster(&game)==
    (bool(mask&2)&&(!(mask&4)||bool(mask&8))&&!(mask&16)));
 }
 { OutRunVR::DinoSidecar::NativeVehicleStockReplay fresh{}; native=fresh; }native.key={1,R7CandidateBoundarySerial,PresentEpoch,1,FrameStereoPoseSequence,1};
 native.opened=1;native.group=true;R7CandidateReadbackCovered=true;
 OutRunVR::QuestCockpitV2::passenger=false;
 currentCommand={RenderScope::WorldParticle,ProducerToken::CarBaseShadow};
 game.calls=0;game.semanticAt=3;
 assert(!R7CandidateDisjointOffscreenRaster(&game));game.semanticAt=0;
 currentCommand={};OutRunVR::QuestCockpitV2::passenger=false;
 { OutRunVR::DinoSidecar::NativeVehicleStockReplay fresh{}; native=fresh; }native.key={1,R7CandidateBoundarySerial,PresentEpoch,1,FrameStereoPoseSequence,1};game.calls=0;game.openAt=3;
 assert(!R7CandidateDisjointOffscreenRaster(&game));game.openAt=0;
 ActiveNativeVehicleStockReplay=nullptr;R7CandidateReadbackCovered=false;
 R7StagedVehicle.present=PresentEpoch;assert(!R7CandidateDisjointOffscreenRaster(&game));
 R7CandidateReadbackCovered=true;assert(R7CandidateDisjointOffscreenRaster(&game));
 R7StagedVehicle.present=0;
 game.depth=TrackedDepthStencil=nullptr;assert(R7CandidateDisjointOffscreenRaster(&game));
 // Rebind original main depth after shadow pass; only retained exact
 // attachment identity and actual RT/MRT/depth readback admit resume.
 BackBuffer=&left;game.rt[0]=TrackedRenderTarget=&left;game.depth=&ld;
 assert(R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));
 assert(!R7ResumeProvenMainDepth(&game,&auxZ,1,PresentEpoch,R7CandidateBoundarySerial));
 assert(!R7ResumeProvenMainDepth(&game,&ld,2,PresentEpoch,R7CandidateBoundarySerial));
 game.rt[1]=&aux;assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));game.rt[1]=nullptr;
 game.depth=&auxZ;assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));game.depth=&ld;
 ExternalAtomicCandidates.provenLiveLeases[0].depth=nullptr;
 assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));
 ExternalAtomicCandidates.provenLiveLeases[0].depth=&ld;
 for(unsigned n=1;n<=5;++n){game.calls=0;game.retireAt=n;
  assert(!R7ResumeProvenMainDepth(&game,&ld,1,PresentEpoch,R7CandidateBoundarySerial));}
 game.retireAt=0;
 // Actual D3D9 hook must preserve sync for a proven return and revoke
 // on false-success or a different surface; preserve stock-only semantics.
 StereoResourcesReady=true;TrackedDepthStencil=&auxZ;game.depth=&auxZ;
 assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK&&TrackedDepthStencil==&ld&&
   ExternalAtomicReplayEpoch==PresentEpoch&&RightDepthSynchronized&&RightStencilSynchronized);
 TrackedDepthStencil=&auxZ;game.depth=&auxZ;game.onAttachmentBind=+[](UINT slot,IDirect3DSurface9*){if(slot==4)game.depth=&auxZ;};
 assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK&&!ExternalAtomicReplayEpoch&&!RightDepthSynchronized);
 game.onAttachmentBind=nullptr;
 TrackedDepthStencil=&auxZ;game.depth=&auxZ;RightDepthSynchronized=true;
 assert(SetDepthStencilSurfaceDest(&game,&ld)==S_OK&&!RightDepthSynchronized);
 // A protected readback after transfer must invalidate the sealed receipt;
 // reading an independent shadow surface must not.
 ExternalAtomicReplayEpoch=R7SubmittedRasterEpoch=PresentEpoch;R7SubmittedRasterSerial=0;
 assert(CandidateReadbackDest(&game,&aux,&unknown)==S_OK&&ExternalAtomicReplayEpoch==PresentEpoch&&!R7SubmittedRasterSerial);
 assert(CandidateReadbackDest(&game,&left,&unknown)==S_OK&&!ExternalAtomicReplayEpoch&&R7SubmittedRasterSerial==1&&readbacks==2);
 ExternalAtomicCandidates.sceneCopies[6].stock=&aux;ExternalAtomicReplayEpoch=PresentEpoch;
 assert(CandidateReadbackDest(&game,&aux,&unknown)==S_OK&&!ExternalAtomicReplayEpoch&&readbacks==3);
 assert(!left.refs&&!right.refs&&!ld.refs&&!rd.refs&&!aux.refs&&!unknown.refs&&!third.refs&&!auxZ.refs);
 std::cout<<"R7_DISJOINT_OFFSCREEN_PASS\n";
}
'''

fixture["cases"]=cases
exec(compile(fixture_source[fixture_source.index(run_marker):],str(fixture_path),"exec"),fixture)