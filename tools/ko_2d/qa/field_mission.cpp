// Portable Win32-ABI printer fixture. Exercises the real capture/render code with
// fabricated localized text, not a game process, executable, or game data.
#define KOFIELD_FIXTURE
#define main original_canary
#include "canary.cpp"
#undef main
#ifdef _WIN32
// The mock must exercise the canonical game addresses. A broad VirtualAlloc
// can collide with unrelated pre-existing runner allocations. This executable
// owns the full fixture interval at link time instead; never touch another mapping.
alignas(4096) static unsigned char owned_field_memory[12u<<20];
#else
#include <sys/mman.h>
#endif
#include <cstdio>
#include <cstdlib>
static_assert(sizeof(std::uint32_t)==4);
#ifdef KO_FIELD_V55_CONTROL
static void field_box_set(SafetyHookContext&){} static void field_text_set(SafetyHookContext&){} static void field_forget_this(SafetyHookContext&){}
#endif
int main(){
 using namespace KoStock2D;
#ifdef _WIN32
 const auto begin=reinterpret_cast<std::uintptr_t>(&owned_field_memory[0]);
 const auto end=begin+sizeof(owned_field_memory);
 if(begin>0x500000 || end<0x980000){std::fprintf(stderr,"mock storage interval unavailable: %p..%p\n",(void*)begin,(void*)end);return 2;}
 auto* region=static_cast<void*>(&owned_field_memory[0]+(0x500000-begin));
#else
 auto* region=mmap((void*)0x500000,0x480000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
#endif
 assert(region==(void*)0x500000); mock_field_memory=true;
 auto ptr=[](std::uintptr_t a){return reinterpret_cast<char*>(a);};
 auto u=[](std::uintptr_t a)->std::uint32_t&{return *reinterpret_cast<std::uint32_t*>(a);};
 auto* tab=(const char**)0x700000;*(const char***)0x7f8d74=tab;
 constexpr std::uint32_t sp=0x820400,w=0x810000,fmt=0x626468,scratch=0x8303e8;
 strcpy(ptr(fmt),"%s");std::stringstream ss;
 for(unsigned n=845;n<=936;++n){tab[n]=ptr(0x720000+n*128);std::snprintf(ptr(0x720000+n*128),128,"Synthetic row %u!",n);ss<<n<<"\t가족\n";}
 assert(StockMenu::catalog().load(ss)); ImFont font;face=&font;admitted=true;active=true;drawn=true;
 owner.store(2);can_render.fill(true);u(0x956bcc)=0xffffffff;u(0x956bd8)=1;*(short*)0x956bb8=72;*(short*)0x956bba=32;*(short*)0x956bbe=16;*(float*)0x956bc8=1;
 auto inv=[&](unsigned ret,unsigned id,unsigned key,unsigned f=0x626468){u(sp)=ret;u(sp+4)=f;u(sp+8)=key;u(sp+12)=id;SafetyHookContext c{};c.esp=sp;capture(c);};
 auto p=[&](unsigned id){return(std::uintptr_t)tab[id];};
 unsigned checks=0;auto test=[&](bool v){++checks;if(!v){std::fprintf(stderr,"field check %u failed\n",checks);std::abort();}};
 for(unsigned id=852;id<=883;++id){auto n=count;inv(0x4ead78,id,p(id));test(count==n+1&&u(sp+4)==fmt&&u(sp+8)!=p(id));test(frame[n].ko==StockMenu::catalog().entries[id].ko);}
 for(unsigned id:{898u,899u,900u,901u,902u,903u,904u,905u,913u,914u,915u}){auto n=count;inv(0x4e8e65,id,p(id));test(count==n+1);}
 for(unsigned id:{906u,907u,908u,917u,918u}){auto n=count;inv(0x4e8f09,id,p(id));test(count==n+1);}
 for(unsigned id:{909u,910u,911u}){auto n=count;inv(0x4e8e65,id,p(id));test(count==n);}// synthetic non-matching multiline must fall through
 for(unsigned ret:{0x4ead78u,0x4e8e65u,0x4e8f09u,0x400123u}){auto n=count;inv(ret,935,p(935));test(count==n);}
 for(auto k:{std::uint32_t(p(853)),std::uint32_t(0)}){auto n=count;inv(0x4ead78,852,k);test(count==n);}
 auto n=count;inv(0x4ead78,852,p(852),fmt+3);test(count==n);
 // Add direct two-line fixtures only when supplied by owner-derived test fixture
 // named by the test job; native spelling is not stored in this code.
 if(const char* fixture=std::getenv("KOFIELD_WRAP_SRC")){std::ifstream in(fixture);std::string line;
 for(unsigned id:{909u,910u,911u}){assert(std::getline(in,line));auto b=line.find("\\n");assert(b!=std::string::npos);line.replace(b,2,"\n");assert(line.size()<128);std::strcpy(ptr(p(id)),line.c_str());n=count;inv(0x4e8e65,id,p(id));test(count==n+1&&frame[n].wrap&&frame[n].wrap->id==id&&u(sp+4)==fmt);}}
 auto setup=[&](bool dlg,unsigned id,unsigned caseRet=0){SafetyHookContext c{};c.esp=sp;c.ebx=w;c.edi=w;c.esi=w-0x4d4;u(sp)=caseRet?caseRet:(dlg?0x48d295:0x4e9b92);u(sp+4)=w;u(sp+8)=p(id);u(sp+12)=id;u(sp+60)=0x4e1234;
   u(w+0x460)=40;u(w+0x468)=360;strcpy(ptr(w+0x4e),tab[id]);if(dlg)field_box_set(c);else field_text_set(c);};
 auto draw=[&](bool dlg,unsigned branch,unsigned id,int fault,bool expected=true){
 const unsigned depth=branch==0x48f45a?24:branch==0x48f191?48:36;
 const unsigned s=dlg?sp+240:sp+60;const unsigned q=s-depth;u(s)=dlg?0x48c931:0x4e1234;
 SafetyHookContext c{};c.esi=branch==0x48f45a?w+0x4e:w;c.esp=q;
 u(q)=branch;if(branch==0x48f45a){u(q+4)=fmt;u(q+8)=w+0x4e;}else{u(q+4)=scratch;c.edi=scratch;c.ebx=0;strcpy(ptr(scratch),tab[id]);ptr(scratch)[128]=0;}
 if(fault==1)u(s)=0x12345678;if(fault==2)++c.esi;if(fault==3)strcpy(ptr(w+0x4e),"Other");if(fault==4)strcpy(ptr(scratch),"partial");if(fault==5)ptr(scratch)[128]='a';
 n=count;capture(c);test(count==n+(!fault&&expected?1:0));if(!fault&&expected)test(frame[n].ko==StockMenu::catalog().entries[id].ko);
 };
 for(unsigned id=847;id<=851;++id)for(auto branch:{0x48f45au,0x48f191u,0x48f096u}){setup(false,id);draw(false,branch,id,0);}
 for(auto branch:{0x48f45au,0x48f191u,0x48f096u}){setup(true,935);draw(true,branch,935,0);}
 for(int k=1;k<=5;++k){setup(true,935);draw(true,0x48f191,935,k);}
 for(int k=1;k<=5;++k){setup(false,847);draw(false,0x48f191,847,k);}
 setup(true,935);setup(true,935,0x499999);draw(true,0x48f191,935,0,false);
 setup(true,935);setup(false,847);draw(true,0x48f191,935,0,false);
 setup(true,935);SafetyHookContext dtor{};dtor.ecx=w;field_forget_this(dtor);draw(true,0x48f191,935,0,false);
 setup(false,847);draw(false,0x48f191,847,0);draw(false,0x48f191,847,0,false);
 setup(true,935);u(w+0x468)=41;draw(true,0x48f191,935,0,false);
 setup(true,935);auto keep=tab[935];tab[935]=tab[934];draw(true,0x48f191,935,0,false);tab[935]=keep;
 setup(true,935);can_render[935]=false;draw(true,0x48f191,935,0,false);can_render[935]=true;
 setup(false,847);field_reset();draw(false,0x48f191,847,0,false);
 setup(false,847);SafetyHookContext c{};c.ecx=w;field_forget_this(c);draw(false,0x48f191,847,0,false);
 Game::state=0;n=count;inv(0x4ead78,852,p(852));test(n==count);Game::state=9;
 const unsigned submitted=count;render();test(!count&&ImGui::dl.count>=submitted);
 std::printf("field fixture: %u assertions, %u accepted, %u drawn; stock/table/format/ownership negative gates\n",checks,submitted,ImGui::dl.count);
}
